//! The command line client. It starts the daemon when needed and prints what it serves as JSON, so
//! the shell reads it from a process's output with no D-Bus code of its own.

use std::collections::{BTreeMap, HashMap};
use std::fmt::Display;
use std::io::Write;
use std::os::unix::process::CommandExt;
use std::path::PathBuf;
use std::process::{Command, ExitCode, Stdio};
use std::sync::mpsc;
use std::sync::{Arc, Mutex};
use std::thread::sleep;
use std::time::{Duration, Instant};

use serde_json::{Map, Value as Json};
use zbus::blocking::fdo::{DBusProxy, PropertiesProxy};
use zbus::blocking::{Connection, Proxy};
use zbus::names::{BusName, InterfaceName};
use zbus::proxy::CacheProperties;
use zbus::zvariant::Value;

use crate::bluetooth::BLUETOOTH_VARS;
use crate::clipboard::{self, store::Store};
use crate::compositor::{SESSION_VARS, Session};
use crate::dbus::{
    BLUETOOTH_INTERFACE, BLUETOOTH_PATH, BRIGHTNESS_INTERFACE, BRIGHTNESS_PATH, BUS_NAME, CLIPBOARD_INTERFACE,
    CLIPBOARD_PATH, CLIPBOARD_VARS, COMPOSITOR_INTERFACE, COMPOSITOR_PATH, CORE_INTERFACE, IDLE_INTERFACE, IDLE_PATH,
    LOCKS_INTERFACE, LOCKS_PATH, NETWORK_INTERFACE, NETWORK_PATH, SCREENTIME_INTERFACE, SCREENTIME_PATH,
    SCREENTIME_VARS, SYSINFO_INTERFACE, SYSINFO_PATH,
};
use crate::{launcher, lyrics, monitors, notify, presets, screentime, system, wallpaper};

pub const USAGE: &str = "\
Usage: serpantinum-core [COMMAND]

Without a command, runs the daemon in the foreground. It serves org.serpantinum.Core on the
session bus. The commands below start it when it is not running, except quit.

Commands:
  start                         Start the daemon in the background unless it is running
  quit                          Stop the daemon
  sysinfo                       Print one sample of CPU, memory, temperature, network and disk usage
  watch sysinfo [--interval S]  Print a sample every S seconds (default 2) until stopped
  watch history [--interval S] [--count N]
                                Print the last N (default 60) averages over S whole seconds (default
                                2, at most 60) of CPU, memory and temperature, now and whenever
                                another completes. The daemon samples them every second from its
                                start, so the series is full at once
  watch locks                   Print Caps Lock and Num Lock now and on every change
  watch compositor              Print the workspaces, windows and keyboard layout of Sway, Niri,
                                Mango or Umbriel now and on every change
  watch brightness              Print the brightness in percent and its backend now and on every change
  watch network                 Print NetworkManager's connectivity and every interface's first IPv4
                                address and Wi-Fi frequency in MHz now and on every change
  watch clipboard               Keep the clipboard history of the Wayland compositor in
                                WAYLAND_DISPLAY while running, and print its revision and the
                                protocol followed now and whenever the history changes
  watch idle MARKER             Serve org.freedesktop.ScreenSaver while running and print
                                \"inhibit 1\" or \"inhibit 0\" when apps start or stop inhibiting idle,
                                \"sleep\" and \"wake\" around sleep, and \"log ...\" lines. Reads
                                \"sleep-lock on|off\" lines: when on, sleep waits up to 4 seconds
                                for the file MARKER, which the lock screen creates
  brightness [get]              Print the brightness in percent, or -1 when there is nothing to read
  brightness set PERCENT        Set the brightness
  brightness raise|lower        Raise or lower the brightness by 5 percent
  brightness backend            Print backlight, ddc or none
  bluetooth agent               Register a BlueZ pairing agent while running
  screentime track              Count the focused app's screen time while running
  screentime stats [DATE]       Print the screen time statistics of DATE (YYYY-MM-DD, default today);
                                --app CLASS for one app, --db-dir DIR for another database
  launcher rank                 Print the launcher's app scores from screen time and launches
  launcher log NAME             Count a launch of NAME
  launcher files QUERY          Print files matching QUERY, or completing it when it is a path
  monitors                      Print the outputs in use with their size and refresh rate
  system can-hibernate          Print yes or no
  system fingerprint [PAM_DIR]  Exit with 0 when fingerprint unlock is set up, else 1
  wallpaper index DIR CACHE_DIR [RUN_DIR]
                                Index the images and videos in DIR for the wallpaper picker: their
                                average colour and colour bucket, and a poster frame of each video
                                made with ffmpeg. Keeps the index in CACHE_DIR and its lock in
                                RUN_DIR (default CACHE_DIR), and prints it. Needs no daemon
  presets MODE PRESETS_DIR WIDGETS_DIR [PRESET_PATH] [JSON]
                                Manage the settings presets in PRESETS_DIR and print them, oldest
                                first. MODE is list; save, which stores the JSON as the preset
                                PRESET_PATH with the layouts in WIDGETS_DIR and deletes the
                                screenshots it no longer uses; widgets, which replaces the widgets
                                snapshot of PRESET_PATH with the JSON and prints nothing; or delete.
                                Needs no daemon
  clipboard list OFFSET LIMIT   Print a page of the clipboard history, pinned entries first. The
                                first list imports cliphist's history
  clipboard text ID             Print the whole text of an entry, as it is
  clipboard copy ID             Make an entry the clipboard, served by the daemon, or by a process
                                of its own when the daemon follows no clipboard. ID may be a line
                                of clipboard export
  clipboard pin ID              Pin or unpin an entry
  clipboard delete ID           Delete an entry
  clipboard wipe                Delete the whole history
  clipboard export              Print the history as cliphist list does: an id, a tab and a
                                preview per line, pinned entries first. Needs no daemon
  clipboard decode [LINE]       Print an entry as it pastes on its own, as cliphist decode does,
                                taking its id from LINE or from the first line of stdin, so
                                export | fuzzel -d | serpantinum-core clipboard decode | wl-copy
                                works. Needs no daemon
  clipboard export-db PATH      Write the history to a new cliphist database at PATH, which must
                                not exist yet. Needs no daemon
  lyrics find [OPTIONS]         Search NetEase and LRCLIB for the synced lyrics of a track and print
                                its lines with their times, timed word by word when a source has
                                them, or an empty array. Options: --title, --artist, --album and
                                --length, the MPRIS length in seconds, milliseconds or
                                microseconds. Needs no daemon
  lyrics file PATH              Print the lines of a local LRC, enhanced LRC, YRC or word-timed
                                JSON lyrics file. Needs no daemon
  notify [OPTIONS] SUMMARY [BODY]
                                Show a desktop notification. Options: --app NAME, --icon ICON
                                (a name or a path), --urgency low|normal|critical, and
                                --action NAME=LABEL for a button, repeatable. With buttons it waits and prints the name
                                of the one clicked, or nothing when the notification closes;
                                --no-wait returns at once and leaves the click to the server. Text
                                after -- is never read as an option. Needs no daemon

