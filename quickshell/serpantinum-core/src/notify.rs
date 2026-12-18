//! Desktop notifications sent to the session's notification server, with buttons: a notification
//! with actions waits for one to be clicked and tells which, as `notify-send --action` does. The
//! call matches libnotify's: the icon goes in the `image-path` hint, not the app icon field, and
//! the app is called notify-send unless named.

use std::collections::HashMap;
use std::sync::{Arc, Mutex, mpsc};
use std::time::Duration;

use zbus::blocking::fdo::DBusProxy;
use zbus::blocking::{Connection, MessageIterator};
use zbus::message::Type;
use zbus::zvariant::Value;
use zbus::{MatchRule, Message};

const SERVER: &str = "org.freedesktop.Notifications";
const PATH: &str = "/org/freedesktop/Notifications";

#[derive(Debug, PartialEq)]
pub struct Request {
    pub app: String,
    pub urgency: u8,
    pub icon: String,
    pub actions: Vec<(String, String)>,
    pub summary: String,
    pub body: String,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum PromptOutcome {
    Action(String),
    Closed,
    TimedOut,
    Canceled,
}

#[derive(Default)]
struct CancelState {
    canceled: bool,
    waiter: Option<mpsc::Sender<PromptOutcome>>,
}

#[derive(Clone, Default)]
pub struct CancelHandle(Arc<Mutex<CancelState>>);

impl CancelHandle {
    pub fn new() -> Self {
        Self::default()
    }

    pub fn cancel(&self) {
        let waiter = {
            let mut state = self.0.lock().unwrap();
            state.canceled = true;
            state.waiter.take()
        };
        if let Some(tx) = waiter {
            let _ = tx.send(PromptOutcome::Canceled);
        }
    }

    pub fn is_canceled(&self) -> bool {
        self.0.lock().unwrap().canceled
    }

    fn attach(&self, tx: mpsc::Sender<PromptOutcome>) -> bool {
        let mut state = self.0.lock().unwrap();
        if state.canceled {
            return false;
        }
        state.waiter = Some(tx);
        true
    }

