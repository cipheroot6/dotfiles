use std::collections::HashMap;
use std::path::PathBuf;
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::{Arc, Mutex, mpsc};
use std::time::Duration;

use serde_json::Value as Json;
use zbus::blocking::fdo::DBusProxy;
use zbus::blocking::{Connection, Proxy};
use zbus::interface;
use zbus::zvariant::{ObjectPath, OwnedObjectPath, OwnedValue};

use crate::notify::{self, CancelHandle, PromptOutcome, Request};
use crate::screentime;

pub const BLUEZ_BUS_NAME: &str = "org.bluez";
pub const BLUEZ_PATH: &str = "/org/bluez";
pub const AGENT_MANAGER_INTERFACE: &str = "org.bluez.AgentManager1";
pub const DEVICE_INTERFACE: &str = "org.bluez.Device1";
pub const AGENT_PATH: &str = "/org/serpantinum/agent";
pub const CAPABILITY: &str = "DisplayYesNo";
pub const DEFAULT_TIMEOUT: Duration = Duration::from_secs(30);
const DISPLAY_EXPIRE_MS: i32 = 30_000;
const NOTIFY_APP: &str = "Bluetooth";
const NOTIFY_ICON: &str = "bluetooth";
const PROPERTIES_INTERFACE: &str = "org.freedesktop.DBus.Properties";

pub const BLUETOOTH_VARS: &[&str] = &[
    "SERPANTINUM_DIR",
    "QS_SETTINGS",
    "QS_RUN_LOCK",
    "QS_RUN_DIR",
    "XDG_RUNTIME_DIR",
    "XDG_CONFIG_HOME",
    "XDG_CURRENT_DESKTOP",
    "HOME",
    "LC_ALL",
    "LC_MESSAGES",
    "LANG",
];