Every command except notify and clipboard text, export and decode prints JSON, one object or array
per line.

Options:
  --cache-dir DIR  Where clipboard commands keep decoded images and pins
  -h, --help       Show this help
  -V, --version    Show the version";

const WAIT: Duration = Duration::from_secs(2);
/// The daemon may first hand the selection it serves to a holder
const STOP_WAIT: Duration = Duration::from_secs(5);
const POLL: Duration = Duration::from_millis(20);
const RESTART_DELAY: Duration = Duration::from_secs(1);
/// Asks a little after a bucket should complete, so the sample is there
const HISTORY_MARGIN: Duration = Duration::from_millis(50);
const LOCKS_INTERVAL: Duration = Duration::from_millis(250);
/// Properties served as JSON text, printed as the JSON they hold
const JSON_PROPERTIES: &[&str] = &["Workspaces", "Windows", "Keyboard", "Interfaces"];
/// Properties that steer the output instead of being part of it
const HIDDEN_PROPERTIES: &[&str] = &["Samples", "Ready"];

/// How a watcher holds its lease
#[derive(Clone, Copy)]
enum Lease {
    Every(Duration),
    Session,
    Env(&'static [&'static str]),
    Plain,
}

#[derive(Debug)]
enum Error {
    Usage(String),
    Failed(String),
}

type Result<T> = std::result::Result<T, Error>;

fn usage(message: impl Display) -> Error {
    Error::Usage(message.to_string())
}

fn failed(message: impl Display) -> Error {
    Error::Failed(message.to_string())
}

impl From<zbus::Error> for Error {
    fn from(error: zbus::Error) -> Self {
        failed(error)
    }
}

impl From<zbus::fdo::Error> for Error {
    fn from(error: zbus::fdo::Error) -> Self {
        failed(error)
    }
}

impl From<zbus::names::Error> for Error {
    fn from(error: zbus::names::Error) -> Self {
        failed(error)
    }
}

pub fn run(args: &[String]) -> ExitCode {
    match command(args) {
        Ok(()) => ExitCode::SUCCESS,
        Err(Error::Usage(message)) => {
            eprintln!("serpantinum-core: {message}\n\n{USAGE}");
            ExitCode::from(2)
        }
        Err(Error::Failed(message)) => {
            eprintln!("serpantinum-core: {message}");
            ExitCode::FAILURE
        }
    }
}

/// Splits `--name VALUE` options from the positional arguments
fn options(args: &[String]) -> Result<(Vec<&str>, HashMap<&str, &str>)> {
    let (mut positional, mut options) = (Vec::new(), HashMap::new());
    let mut iter = args.iter().map(String::as_str);
    while let Some(arg) = iter.next() {
        if let Some(name) = arg.strip_prefix("--") {
            let value = iter.next().ok_or_else(|| usage(format!("--{name} needs a value")))?;
            options.insert(name, value);
        } else {
            positional.push(arg);
        }
    }
    Ok((positional, options))
}