    fn detach(&self) {
        self.0.lock().unwrap().waiter = None;
    }
}

/// `[--app NAME] [--urgency low|normal|critical] [--icon ICON] [--action NAME=LABEL]... [--no-wait] [--]
/// SUMMARY [BODY]`, and whether to wait for a button: --no-wait leaves the click to the server
pub fn parse(args: &[String]) -> Result<(Request, bool), String> {
    let mut request = Request {
        app: "notify-send".into(),
        urgency: 1,
        icon: String::new(),
        actions: Vec::new(),
        summary: String::new(),
        body: String::new(),
    };
    let mut wait = true;
    let mut text = Vec::new();
    let mut iter = args.iter();
    while let Some(arg) = iter.next() {
        if arg == "--" {
            text.extend(iter.by_ref().cloned());
            break;
        }
        let Some(name) = arg.strip_prefix("--") else {
            text.push(arg.clone());
            continue;
        };
        if name == "no-wait" {
            wait = false;
            continue;
        }
        let value = iter.next().ok_or_else(|| format!("--{name} needs a value"))?.clone();
        match name {
            "app" => request.app = value,
            "icon" => request.icon = value,
            "urgency" => {
                request.urgency = match value.as_str() {
                    "low" => 0,
                    "normal" => 1,
                    "critical" => 2,
                    _ => return Err("--urgency takes low, normal or critical".into()),
                }
            }
            "action" => {
                let (key, label) = value
                    .split_once('=')
                    .filter(|(key, _)| !key.is_empty())
                    .ok_or_else(|| "--action takes NAME=LABEL".to_string())?;
                request.actions.push((key.into(), label.into()));
            }
            _ => return Err(format!("unknown option --{name}")),
        }
    }
    let mut text = text.into_iter();
    match (text.next(), text.next(), text.next()) {
        (Some(summary), body, None) => {
            request.summary = summary;
            request.body = body.unwrap_or_default();
            Ok((request, wait))
        }
        _ => Err("notify takes a summary and an optional body".into()),
    }
}

fn subscribe_signals(conn: &Connection) -> zbus::Result<MessageIterator> {
    let messages = MessageIterator::from(conn);
    let dbus = DBusProxy::new(conn)?;
    dbus.add_match_rule(MatchRule::builder().msg_type(Type::Signal).interface(SERVER)?.path(PATH)?.build())?;
    dbus.add_match_rule(
        MatchRule::builder()
            .msg_type(Type::Signal)
            .sender("org.freedesktop.DBus")?
            .interface("org.freedesktop.DBus")?
            .member("NameOwnerChanged")?
            .arg(0, SERVER)?
            .build(),
    )?;
    Ok(messages)
}

pub fn notify_id(conn: &Connection, request: &Request, replaces_id: u32, expire_timeout: i32) -> zbus::Result<u32> {
    let actions: Vec<&str> = request.actions.iter().flat_map(|(key, label)| [key.as_str(), label.as_str()]).collect();
    let mut hints: HashMap<&str, Value> =
        HashMap::from([("urgency", Value::U8(request.urgency)), ("sender-pid", Value::I64(std::process::id().into()))]);
    if !request.icon.is_empty() {
        hints.insert("image-path", Value::from(request.icon.as_str()));
    }
    conn.call_method(
        Some(SERVER),
        PATH,
        Some(SERVER),
        "Notify",
        &(&request.app, replaces_id, "", &request.summary, &request.body, actions, hints, expire_timeout),
    )?
    .body()
    .deserialize()
}

pub fn close(conn: &Connection, id: u32) -> zbus::Result<()> {
    conn.call_method(Some(SERVER), PATH, Some(SERVER), "CloseNotification", &(id,))?;
    Ok(())
}

pub fn send(request: &Request, wait: bool) -> zbus::Result<Option<String>> {
    let conn = Connection::session()?;
    let messages = if wait && !request.actions.is_empty() { Some(subscribe_signals(&conn)?) } else { None };
    let id = notify_id(&conn, request, 0, -1)?;
    let Some(messages) = messages else { return Ok(None) };
    for message in messages {
        if let Some(outcome) = outcome(&message?, id) {
            return Ok(outcome);
        }
    }
    Ok(None)
}

pub fn prompt(
    request: &Request,
    replaces_id: u32,
    expire_timeout: i32,
    timeout: Duration,
    cancel: &CancelHandle,
) -> zbus::Result<PromptOutcome> {
    if cancel.is_canceled() {
        return Ok(PromptOutcome::Canceled);
    }
    let conn = Connection::session()?;
    prompt_on(conn, request, replaces_id, expire_timeout, timeout, cancel)
}

pub fn prompt_on(
    conn: Connection,
    request: &Request,
    replaces_id: u32,
    expire_timeout: i32,
    timeout: Duration,
    cancel: &CancelHandle,
) -> zbus::Result<PromptOutcome> {
    if cancel.is_canceled() {
        let _ = conn.close();
        return Ok(PromptOutcome::Canceled);
    }
    let messages = subscribe_signals(&conn)?;
    let id = match notify_id(&conn, request, replaces_id, expire_timeout) {
        Ok(id) => id,
        Err(error) => {
            let _ = conn.close();
            return Err(error);
        }
    };
    let (tx, rx) = mpsc::channel();
    if !cancel.attach(tx.clone()) {
        let _ = close(&conn, id);
        let _ = conn.close();
        return Ok(PromptOutcome::Canceled);
    }
    let reader = std::thread::spawn(move || {
        for message in messages {
            let Ok(message) = message else {
                let _ = tx.send(PromptOutcome::Closed);
                return;
            };
            if let Some(result) = outcome(&message, id) {
                let _ = tx.send(match result {
                    Some(action) => PromptOutcome::Action(action),
                    None => PromptOutcome::Closed,
                });
                return;
            }
        }
        let _ = tx.send(PromptOutcome::Closed);
    });
    let result = match rx.recv_timeout(timeout) {
        Ok(outcome) => outcome,
        Err(mpsc::RecvTimeoutError::Timeout) => PromptOutcome::TimedOut,
        Err(mpsc::RecvTimeoutError::Disconnected) => PromptOutcome::Closed,
    };
    cancel.detach();
    if !matches!(result, PromptOutcome::Closed) {
        let _ = close(&conn, id);
    }
    let _ = conn.close();
    let _ = reader.join();
    Ok(result)
}

/// What a signal means for notification `id`: `None` when it is about something else
fn outcome(message: &Message, id: u32) -> Option<Option<String>> {
    let header = message.header();
    let member = header.member()?.as_str();
    let body = message.body();
    match member {
        "ActionInvoked" => body.deserialize::<(u32, String)>().ok().filter(|(i, _)| *i == id).map(|(_, a)| Some(a)),
        "NotificationClosed" => body.deserialize::<(u32, u32)>().ok().filter(|(i, _)| *i == id).map(|_| None),
        "NameOwnerChanged" => body
            .deserialize::<(String, String, String)>()
            .ok()
            .filter(|(name, _, owner)| name == SERVER && owner.is_empty())
            .map(|_| None),
        _ => None,
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn args(list: &[&str]) -> Vec<String> {
        list.iter().map(|s| s.to_string()).collect()
    }

    #[test]
    fn parses_every_option() {
        let request = parse(&args(&[
            "--app",
            "Shot",
            "--urgency",
            "critical",
            "--icon",
            "/a.png",
            "--action",
            "default=Open folder",
            "--action",
            "later=",
            "Saved",
            "In ~/Pictures",
        ]))
        .unwrap()
        .0;
        assert_eq!(
            request,
            Request {
                app: "Shot".into(),
                urgency: 2,
                icon: "/a.png".into(),
                actions: vec![("default".into(), "Open folder".into()), ("later".into(), String::new())],
                summary: "Saved".into(),
                body: "In ~/Pictures".into(),
            }
        );
    }

    #[test]
    fn defaults_to_normal_urgency_and_an_empty_body() {
        let (request, wait) = parse(&args(&["Hello"])).unwrap();
        assert!(wait);
        assert_eq!((request.app.as_str(), request.urgency, request.body.as_str()), ("notify-send", 1, ""));
        assert!(request.actions.is_empty());
    }

    #[test]
    fn takes_text_after_a_double_dash_as_is() {
        let (request, _) = parse(&args(&["--app", "A", "--", "--summary", "--body"])).unwrap();
        assert_eq!((request.summary.as_str(), request.body.as_str()), ("--summary", "--body"));
    }

    #[test]
    fn keeps_equals_signs_in_action_labels() {
        let (request, _) = parse(&args(&["--action", "go=a=b", "S"])).unwrap();
        assert_eq!(request.actions, vec![("go".into(), "a=b".into())]);
    }

    #[test]
    fn no_wait_takes_no_value_and_is_text_after_a_double_dash() {
        let (request, wait) = parse(&args(&["--no-wait", "--action", "open=Open", "S", "B"])).unwrap();
        assert!(!wait);
        assert_eq!((request.summary.as_str(), request.body.as_str()), ("S", "B"));
        let (request, wait) = parse(&args(&["--", "--no-wait"])).unwrap();
        assert!(wait);
        assert_eq!(request.summary, "--no-wait");
    }

    #[test]
    fn rejects_bad_arguments() {
        for bad in [
            &["--urgency", "high", "S"][..],
            &["--action", "nolabel", "S"],
            &["--action", "=Label", "S"],
            &["--color", "red", "S"],
            &["S", "--app"],
            &[],
            &["one", "two", "three"],
        ] {
            assert!(parse(&args(bad)).is_err(), "{bad:?}");
        }
    }

    type ReceivedList = Arc<Mutex<Vec<(u32, u32, i32)>>>;
    type ClosedList = Arc<Mutex<Vec<u32>>>;

    struct MockServer {
        next: u32,
        received: ReceivedList,
        closed: ClosedList,
    }

    #[zbus::interface(name = "org.freedesktop.Notifications")]
    impl MockServer {
        #[allow(clippy::too_many_arguments)]
        fn notify(
            &mut self,
            _app: String,
            replaces: u32,
            _icon: String,
            _summary: String,
            _body: String,
            _actions: Vec<String>,
            _hints: HashMap<String, zbus::zvariant::OwnedValue>,
            expire: i32,
        ) -> u32 {
            self.next += 1;
            self.received.lock().unwrap().push((self.next, replaces, expire));
            self.next
        }

        fn close_notification(&self, id: u32) {
            self.closed.lock().unwrap().push(id);
        }
    }

    struct TestBus {
        daemon: std::process::Child,
        address: String,
    }

    impl Drop for TestBus {
        fn drop(&mut self) {
            let _ = self.daemon.kill();
            let _ = self.daemon.wait();
        }
    }

    fn test_bus() -> Option<TestBus> {
        use std::io::{BufRead, BufReader};
        use std::process::{Command, Stdio};
        let mut daemon = Command::new("dbus-daemon")
            .args(["--session", "--nofork", "--print-address=1"])
            .stdout(Stdio::piped())
            .stderr(Stdio::null())
            .spawn()
            .ok()?;
        let mut address = String::new();
        BufReader::new(daemon.stdout.take()?).read_line(&mut address).ok()?;
        Some(TestBus { daemon, address: address.trim().to_string() })
    }

    fn start_mock_server(bus: &TestBus) -> (Connection, ReceivedList, ClosedList) {
        let received = Arc::default();
        let closed = Arc::default();
        let server = MockServer { next: 0, received: Arc::clone(&received), closed: Arc::clone(&closed) };
        let conn = zbus::blocking::connection::Builder::address(bus.address.as_str())
            .unwrap()
            .name(SERVER)
            .unwrap()
            .serve_at(PATH, server)
            .unwrap()
            .build()
            .unwrap();
        (conn, received, closed)
    }

    fn sample_prompt_request() -> Request {
        Request {
            app: "Bluetooth".into(),
            urgency: 2,
            icon: "bluetooth".into(),
            actions: vec![("accept".into(), "Accept".into()), ("reject".into(), "Reject".into())],
            summary: "Pair?".into(),
            body: "Code 123456".into(),
        }
    }

    fn wait_for_len<T>(items: &Mutex<Vec<T>>, len: usize) {
        let deadline = std::time::Instant::now() + Duration::from_secs(3);
        while items.lock().unwrap().len() < len {
            assert!(std::time::Instant::now() < deadline, "timed out waiting for mock notification");
            std::thread::sleep(Duration::from_millis(10));
        }
    }

    #[test]
    fn prompt_handles_action_timeout_cancel_and_close() {
        let Some(bus) = test_bus() else {
            assert!(std::env::var_os("SERPANTINUM_REQUIRE_DBUS").is_none(), "dbus-daemon is required");
            return;
        };
        let (server, received, closed) = start_mock_server(&bus);
        let req = sample_prompt_request();

        let conn = zbus::blocking::connection::Builder::address(bus.address.as_str()).unwrap().build().unwrap();
        let cancel = CancelHandle::new();
        let handle = {
            let cancel = cancel.clone();
            let req = sample_prompt_request();
            std::thread::spawn(move || prompt_on(conn, &req, 42, 0, Duration::from_secs(5), &cancel))
        };
        wait_for_len(&received, 1);
        assert_eq!(received.lock().unwrap()[0], (1, 42, 0));
        server.emit_signal(None::<()>, PATH, SERVER, "ActionInvoked", &(1u32, "accept")).unwrap();
        assert_eq!(handle.join().unwrap().unwrap(), PromptOutcome::Action("accept".into()));
        wait_for_len(&closed, 1);
        assert_eq!(*closed.lock().unwrap(), vec![1]);

        let conn = zbus::blocking::connection::Builder::address(bus.address.as_str()).unwrap().build().unwrap();
        let outcome = prompt_on(conn, &req, 0, 0, Duration::from_millis(80), &CancelHandle::new()).unwrap();
        assert_eq!(outcome, PromptOutcome::TimedOut);
        wait_for_len(&closed, 2);
        assert_eq!(closed.lock().unwrap()[1], 2);

        let conn = zbus::blocking::connection::Builder::address(bus.address.as_str()).unwrap().build().unwrap();
        let cancel = CancelHandle::new();
        let handle = {
            let cancel = cancel.clone();
            let req = sample_prompt_request();
            std::thread::spawn(move || prompt_on(conn, &req, 0, 0, Duration::from_secs(5), &cancel))
        };
        wait_for_len(&received, 3);
        cancel.cancel();
        assert_eq!(handle.join().unwrap().unwrap(), PromptOutcome::Canceled);
        wait_for_len(&closed, 3);
        assert_eq!(closed.lock().unwrap()[2], 3);

        let conn = zbus::blocking::connection::Builder::address(bus.address.as_str()).unwrap().build().unwrap();
        let cancel = CancelHandle::new();
        cancel.cancel();
        assert_eq!(prompt_on(conn, &req, 0, 0, Duration::from_secs(5), &cancel).unwrap(), PromptOutcome::Canceled);
        assert_eq!(received.lock().unwrap().len(), 3);

        let conn = zbus::blocking::connection::Builder::address(bus.address.as_str()).unwrap().build().unwrap();
        let handle = {
            let req = sample_prompt_request();
            std::thread::spawn(move || prompt_on(conn, &req, 0, 0, Duration::from_secs(5), &CancelHandle::new()))
        };
        wait_for_len(&received, 4);
        server.emit_signal(None::<()>, PATH, SERVER, "NotificationClosed", &(4u32, 2u32)).unwrap();
        assert_eq!(handle.join().unwrap().unwrap(), PromptOutcome::Closed);
    }
}