#[derive(Debug, zbus::DBusError)]
#[zbus(prefix = "org.bluez.Error")]
pub enum AgentError {
    #[zbus(error)]
    ZBus(zbus::Error),
    Rejected(String),
    Canceled(String),
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Event {
    Changed,
    BlueZChanged(bool),
    Released,
    SystemLost,
}

pub fn prompt_timeout() -> Duration {
    std::env::var("SERPANTINUM_BT_TIMEOUT_MS")
        .ok()
        .and_then(|v| v.parse::<u64>().ok())
        .filter(|&ms| ms > 0)
        .map(Duration::from_millis)
        .unwrap_or(DEFAULT_TIMEOUT)
}

pub fn should_skip_desktop(env: &HashMap<String, String>) -> bool {
    let Some(desktop) = env.get("XDG_CURRENT_DESKTOP") else {
        return false;
    };
    desktop.split(':').any(|entry| {
        let lower = entry.trim().to_ascii_lowercase();
        lower == "gnome" || lower == "kde" || lower.starts_with("gnome-") || lower.starts_with("kde-")
    })
}

pub fn is_service_unavailable(error: &zbus::Error) -> bool {
    matches!(
        error,
        zbus::Error::MethodError(name, _, _)
            if matches!(
                name.as_str(),
                "org.freedesktop.DBus.Error.ServiceUnknown" | "org.freedesktop.DBus.Error.NameHasNoOwner"
            )
    )
}

fn is_already_exists(error: &zbus::Error) -> bool {
    matches!(error, zbus::Error::MethodError(name, _, _) if name.as_str() == "org.bluez.Error.AlreadyExists")
}

pub fn register_agent(system: &Connection) -> zbus::Result<()> {
    let proxy = Proxy::new(system, BLUEZ_BUS_NAME, BLUEZ_PATH, AGENT_MANAGER_INTERFACE)?;
    let path = ObjectPath::try_from(AGENT_PATH)?;
    match proxy.call_method("RegisterAgent", &(&path, CAPABILITY)) {
        Ok(_) => {}
        Err(error) if is_already_exists(&error) => {
            let _ = proxy.call_method("UnregisterAgent", &(&path,));
            proxy.call_method("RegisterAgent", &(&path, CAPABILITY))?;
        }
        Err(error) => return Err(error),
    }
    proxy.call_method("RequestDefaultAgent", &(&path,))?;
    Ok(())
}

pub fn unregister_agent(system: &Connection) {
    let Ok(proxy) = Proxy::new(system, BLUEZ_BUS_NAME, BLUEZ_PATH, AGENT_MANAGER_INTERFACE) else {
        return;
    };
    let Ok(path) = ObjectPath::try_from(AGENT_PATH) else {
        return;
    };
    let _ = proxy.call_method("UnregisterAgent", &(&path,));
}

pub fn follow_bluez(system: &Connection, events: mpsc::Sender<Event>) {
    let system = system.clone();
    std::thread::spawn(move || {
        let owners =
            DBusProxy::new(&system).and_then(|p| p.receive_name_owner_changed_with_args(&[(0, BLUEZ_BUS_NAME)]));
        let Ok(owners) = owners else {
            let _ = events.send(Event::SystemLost);
            return;
        };
        for signal in owners {
            let Ok(args) = signal.args() else { continue };
            if events.send(Event::BlueZChanged(args.new_owner().is_some())).is_err() {
                return;
            }
        }
        let _ = events.send(Event::SystemLost);
    });
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Paths {
    pub settings: PathBuf,
    pub languages: PathBuf,
    pub lock_marker: PathBuf,
}

impl Paths {
    pub fn new(env: &HashMap<String, String>) -> Self {
        let var = |name: &str| env.get(name).filter(|v| !v.is_empty()).map(PathBuf::from);
        let home = var("HOME").unwrap_or_default();
        let config_home = var("XDG_CONFIG_HOME").unwrap_or_else(|| home.join(".config"));
        let runtime = var("XDG_RUNTIME_DIR").unwrap_or_else(|| "/tmp".into());
        Self {
            settings: var("QS_SETTINGS").unwrap_or_else(|| config_home.join("serpantinum/settings.json")),
            languages: var("SERPANTINUM_DIR").map(|d| d.join("assets/languages")).unwrap_or_default(),
            lock_marker: var("QS_RUN_LOCK")
                .unwrap_or_else(|| var("QS_RUN_DIR").unwrap_or_else(|| runtime.join("serpantinum")).join("lock"))
                .join("locked"),
        }
    }

    pub fn is_locked(&self) -> bool {
        self.lock_marker.exists()
    }

    pub fn language(&self, env: &HashMap<String, String>) -> String {
        let settings: Json = std::fs::read_to_string(&self.settings)
            .ok()
            .and_then(|t| serde_json::from_str(&t).ok())
            .unwrap_or_default();
        if let Some(lang) = settings["general"]["language"].as_str().filter(|l| !l.is_empty()) {
            return lang.to_owned();
        }
        let locale = ["LC_ALL", "LC_MESSAGES", "LANG"]
            .iter()
            .find_map(|k| env.get(*k).filter(|v| !v.is_empty()))
            .map(String::as_str)
            .unwrap_or_default();
        let lower = locale.to_ascii_lowercase();
        if lower.starts_with("zh_tw") || lower.starts_with("zh_hk") || lower.starts_with("zh_mo") {
            return "zh_tw".into();
        }
        screentime::language(&settings, env)
    }

    pub fn translate(&self, lang: &str, key: &str, default: &str, vars: &[(&str, &str)]) -> String {
        screentime::translate(&self.languages, lang, key, default, vars)
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
struct DeviceInfo {
    name: String,
    trusted: bool,
}

fn address_from_path(path: &str) -> Option<String> {
    let tail = path.rsplit('/').next()?;
    let raw = tail.strip_prefix("dev_")?;
    let parts: Vec<&str> = raw.split('_').collect();
    if parts.len() == 6 && parts.iter().all(|p| p.len() == 2 && p.chars().all(|c| c.is_ascii_hexdigit())) {
        Some(parts.join(":"))
    } else {
        None
    }
}

fn device_info(system: &Connection, device: &str) -> DeviceInfo {
    let props: Option<HashMap<String, OwnedValue>> = system
        .call_method(Some(BLUEZ_BUS_NAME), device, Some(PROPERTIES_INTERFACE), "GetAll", &(DEVICE_INTERFACE,))
        .ok()
        .and_then(|reply| reply.body().deserialize().ok());
    let str_prop = |map: &HashMap<String, OwnedValue>, key: &str| -> Option<String> {
        map.get(key).and_then(|v| <&str>::try_from(v).ok()).filter(|s| !s.is_empty()).map(str::to_owned)
    };
    let trusted =
        props.as_ref().and_then(|map| map.get("Trusted")).and_then(|v| bool::try_from(v).ok()).unwrap_or(false);
    let name = props
        .as_ref()
        .and_then(|map| str_prop(map, "Alias").or_else(|| str_prop(map, "Name")).or_else(|| str_prop(map, "Address")))
        .or_else(|| address_from_path(device))
        .unwrap_or_else(|| "Bluetooth device".to_owned());
    DeviceInfo { name, trusted }
}

fn format_passkey_display(passkey: u32, entered: u16) -> String {
    if entered > 0 { format!("{passkey:06} ({}/6)", entered.min(6)) } else { format!("{passkey:06}") }
}

#[derive(Default)]
struct PendingState {
    prompts: HashMap<String, (u64, CancelHandle)>,
    displays: HashMap<String, u32>,
}

#[derive(Default)]
pub struct PendingTracker {
    next_seq: AtomicU64,
    state: Mutex<PendingState>,
}

impl PendingTracker {
    fn begin_prompt(&self, device: &str) -> (u64, CancelHandle) {
        let seq = self.next_seq.fetch_add(1, Ordering::Relaxed) + 1;
        let handle = CancelHandle::new();
        let (previous_prompt, previous_display) = {
            let mut state = self.state.lock().unwrap();
            let prev_prompt = state.prompts.insert(device.to_owned(), (seq, handle.clone())).map(|(_, h)| h);
            let prev_display = state.displays.remove(device);
            (prev_prompt, prev_display)
        };
        if let Some(prev) = previous_prompt {
            prev.cancel();
        }
        if let Some(id) = previous_display {
            close_notification_best_effort(id);
        }
        (seq, handle)
    }

    fn finish_prompt(&self, device: &str, seq: u64) {
        let mut state = self.state.lock().unwrap();
        if state.prompts.get(device).is_some_and(|(current, _)| *current == seq) {
            state.prompts.remove(device);
        }
    }

    fn display_id(&self, device: &str) -> u32 {
        self.state.lock().unwrap().displays.get(device).copied().unwrap_or(0)
    }

    fn set_display_id(&self, device: &str, id: u32) {
        let prev_prompt = {
            let mut state = self.state.lock().unwrap();
            state.displays.insert(device.to_owned(), id);
            state.prompts.remove(device).map(|(_, h)| h)
        };
        if let Some(prev) = prev_prompt {
            prev.cancel();
        }
    }

    pub fn cancel_all(&self) {
        let (prompts, displays) = {
            let mut state = self.state.lock().unwrap();
            let prompts: Vec<CancelHandle> = state.prompts.drain().map(|(_, (_, h))| h).collect();
            let displays: Vec<u32> = state.displays.drain().map(|(_, id)| id).collect();
            (prompts, displays)
        };
        for handle in prompts {
            handle.cancel();
        }
        if !displays.is_empty()
            && let Ok(conn) = Connection::session()
        {
            for id in displays {
                let _ = notify::close(&conn, id);
            }
            let _ = conn.close();
        }
    }
}

fn close_notification_best_effort(id: u32) {
    if let Ok(conn) = Connection::session() {
        let _ = notify::close(&conn, id);
        let _ = conn.close();
    }
}

#[derive(Clone)]
pub struct Agent {
    system: Connection,
    env: Arc<Mutex<HashMap<String, String>>>,
    pending: Arc<PendingTracker>,
    events: mpsc::Sender<Event>,
    timeout: Duration,
}

impl Agent {
    pub fn new(
        system: Connection,
        env: Arc<Mutex<HashMap<String, String>>>,
        pending: Arc<PendingTracker>,
        events: mpsc::Sender<Event>,
        timeout: Duration,
    ) -> Self {
        Self { system, env, pending, events, timeout }
    }

    fn env_snapshot(&self) -> HashMap<String, String> {
        self.env.lock().unwrap().clone()
    }

    fn ask_user(
        &self,
        device: &str,
        summary: String,
        body: String,
        accept_label: String,
        reject_label: String,
    ) -> Result<(), AgentError> {
        let request = Request {
            app: NOTIFY_APP.into(),
            urgency: 2,
            icon: NOTIFY_ICON.into(),
            actions: vec![("accept".into(), accept_label), ("reject".into(), reject_label)],
            summary,
            body,
        };
        let (seq, cancel) = self.pending.begin_prompt(device);
        let outcome = notify::prompt(&request, 0, 0, self.timeout, &cancel);
        self.pending.finish_prompt(device, seq);
        match outcome {
            Ok(PromptOutcome::Action(action)) if action == "accept" => Ok(()),
            Ok(PromptOutcome::Canceled) => Err(AgentError::Canceled("pairing request canceled".into())),
            Ok(PromptOutcome::Action(_) | PromptOutcome::Closed | PromptOutcome::TimedOut) => {
                Err(AgentError::Rejected("pairing request rejected".into()))
            }
            Err(error) => {
                eprintln!("serpantinum-core: cannot show Bluetooth pairing notification: {error}");
                Err(AgentError::Rejected("notification server unavailable".into()))
            }
        }
    }

    fn show_display(&self, device: &str, code: &str) {
        let env = self.env_snapshot();
        let paths = Paths::new(&env);
        if paths.is_locked() {
            return;
        }
        let info = device_info(&self.system, device);
        let lang = paths.language(&env);
        let summary = paths.translate(
            &lang,
            "network.bluetooth.agent.display_title",
            "Pair with {name}",
            &[("name", &info.name)],
        );
        let body = paths.translate(
            &lang,
            "network.bluetooth.agent.type_code",
            "Type {code} on {name}",
            &[("code", code), ("name", &info.name)],
        );
        let request = Request {
            app: NOTIFY_APP.into(),
            urgency: 2,
            icon: NOTIFY_ICON.into(),
            actions: Vec::new(),
            summary,
            body,
        };
        let replaces_id = self.pending.display_id(device);
        match Connection::session() {
            Ok(conn) => {
                match notify::notify_id(&conn, &request, replaces_id, DISPLAY_EXPIRE_MS) {
                    Ok(id) => self.pending.set_display_id(device, id),
                    Err(error) => eprintln!("serpantinum-core: cannot show Bluetooth passkey notification: {error}"),
                }
                let _ = conn.close();
            }
            Err(error) => eprintln!("serpantinum-core: cannot connect to the session bus: {error}"),
        }
    }

    fn notify_pin_unsupported(&self, device: &str) {
        let env = self.env_snapshot();
        let paths = Paths::new(&env);
        if paths.is_locked() {
            return;
        }
        let info = device_info(&self.system, device);
        let lang = paths.language(&env);
        let summary = paths.translate(
            &lang,
            "network.bluetooth.agent.display_title",
            "Pair with {name}",
            &[("name", &info.name)],
        );
        let body = paths.translate(
            &lang,
            "network.bluetooth.agent.pin_unsupported",
            "{name} requires a PIN code. Pair it using bluetoothctl",
            &[("name", &info.name)],
        );
        let request = Request {
            app: NOTIFY_APP.into(),
            urgency: 1,
            icon: NOTIFY_ICON.into(),
            actions: Vec::new(),
            summary,
            body,
        };
        if let Ok(conn) = Connection::session() {
            if let Err(error) = notify::notify_id(&conn, &request, 0, -1) {
                eprintln!("serpantinum-core: cannot show Bluetooth PIN notification: {error}");
            }
            let _ = conn.close();
        }
    }
}

#[interface(name = "org.bluez.Agent1")]
impl Agent {
    fn release(&self) {
        self.pending.cancel_all();
        let _ = self.events.send(Event::Released);
    }

    async fn request_pin_code(&self, device: OwnedObjectPath) -> Result<String, AgentError> {
        let agent = self.clone();
        blocking::unblock(move || {
            agent.notify_pin_unsupported(device.as_str());
            Err(AgentError::Rejected("PIN entry is not supported".into()))
        })
        .await
    }

    async fn display_pin_code(&self, device: OwnedObjectPath, pincode: String) -> Result<(), AgentError> {
        let agent = self.clone();
        blocking::unblock(move || {
            agent.show_display(device.as_str(), &pincode);
            Ok(())
        })
        .await
    }

    async fn request_passkey(&self, device: OwnedObjectPath) -> Result<u32, AgentError> {
        let agent = self.clone();
        blocking::unblock(move || {
            agent.notify_pin_unsupported(device.as_str());
            Err(AgentError::Rejected("passkey entry is not supported".into()))
        })
        .await
    }

    async fn display_passkey(&self, device: OwnedObjectPath, passkey: u32, entered: u16) -> Result<(), AgentError> {
        let agent = self.clone();
        blocking::unblock(move || {
            let code = format_passkey_display(passkey, entered);
            agent.show_display(device.as_str(), &code);
            Ok(())
        })
        .await
    }

    async fn request_confirmation(&self, device: OwnedObjectPath, passkey: u32) -> Result<(), AgentError> {
        let agent = self.clone();
        blocking::unblock(move || {
            let env = agent.env_snapshot();
            let paths = Paths::new(&env);
            if paths.is_locked() {
                return Err(AgentError::Rejected("session is locked".into()));
            }
            let info = device_info(&agent.system, device.as_str());
            let lang = paths.language(&env);
            let code = format!("{passkey:06}");
            let summary = paths.translate(
                &lang,
                "network.bluetooth.agent.pair_title",
                "Pair with {name}?",
                &[("name", &info.name)],
            );
            let body = paths.translate(
                &lang,
                "network.bluetooth.agent.confirm_body",
                "Confirm that the code {code} matches the one shown on {name}",
                &[("code", &code), ("name", &info.name)],
            );
            let accept = paths.translate(&lang, "network.bluetooth.agent.accept", "Accept", &[]);
            let reject = paths.translate(&lang, "network.bluetooth.agent.reject", "Reject", &[]);
            agent.ask_user(device.as_str(), summary, body, accept, reject)
        })
        .await
    }

    async fn request_authorization(&self, device: OwnedObjectPath) -> Result<(), AgentError> {
        let agent = self.clone();
        blocking::unblock(move || {
            let env = agent.env_snapshot();
            let paths = Paths::new(&env);
            if paths.is_locked() {
                return Err(AgentError::Rejected("session is locked".into()));
            }
            let info = device_info(&agent.system, device.as_str());
            let lang = paths.language(&env);
            let summary = paths.translate(
                &lang,
                "network.bluetooth.agent.pair_title",
                "Pair with {name}?",
                &[("name", &info.name)],
            );
            let body = paths.translate(
                &lang,
                "network.bluetooth.agent.authorize_body",
                "Allow {name} to pair with this computer?",
                &[("name", &info.name)],
            );
            let accept = paths.translate(&lang, "network.bluetooth.agent.accept", "Accept", &[]);
            let reject = paths.translate(&lang, "network.bluetooth.agent.reject", "Reject", &[]);
            agent.ask_user(device.as_str(), summary, body, accept, reject)
        })
        .await
    }

    async fn authorize_service(&self, device: OwnedObjectPath, _uuid: String) -> Result<(), AgentError> {
        let agent = self.clone();
        blocking::unblock(move || {
            let info = device_info(&agent.system, device.as_str());
            if info.trusted {
                return Ok(());
            }
            let env = agent.env_snapshot();
            let paths = Paths::new(&env);
            if paths.is_locked() {
                return Err(AgentError::Rejected("session is locked".into()));
            }
            let lang = paths.language(&env);
            let summary = paths.translate(
                &lang,
                "network.bluetooth.agent.service_title",
                "Allow {name} to connect?",
                &[("name", &info.name)],
            );
            let body = paths.translate(
                &lang,
                "network.bluetooth.agent.service_body",
                "{name} wants to access a Bluetooth service",
                &[("name", &info.name)],
            );
            let accept = paths.translate(&lang, "network.bluetooth.agent.accept", "Accept", &[]);
            let reject = paths.translate(&lang, "network.bluetooth.agent.reject", "Reject", &[]);
            agent.ask_user(device.as_str(), summary, body, accept, reject)
        })
        .await
    }

    fn cancel(&self) {
        self.pending.cancel_all();
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn env_of(pairs: &[(&str, &str)]) -> HashMap<String, String> {
        pairs.iter().map(|(k, v)| ((*k).to_owned(), (*v).to_owned())).collect()
    }

    #[test]
    fn skips_gnome_and_kde_desktops_only() {
        for skipped in ["GNOME", "ubuntu:GNOME", "GNOME-Flashback:GNOME", "KDE", "kde-plasma", "pop:gnome"] {
            assert!(should_skip_desktop(&env_of(&[("XDG_CURRENT_DESKTOP", skipped)])), "{skipped}");
        }
        for allowed in ["Hyprland", "sway", "niri", "mango", "umbriel", "X-Cinnamon", ""] {
            assert!(!should_skip_desktop(&env_of(&[("XDG_CURRENT_DESKTOP", allowed)])), "{allowed}");
        }
        assert!(!should_skip_desktop(&HashMap::new()));
    }

    #[test]
    fn parses_device_address_from_bluez_object_path() {
        assert_eq!(address_from_path("/org/bluez/hci0/dev_AA_BB_CC_11_22_33"), Some("AA:BB:CC:11:22:33".into()));
        assert_eq!(address_from_path("/org/bluez/hci0/dev_invalid"), None);
        assert_eq!(address_from_path("/org/bluez/hci0"), None);
    }

    #[test]
    fn formats_passkey_with_leading_zeros_and_progress() {
        assert_eq!(format_passkey_display(42, 0), "000042");
        assert_eq!(format_passkey_display(42, 3), "000042 (3/6)");
        assert_eq!(format_passkey_display(123456, 7), "123456 (6/6)");
    }

    #[test]
    fn paths_respect_xdg_and_qs_overrides() {
        let env = env_of(&[
            ("HOME", "/home/alice"),
            ("XDG_CONFIG_HOME", "/etc/xdg-alice"),
            ("XDG_RUNTIME_DIR", "/run/user/1000"),
            ("SERPANTINUM_DIR", "/opt/serpantinum/src"),
        ]);
        let paths = Paths::new(&env);
        assert_eq!(paths.settings, PathBuf::from("/etc/xdg-alice/serpantinum/settings.json"));
        assert_eq!(paths.languages, PathBuf::from("/opt/serpantinum/src/assets/languages"));
        assert_eq!(paths.lock_marker, PathBuf::from("/run/user/1000/serpantinum/lock/locked"));

        let custom = env_of(&[("QS_SETTINGS", "/tmp/custom.json"), ("QS_RUN_LOCK", "/tmp/lockdir")]);
        let paths = Paths::new(&custom);
        assert_eq!(paths.settings, PathBuf::from("/tmp/custom.json"));
        assert_eq!(paths.lock_marker, PathBuf::from("/tmp/lockdir/locked"));
    }

    #[test]
    fn language_reads_settings_and_traditional_chinese_locale() {
        let dir = tempfile::tempdir().unwrap();
        let settings = dir.path().join("settings.json");
        std::fs::write(&settings, r#"{"general":{"language":"ru"}}"#).unwrap();
        let env = env_of(&[("QS_SETTINGS", settings.to_str().unwrap()), ("LANG", "en_US.UTF-8")]);
        assert_eq!(Paths::new(&env).language(&env), "ru");

        let env =
            env_of(&[("QS_SETTINGS", dir.path().join("missing.json").to_str().unwrap()), ("LANG", "zh_TW.UTF-8")]);
        assert_eq!(Paths::new(&env).language(&env), "zh_tw");
    }
}