fn command(args: &[String]) -> Result<()> {
    if let Some((first, rest)) = args.split_first()
        && first == "notify"
    {
        return notify_command(rest);
    }
    if let Some((first, rest)) = args.split_first()
        && first == "lyrics"
    {
        let request = lyrics::parse(rest).map_err(usage)?;
        print(&lyrics::run(&request).map_err(failed)?);
        return Ok(());
    }
    let (positional, options) = options(args)?;
    if let Some(name) = options.keys().find(|n| !matches!(**n, "interval" | "count" | "cache-dir" | "app" | "db-dir")) {
        return Err(usage(format!("unknown option --{name}")));
    }
    match positional.as_slice() {
        ["start"] => start(&connect()?),
        ["quit"] => quit(),
        ["sysinfo"] => sysinfo(),
        ["watch", "sysinfo"] => {
            let seconds = match options.get("interval") {
                Some(text) => text.parse::<f64>().ok().filter(|s| s.is_finite() && *s > 0.0),
                None => Some(2.0),
            }
            .ok_or_else(|| usage("--interval takes a number of seconds"))?;
            watch(SYSINFO_PATH, SYSINFO_INTERFACE, Lease::Every(Duration::from_secs_f64(seconds)))
        }
        ["watch", "history"] => {
            let step = match options.get("interval") {
                Some(text) => text.parse::<u32>().ok().filter(|s| (1..=60).contains(s)),
                None => Some(2),
            }
            .ok_or_else(|| usage("--interval takes whole seconds from 1 to 60"))?;
            let count = match options.get("count") {
                Some(text) => text.parse::<u32>().ok().filter(|n| *n > 0),
                None => Some(60),
            }
            .ok_or_else(|| usage("--count takes a positive number"))?;
            watch_history(step, count)
        }
        ["watch", "locks"] => watch(LOCKS_PATH, LOCKS_INTERFACE, Lease::Every(LOCKS_INTERVAL)),
        ["watch", "compositor"] => watch(COMPOSITOR_PATH, COMPOSITOR_INTERFACE, Lease::Session),
        ["watch", "brightness"] => watch(BRIGHTNESS_PATH, BRIGHTNESS_INTERFACE, Lease::Plain),
        ["watch", "network"] => watch(NETWORK_PATH, NETWORK_INTERFACE, Lease::Plain),
        ["watch", "clipboard"] => {
            // The watcher holds the lease that records the clipboard, so it goes with the shell
            // SAFETY: prctl with PR_SET_PDEATHSIG only sets a flag of this process
            unsafe { libc::prctl(libc::PR_SET_PDEATHSIG, libc::SIGTERM) };
            watch(CLIPBOARD_PATH, CLIPBOARD_INTERFACE, Lease::Env(CLIPBOARD_VARS))
        }
        ["brightness", rest @ ..] => brightness(rest),
        ["bluetooth", "agent"] => run_bluetooth_agent(),
        ["watch", "idle", marker] => watch_idle(marker),
        ["screentime", "track"] => track_screentime(),
        ["launcher", "rank"] => {
            print(&launcher::rank(&launcher::home()).to_string());
            Ok(())
        }
        ["launcher", "log", name] => {
            launcher::log_launch(&launcher::stats_dir(&launcher::home()), name, screentime::now().date);
            Ok(())
        }
        ["launcher", "files"] => {
            print(&launcher::files("", &launcher::home()).to_string());
            Ok(())
        }
        ["launcher", "files", query] => {
            print(&launcher::files(query, &launcher::home()).to_string());
            Ok(())
        }
        ["monitors"] => {
            print(
                &Json::Array(monitors::list(&Session::from_env()).iter().map(monitors::Monitor::json).collect())
                    .to_string(),
            );
            Ok(())
        }
        ["system", "can-hibernate"] => {
            print(if system::can_hibernate() { "yes" } else { "no" });
            Ok(())
        }
        ["system", "fingerprint", rest @ ..] if rest.len() <= 1 => {
            let dir = rest.first().copied().unwrap_or("/etc/pam.d");
            if system::fingerprint_available(std::path::Path::new(dir)) { Ok(()) } else { std::process::exit(1) }
        }
        ["screentime", "stats", rest @ ..] if rest.len() <= 1 => {
            screentime_stats(rest.first().copied(), options.get("app").copied(), options.get("db-dir").copied())
        }
        ["clipboard", rest @ ..] => clipboard(rest, options.get("cache-dir").copied()),
        ["wallpaper", "index", src, cache, rest @ ..] if rest.len() <= 1 => {
            let run = rest.first().copied().unwrap_or(cache);
            let index =
                wallpaper::index(src, std::path::Path::new(cache), std::path::Path::new(run)).map_err(failed)?;
            print(index.trim_end());
            Ok(())
        }
        ["presets", mode, presets_dir, widgets_dir, rest @ ..] if rest.len() <= 2 => {
            let request = presets::Request {
                mode,
                presets_dir: std::path::Path::new(presets_dir),
                widgets_dir: std::path::Path::new(widgets_dir),
                path: rest.first().map(std::path::Path::new),
                json: rest.get(1).copied(),
            };
            if let Some(line) = presets::run(&request).map_err(failed)? {
                print(&line);
            }
            Ok(())
        }
        [] => Err(usage("no command")),
        _ => Err(usage(format!("unknown command: {}", positional.join(" ")))),
    }
}

fn notify_command(args: &[String]) -> Result<()> {
    let (request, wait) = notify::parse(args).map_err(usage)?;
    if let Some(action) = notify::send(&request, wait).map_err(|e| failed(format!("cannot notify: {e}")))? {
        print(&action);
    }
    Ok(())
}

fn connect() -> Result<Connection> {
    Connection::session().map_err(|e| failed(format!("cannot connect to the session bus: {e}")))
}

fn running(conn: &Connection) -> Result<bool> {
    Ok(DBusProxy::new(conn)?.name_has_owner(BusName::try_from(BUS_NAME)?)?)
}

/// The version of the daemon on the bus, or None when it serves none
fn daemon_version(conn: &Connection) -> Option<String> {
    Proxy::new(conn, BUS_NAME, "/", CORE_INTERFACE).ok()?.get_property::<String>("Version").ok()
}

/// Starts the daemon unless one of this version runs. A daemon of another version, left running
/// by an upgrade, is stopped first, since it may lack what this client asks for.
fn start(conn: &Connection) -> Result<()> {
    if running(conn)? {
        if daemon_version(conn).as_deref() == Some(env!("CARGO_PKG_VERSION")) {
            return Ok(());
        }
        stop(conn)?;
    }
    let exe = std::env::current_exe().map_err(|e| failed(format!("cannot find this program: {e}")))?;
    let mut daemon = Command::new(exe);
    daemon.stdin(Stdio::null()).stdout(Stdio::null()).stderr(Stdio::null());
    // SAFETY: setsid is async-signal-safe, so it may run between fork and exec. A session of its own
    // keeps the daemon alive when the caller's process group goes away.
    unsafe {
        daemon.pre_exec(|| {
            libc::setsid();
            Ok(())
        });
    }
    let mut child = daemon.spawn().map_err(|e| failed(format!("cannot start the daemon: {e}")))?;
    let deadline = Instant::now() + WAIT;
    while Instant::now() < deadline {
        if running(conn)? {
            return Ok(());
        }
        // A daemon that lost a race to another one exits successfully, and the winner is waited for
        if let Ok(Some(status)) = child.try_wait()
            && !status.success()
        {
            return Err(failed(format!("the daemon exited at start ({status})")));
        }
        sleep(POLL);
    }
    Err(failed("the daemon did not appear on the bus"))
}

fn quit() -> Result<()> {
    let conn = connect()?;
    if !running(&conn)? {
        return Ok(());
    }
    stop(&conn)
}

fn stop(conn: &Connection) -> Result<()> {
    Proxy::new(conn, BUS_NAME, "/", CORE_INTERFACE)?.call_method("Quit", &())?;
    let deadline = Instant::now() + STOP_WAIT;
    while Instant::now() < deadline {
        if !running(conn)? {
            return Ok(());
        }
        sleep(POLL);
    }
    Err(failed("the daemon did not stop"))
}

/// `RamPercent` as `ramPercent`
fn json_key(name: &str) -> String {
    let mut chars = name.chars();
    chars.next().map(|first| first.to_lowercase().chain(chars).collect()).unwrap_or_default()
}

fn json_value(name: &str, value: &Value) -> Json {
    match value {
        Value::Str(s) if JSON_PROPERTIES.contains(&name) => serde_json::from_str(s.as_str()).unwrap_or(Json::Null),
        Value::Bool(b) => (*b).into(),
        Value::U32(n) => (*n).into(),
        Value::U64(n) => (*n).into(),
        Value::I32(n) => (*n).into(),
        Value::F64(f) => serde_json::Number::from_f64(*f).map(Json::Number).unwrap_or(Json::Null),
        Value::Str(s) => s.as_str().into(),
        _ => Json::Null,
    }
}

fn merge<'a>(state: &mut Map<String, Json>, values: impl IntoIterator<Item = (&'a str, &'a Value<'a>)>) {
    for (name, value) in values {
        if !HIDDEN_PROPERTIES.contains(&name) {
            state.insert(json_key(name), json_value(name, value));
        }
    }
}

fn print(line: &str) {
    let mut out = std::io::stdout().lock();
    if writeln!(out, "{line}").and_then(|_| out.flush()).is_err() {
        // Nobody reads any more
        std::process::exit(0);
    }
}

fn properties<'a>(conn: &Connection, path: &'a str) -> Result<PropertiesProxy<'a>> {
    Ok(PropertiesProxy::builder(conn)
        .destination(BUS_NAME)?
        .path(path)?
        .cache_properties(CacheProperties::No)
        .build()?)
}

/// The properties, and whether they are current: a sampled feed holds the last sample taken, maybe
/// long ago, until the fresh one a subscription brings, and a feed with `Ready` is current once it
/// says so
fn snapshot(props: &PropertiesProxy, interface: &str) -> Result<(Map<String, Json>, bool)> {
    let all = props.get_all(InterfaceName::try_from(interface)?)?;
    let mut state = Map::new();
    merge(&mut state, all.iter().map(|(name, value)| (name.as_str(), &**value)));
    let ready = all.get("Ready").is_none_or(|v| **v == Value::Bool(true));
    Ok((state, ready && !all.contains_key("Samples")))
}

fn subscribe(conn: &Connection, path: &str, interface: &str, lease: Lease) -> Result<()> {
    let proxy = Proxy::new(conn, BUS_NAME, path, interface)?;
    match lease {
        Lease::Every(every) => {
            let milliseconds = u32::try_from(every.as_millis()).unwrap_or(u32::MAX);
            proxy.call_method("Subscribe", &(milliseconds,))?;
        }
        Lease::Session => {
            proxy.call_method("Subscribe", &(Session::from_env().vars(),))?;
        }
        Lease::Env(names) => {
            let env: HashMap<&str, String> =
                names.iter().filter_map(|k| Some((*k, std::env::var(k).ok().filter(|v| !v.is_empty())?))).collect();
            proxy.call_method("Subscribe", &(env,))?;
        }
        Lease::Plain => {
            proxy.call_method("Subscribe", &())?;
        }
    }
    Ok(())
}

fn sysinfo() -> Result<()> {
    let conn = connect()?;
    start(&conn)?;
    let props = properties(&conn, SYSINFO_PATH)?;
    let changes = props.receive_properties_changed()?;
    let (sampled, wait) = mpsc::channel();
    std::thread::spawn(move || {
        for signal in changes {
            if signal.args().is_ok_and(|args| args.changed_properties().contains_key("Samples")) {
                let _ = sampled.send(());
                return;
            }
        }
    });
    subscribe(&conn, SYSINFO_PATH, SYSINFO_INTERFACE, Lease::Every(WAIT))?;
    let _ = wait.recv_timeout(WAIT + Duration::from_secs(1));
    print(&Json::Object(snapshot(&props, SYSINFO_INTERFACE)?.0).to_string());
    Ok(())
}

/// Prints the properties now and after every change. When the daemon goes away it is started
/// again, and the lease taken again.
fn watch(path: &'static str, interface: &'static str, lease: Lease) -> Result<()> {
    let conn = connect()?;
    start(&conn)?;
    let props = properties(&conn, path)?;
    let changes = props.receive_properties_changed()?;
    let owners = DBusProxy::new(&conn)?.receive_name_owner_changed_with_args(&[(0, BUS_NAME)])?;

    let state = Arc::new(Mutex::new((Map::new(), false)));
    let resubscribe = {
        let (conn, state) = (conn.clone(), state.clone());
        move || -> Result<()> {
            let props = properties(&conn, path)?;
            subscribe(&conn, path, interface, lease)?;
            let mut state = state.lock().unwrap();
            let (values, current) = snapshot(&props, interface)?;
            *state = (values, current || matches!(lease, Lease::Every(_)));
            if current {
                print(&Json::Object(state.0.clone()).to_string());
            }
            Ok(())
        }
    };
    resubscribe()?;

    let restarter = conn.clone();
    std::thread::spawn(move || {
        for signal in owners {
            let Ok(args) = signal.args() else { continue };
            let outcome = if args.new_owner().is_some() {
                resubscribe()
            } else {
                sleep(RESTART_DELAY);
                start(&restarter)
            };
            if let Err(Error::Failed(message) | Error::Usage(message)) = outcome {
                eprintln!("serpantinum-core: {message}");
            }
        }
    });

    for signal in changes {
        let Ok(args) = signal.args() else { continue };
        if args.interface_name().as_str() != interface {
            continue;
        }
        let changed = args.changed_properties();
        let mut state = state.lock().unwrap();
        merge(&mut state.0, changed.iter().map(|(name, value)| (*name, value)));
        if let Some(Value::Bool(ready)) = changed.get("Ready") {
            state.1 = *ready;
        }
        if state.1 {
            print(&Json::Object(state.0.clone()).to_string());
        }
    }
    Err(failed("lost the session bus"))
}

/// Prints the history series now and each time a bucket completes. When the daemon goes away it is
/// started again.
fn watch_history(step: u32, count: u32) -> Result<()> {
    let conn = connect()?;
    start(&conn)?;
    let mut last = String::new();
    loop {
        let reply = Proxy::new(&conn, BUS_NAME, SYSINFO_PATH, SYSINFO_INTERFACE)
            .and_then(|proxy| proxy.call::<_, _, (String, u32)>("History", &(step, count)));
        match reply {
            Ok((series, wait)) => {
                if series != last {
                    print(&series);
                    last = series;
                }
                sleep(Duration::from_millis(wait.into()) + HISTORY_MARGIN);
            }
            Err(_) => {
                sleep(RESTART_DELAY);
                start(&conn)?;
            }
        }
    }
}

/// The shell's idle helper protocol on stdin and stdout, served by the daemon while this runs
fn watch_idle(marker: &str) -> Result<()> {
    // SAFETY: prctl with PR_SET_PDEATHSIG only sets a flag of this process
    unsafe { libc::prctl(libc::PR_SET_PDEATHSIG, libc::SIGTERM) };
    let conn = connect()?;
    start(&conn)?;
    let proxy = Proxy::new(&conn, BUS_NAME, IDLE_PATH, IDLE_INTERFACE)?;
    let rule =
        zbus::MatchRule::builder().msg_type(zbus::message::Type::Signal).sender(BUS_NAME)?.path(IDLE_PATH)?.build();
    let signals = zbus::blocking::MessageIterator::for_match_rule(rule, &conn, None)?;
    let owners = DBusProxy::new(&conn)?.receive_name_owner_changed_with_args(&[(0, BUS_NAME)])?;

    let shown: Arc<Mutex<Option<bool>>> = Arc::default();
    let show = {
        let shown = shown.clone();
        move |inhibited: bool| {
            let mut shown = shown.lock().unwrap();
            if *shown != Some(inhibited) {
                *shown = Some(inhibited);
                print(if inhibited { "inhibit 1" } else { "inhibit 0" });
            }
        }
    };
    let sleep_lock: Arc<Mutex<Option<bool>>> = Arc::default();
    let marker = marker.to_owned();
    let resubscribe = {
        let (proxy, sleep_lock, show) = (proxy.clone(), sleep_lock.clone(), show.clone());
        move || -> Result<()> {
            proxy.call_method("Subscribe", &(marker.as_str(),))?;
            if let Some(on) = *sleep_lock.lock().unwrap() {
                proxy.call_method("SetSleepLock", &(on,))?;
            }
            show(proxy.get_property::<bool>("Inhibited")?);
            Ok(())
        }
    };
    resubscribe()?;

    let restarter = conn.clone();
    std::thread::spawn(move || {
        for signal in owners {
            let Ok(args) = signal.args() else { continue };
            let outcome = if args.new_owner().is_some() {
                resubscribe()
            } else {
                sleep(RESTART_DELAY);
                start(&restarter)
            };
            if let Err(Error::Failed(message) | Error::Usage(message)) = outcome {
                eprintln!("serpantinum-core: {message}");
            }
        }
    });

    std::thread::spawn(move || {
        for line in std::io::stdin().lines() {
            let Ok(line) = line else { break };
            let on = match line.trim() {
                "sleep-lock on" => true,
                "sleep-lock off" => false,
                _ => continue,
            };
            *sleep_lock.lock().unwrap() = Some(on);
            if let Err(error) = proxy.call_method("SetSleepLock", &(on,)) {
                eprintln!("serpantinum-core: {error}");
            }
        }
        // The shell closed the pipe, so it is gone
        std::process::exit(0);
    });

    for message in signals.flatten() {
        let header = message.header();
        match header.member().map(|m| m.as_str()) {
            Some("Sleep") => print("sleep"),
            Some("Wake") => print("wake"),
            Some("Log") => {
                if let Ok(line) = message.body().deserialize::<String>() {
                    print(&format!("log {line}"));
                }
            }
            Some("PropertiesChanged") => {
                let body = message.body();
                let Ok((_, changed, _)) =
                    body.deserialize::<(String, HashMap<String, zbus::zvariant::Value>, Vec<String>)>()
                else {
                    continue;
                };
                if let Some(Value::Bool(inhibited)) = changed.get("Inhibited") {
                    show(*inhibited);
                }
            }
            _ => {}
        }
    }
    Err(failed("lost the session bus"))
}

fn run_bluetooth_agent() -> Result<()> {
    // SAFETY: prctl with PR_SET_PDEATHSIG only sets a flag of this process
    unsafe { libc::prctl(libc::PR_SET_PDEATHSIG, libc::SIGTERM) };
    let conn = connect()?;
    start(&conn)?;
    let owners = DBusProxy::new(&conn)?.receive_name_owner_changed_with_args(&[(0, BUS_NAME)])?;
    let env: HashMap<String, String> =
        BLUETOOTH_VARS.iter().filter_map(|k| Some((k.to_string(), std::env::var(k).ok()?))).collect();
    let subscribe = || -> Result<()> {
        Proxy::new(&conn, BUS_NAME, BLUETOOTH_PATH, BLUETOOTH_INTERFACE)?.call_method("Subscribe", &(&env,))?;
        Ok(())
    };
    subscribe()?;
    for signal in owners {
        let Ok(args) = signal.args() else { continue };
        let outcome = if args.new_owner().is_some() {
            subscribe()
        } else {
            sleep(RESTART_DELAY);
            start(&conn)
        };
        if let Err(Error::Failed(message) | Error::Usage(message)) = outcome {
            eprintln!("serpantinum-core: {message}");
        }
    }
    Err(failed("lost the session bus"))
}

/// Holds the screen time lease for as long as this runs, taken again when the daemon restarts
fn track_screentime() -> Result<()> {
    let conn = connect()?;
    start(&conn)?;
    let owners = DBusProxy::new(&conn)?.receive_name_owner_changed_with_args(&[(0, BUS_NAME)])?;
    let env: HashMap<String, String> = SCREENTIME_VARS
        .iter()
        .chain(SESSION_VARS)
        .filter_map(|k| Some((k.to_string(), std::env::var(k).ok()?)))
        .collect();
    let subscribe = || -> Result<()> {
        Proxy::new(&conn, BUS_NAME, SCREENTIME_PATH, SCREENTIME_INTERFACE)?.call_method("Subscribe", &(&env,))?;
        Ok(())
    };
    subscribe()?;
    for signal in owners {
        let Ok(args) = signal.args() else { continue };
        let outcome = if args.new_owner().is_some() {
            subscribe()
        } else {
            sleep(RESTART_DELAY);
            start(&conn)
        };
        if let Err(Error::Failed(message) | Error::Usage(message)) = outcome {
            eprintln!("serpantinum-core: {message}");
        }
    }
    Err(failed("lost the session bus"))
}

/// The statistics of a day straight from the database, as the wellbeing page asks for them
fn screentime_stats(date: Option<&str>, app: Option<&str>, db_dir: Option<&str>) -> Result<()> {
    let home = std::env::var_os("HOME").map(PathBuf::from).unwrap_or_default();
    let dir = db_dir
        .map(PathBuf::from)
        .or_else(|| std::env::var_os("QS_STATE_FOCUSTIME").map(PathBuf::from))
        .unwrap_or_else(|| home.join(".local/state/quickshell/focustime"));
    screentime::migrate(&dir, &home);
    let db = dir.join("focustime.db");
    if !db.exists() {
        print(
            &serde_json::json!({
                "total": 0, "average": 0, "week_range": "", "yesterday": 0, "current": "History",
                "apps": [], "week_apps": [], "week": [], "month": [], "hourly": vec![0; 48],
                "week_heatmap": vec![[0; 24]; 7], "peak_usage_str": "N/A", "all_known_apps": [],
            })
            .to_string(),
        );
        return Ok(());
    }
    let conn = rusqlite::Connection::open_with_flags(&db, rusqlite::OpenFlags::SQLITE_OPEN_READ_ONLY)
        .map_err(|e| failed(format!("cannot open {}: {e}", db.display())))?;
    let target = screentime::target_date(date);
    let label = date.map_or_else(|| target.iso(), str::to_owned);
    print(&screentime::stats(&conn, target, &label, app, app.unwrap_or("History")).to_string());
    Ok(())
}

fn brightness(args: &[&str]) -> Result<()> {
    let conn = connect()?;
    start(&conn)?;
    let proxy = Proxy::new(&conn, BUS_NAME, BRIGHTNESS_PATH, BRIGHTNESS_INTERFACE)?;
    let percent: i32 = match args {
        [] | ["get"] => proxy.call("Get", &())?,
        ["set", value] => {
            let value = value.parse::<i64>().map_err(|_| usage(format!("not a number: {value}")))?;
            proxy.call("Set", &(value.clamp(0, 100) as u32,))?
        }
        ["raise"] => proxy.call("Step", &(true,))?,
        ["lower"] => proxy.call("Step", &(false,))?,
        ["backend"] => {
            print(&proxy.get_property::<String>("Backend")?);
            return Ok(());
        }
        _ => return Err(usage("brightness takes get, set PERCENT, raise, lower or backend")),
    };
    print(&percent.to_string());
    Ok(())
}

fn default_cache_dir() -> PathBuf {
    let env = |name| std::env::var_os(name).filter(|v| !v.is_empty()).map(PathBuf::from);
    env("QS_CACHE_CLIPBOARD").unwrap_or_else(|| {
        env("QS_CACHE_DIR")
            .or_else(|| env("XDG_CACHE_HOME").map(|c| c.join("serpantinum")))
            .unwrap_or_else(|| env("HOME").unwrap_or_default().join(".cache/serpantinum"))
            .join("clipboard")
    })
}

fn open_store() -> Result<Store> {
    Store::open(&clipboard::store_path(&launcher::home())).map_err(failed)
}

fn clipboard_vars() -> BTreeMap<String, String> {
    CLIPBOARD_VARS
        .iter()
        .filter_map(|k| Some((k.to_string(), std::env::var(k).ok().filter(|v| !v.is_empty())?)))
        .collect()
}

/// Serves the parts framed on stdin as the selection until something else is copied, printing
/// "ready" once the compositor took them
fn hold_clipboard() -> Result<()> {
    let mut input = Vec::new();
    std::io::Read::read_to_end(&mut std::io::stdin(), &mut input).map_err(failed)?;
    let parts = clipboard::decode_parts(&input).ok_or_else(|| failed("the parts to hold are garbled"))?;
    clipboard::wayland::hold(&clipboard_vars(), parts, || print("ready")).map_err(failed)
}

/// The commands that read the history file themselves, so they need neither the daemon nor the
/// shell
fn clipboard_offline(args: &[&str]) -> Option<Result<()>> {
    let outcome = match args {
        ["hold"] => hold_clipboard(),
        ["export"] => open_store().and_then(|store| {
            for line in clipboard::export_lines(&store).map_err(failed)? {
                print(&line);
            }
            Ok(())
        }),
        ["decode", rest @ ..] if rest.len() <= 1 => (|| {
            let line = match rest.first() {
                Some(line) => line.to_string(),
                None => {
                    let mut line = String::new();
                    std::io::stdin().read_line(&mut line).map_err(failed)?;
                    line
                }
            };
            let id = clipboard::line_id(&line).ok_or_else(|| failed(format!("not an entry: {}", line.trim())))?;
            let (_, data) = clipboard::primary(&open_store()?, id)
                .map_err(failed)?
                .ok_or_else(|| failed(format!("there is no entry {id}")))?;
            let mut out = std::io::stdout().lock();
            out.write_all(&data).and_then(|()| out.flush()).map_err(failed)
        })(),
        ["export-db", path] => open_store().and_then(|store| {
            let items = clipboard::cliphist_items(&store).map_err(failed)?;
            clipboard::cliphist::export(std::path::Path::new(path), &items).map_err(failed)
        }),
        _ => return None,
    };
    Some(outcome)
}

fn clipboard(args: &[&str], cache_dir: Option<&str>) -> Result<()> {
    if let Some(outcome) = clipboard_offline(args) {
        return outcome;
    }
    let cache = cache_dir.map(PathBuf::from).unwrap_or_else(default_cache_dir).to_string_lossy().into_owned();
    let number = |text: &str| text.parse::<u32>().map_err(|_| usage(format!("not a number: {text}")));
    let conn = connect()?;
    let call = |method: &str, body: &dyn Fn(&Proxy) -> zbus::Result<()>| -> Result<()> {
        start(&conn)?;
        let proxy = Proxy::new(&conn, BUS_NAME, CLIPBOARD_PATH, CLIPBOARD_INTERFACE)?;
        body(&proxy).map_err(|e| failed(format!("{method} failed: {e}")))
    };
    match args {
        ["list", offset, limit] => {
            let (offset, limit) = (number(offset)?, number(limit)?);
            call("List", &|proxy| {
                let page: String = proxy.call("List", &(cache.as_str(), offset, limit))?;
                print(&page);
                Ok(())
            })
        }
        ["text", id] => call("Text", &|proxy| {
            let text: String = proxy.call("Text", &(*id,))?;
            let mut out = std::io::stdout().lock();
            let _ = out.write_all(text.as_bytes()).and_then(|()| out.flush());
            Ok(())
        }),
        ["copy", line] => {
            let id = clipboard::line_id(line).ok_or_else(|| usage(format!("not an entry: {line}")))?;
            let copied = std::cell::Cell::new(false);
            let _ = call("Copy", &|proxy| {
                copied.set(proxy.call("Copy", &(id.to_string(),))?);
                Ok(())
            });
            if copied.get() {
                return Ok(());
            }
            let mut store = open_store()?;
            let parts = store.parts(id).map_err(failed)?;
            if parts.is_empty() {
                return Err(failed(format!("there is no entry {id}")));
            }
            clipboard::spawn_hold(&clipboard_vars(), &parts).map_err(failed)?;
            store.touch(id, clipboard::wayland::now_ms()).map_err(failed)?;
            Ok(())
        }
        ["pin", id] => call("TogglePin", &|proxy| proxy.call("TogglePin", &(cache.as_str(), *id))),
        ["delete", id] => call("Delete", &|proxy| proxy.call("Delete", &(cache.as_str(), *id))),
        ["wipe"] => call("Wipe", &|proxy| proxy.call("Wipe", &(cache.as_str(),))),
        _ => Err(usage(
            "clipboard takes list OFFSET LIMIT, text ID, copy ID, pin ID, delete ID, wipe, export, decode [ID] or export-db PATH",
        )),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn property_names_become_camel_case_keys() {
        assert_eq!(json_key("RamPercent"), "ramPercent");
        assert_eq!(json_key("Cpu"), "cpu");
        assert_eq!(json_key(""), "");
    }

    #[test]
    fn options_are_split_from_positional_arguments() {
        let args: Vec<String> = ["watch", "--interval", "4", "sysinfo"].map(String::from).to_vec();
        let (positional, options) = options(&args).unwrap();
        assert_eq!(positional, ["watch", "sysinfo"]);
        assert_eq!(options.get("interval"), Some(&"4"));
        assert!(super::options(&["--cache-dir".to_owned()]).is_err());
    }

    #[test]
    fn the_sample_counter_stays_out_of_the_output() {
        let mut state = Map::new();
        let (cpu, samples, ready) = (Value::U32(7), Value::U64(3), Value::Bool(true));
        merge(&mut state, [("Cpu", &cpu), ("Samples", &samples), ("Ready", &ready)]);
        assert_eq!(Json::Object(state).to_string(), r#"{"cpu":7}"#);
    }

    #[test]
    fn json_properties_are_printed_as_json() {
        let mut state = Map::new();
        let (windows, name) = (Value::from(r#"[{"id":1}]"#), Value::from("[sway]"));
        merge(&mut state, [("Windows", &windows), ("Name", &name)]);
        assert_eq!(Json::Object(state).to_string(), r#"{"windows":[{"id":1}],"name":"[sway]"}"#);
    }
}
