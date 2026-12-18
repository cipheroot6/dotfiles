//! The clipboard over `ext-data-control-v1`, or `wlr-data-control-unstable-v1` where only that is
//! offered: every new selection is read and handed on, and copied entries are served from here.
//!
//! One thread waits on the compositor, the waker and every transfer at once, so a source that never
//! finishes writing, or a reader that never reads, only runs out its own deadline.

use std::collections::{BTreeMap, HashMap};
use std::os::fd::{AsFd, AsRawFd, FromRawFd, OwnedFd, RawFd};
use std::os::unix::net::UnixStream;
use std::path::PathBuf;
use std::sync::Arc;
use std::sync::mpsc::Sender;
use std::time::{Duration, Instant, SystemTime, UNIX_EPOCH};

use wayland_client::backend::{ObjectId, WaylandError};
use wayland_client::globals::{GlobalListContents, registry_queue_init};
use wayland_client::protocol::wl_registry::WlRegistry;
use wayland_client::protocol::wl_seat::WlSeat;
use wayland_client::{Connection, Dispatch, EventQueue, Proxy, QueueHandle, event_created_child};
use wayland_protocols::ext::data_control::v1::client::{
    ext_data_control_device_v1 as ext_device, ext_data_control_manager_v1 as ext_manager,
    ext_data_control_offer_v1 as ext_offer, ext_data_control_source_v1 as ext_source,
};
use wayland_protocols_wlr::data_control::v1::client::{
    zwlr_data_control_device_v1 as wlr_device, zwlr_data_control_manager_v1 as wlr_manager,
    zwlr_data_control_offer_v1 as wlr_offer, zwlr_data_control_source_v1 as wlr_source,
};

use super::offer::{self, MARKER};

/// The most one copy may hold; bigger types of it are left out
pub const MAX_CAPTURE: usize = 64 * 1024 * 1024;
/// How long a source may take to hand over a copy
pub const CAPTURE_TIMEOUT: Duration = Duration::from_secs(5);
/// How long an app may take to read a pasted entry
const WRITE_TIMEOUT: Duration = Duration::from_secs(30);
/// Copies read at once; the oldest is dropped past this
const MAX_CAPTURES: usize = 8;
const MAX_TYPES: usize = 512;
const MAX_TYPE_LEN: usize = 512;
const CHUNK: usize = 64 * 1024;

pub fn now_ms() -> i64 {
    SystemTime::now().duration_since(UNIX_EPOCH).map_or(0, |d| d.as_millis() as i64)
}

/// Asks the loop to serve stored parts as the selection; `reply` learns whether it did
pub struct Copy {
    pub id: i64,
    pub parts: Vec<(String, Vec<u8>)>,
    pub asked: Instant,
    pub reply: Sender<bool>,
}

/// What the loop needs from whoever runs it
pub trait Host {
    fn waker_fd(&self) -> RawFd;
    fn drain_waker(&self);
    /// Whether to go on following the clipboard. While core holds the selection it goes on anyway,
    /// so what was copied from the history stays pasteable.
    fn wanted(&self) -> bool;
    fn copies(&self) -> Vec<Copy>;
    /// A new selection, read at `at` milliseconds, by type
    fn captured(&self, parts: Vec<(String, Vec<u8>)>, at: i64);
    /// Entry `id`, which core served, is no longer the selection
    fn released(&self, id: i64);
}

#[derive(Debug)]
pub enum ConnectError {
    /// The compositor offers no data-control protocol
    Unsupported,
    Failed(String),
}

enum Offer {
    Ext(ext_offer::ExtDataControlOfferV1),
    Wlr(wlr_offer::ZwlrDataControlOfferV1),
}

impl Offer {
    fn receive(&self, mime: String, fd: std::os::fd::BorrowedFd) {
        match self {
            Offer::Ext(o) => o.receive(mime, fd),
            Offer::Wlr(o) => o.receive(mime, fd),
        }
    }

    fn destroy(&self) {
        match self {
            Offer::Ext(o) => o.destroy(),
            Offer::Wlr(o) => o.destroy(),
        }
    }
}

enum Manager {
    Ext(ext_manager::ExtDataControlManagerV1),
    Wlr(wlr_manager::ZwlrDataControlManagerV1),
}

enum Device {
    Ext(ext_device::ExtDataControlDeviceV1),
    Wlr(wlr_device::ZwlrDataControlDeviceV1),
}

enum Source {
    Ext(ext_source::ExtDataControlSourceV1),
    Wlr(wlr_source::ZwlrDataControlSourceV1),
}

impl Source {
    fn id(&self) -> ObjectId {
        match self {
            Source::Ext(s) => s.id(),
            Source::Wlr(s) => s.id(),
        }
    }

    fn offer(&self, mime: String) {
        match self {
            Source::Ext(s) => s.offer(mime),
            Source::Wlr(s) => s.offer(mime),
        }
    }

    fn destroy(&self) {
        match self {
            Source::Ext(s) => s.destroy(),
            Source::Wlr(s) => s.destroy(),
        }
    }
}

enum Event {
    Selection(Option<ObjectId>),
    Finished,
    Send(ObjectId, String, OwnedFd),
    Cancelled(ObjectId),
}

#[derive(Default)]
pub struct State {
    offers: HashMap<ObjectId, (Offer, Vec<String>)>,
    events: Vec<Event>,
}

impl State {
    fn add_type(&mut self, offer: ObjectId, mime: String) {
        if let Some((_, types)) = self.offers.get_mut(&offer)
            && types.len() < MAX_TYPES
            && mime.len() <= MAX_TYPE_LEN
            && !types.contains(&mime)
        {
            types.push(mime);
        }
    }
}

macro_rules! data_control {
    ($variant:ident, $manager:ident :: $Manager:ident, $device:ident :: $Device:ident,
     $offer:ident :: $Offer:ident, $source:ident :: $Source:ident) => {
        impl Dispatch<$manager::$Manager, ()> for State {
            fn event(
                _: &mut Self,
                _: &$manager::$Manager,
                _: $manager::Event,
                _: &(),
                _: &Connection,
                _: &QueueHandle<Self>,
            ) {
            }
        }

        impl Dispatch<$device::$Device, ()> for State {
            fn event(
                state: &mut Self,
                _: &$device::$Device,
                event: $device::Event,
                _: &(),
                _: &Connection,
                _: &QueueHandle<Self>,
            ) {
                match event {
                    $device::Event::DataOffer { id } => {
                        state.offers.insert(id.id(), (Offer::$variant(id), Vec::new()));
                    }
                    $device::Event::Selection { id } => state.events.push(Event::Selection(id.map(|o| o.id()))),
                    $device::Event::PrimarySelection { id: Some(offer) } => {
                        state.offers.remove(&offer.id());
                        offer.destroy();
                    }
                    $device::Event::Finished => state.events.push(Event::Finished),
                    _ => {}
                }
            }

            event_created_child!(State, $device::$Device, [
                $device::EVT_DATA_OFFER_OPCODE => ($offer::$Offer, ()),
            ]);
        }

        impl Dispatch<$offer::$Offer, ()> for State {
            fn event(
                state: &mut Self,
                offer: &$offer::$Offer,
                event: $offer::Event,
                _: &(),
                _: &Connection,
                _: &QueueHandle<Self>,
            ) {
                if let $offer::Event::Offer { mime_type } = event {
                    state.add_type(offer.id(), mime_type);
                }
            }
        }

        impl Dispatch<$source::$Source, ()> for State {
            fn event(
                state: &mut Self,
                source: &$source::$Source,
                event: $source::Event,
                _: &(),
                _: &Connection,
                _: &QueueHandle<Self>,
            ) {
                match event {
                    $source::Event::Send { mime_type, fd } => state.events.push(Event::Send(source.id(), mime_type, fd)),
                    $source::Event::Cancelled => state.events.push(Event::Cancelled(source.id())),
                    _ => {}
                }
            }
        }
    };
}

data_control!(
    Ext,
    ext_manager::ExtDataControlManagerV1,
    ext_device::ExtDataControlDeviceV1,
    ext_offer::ExtDataControlOfferV1,
    ext_source::ExtDataControlSourceV1
);
data_control!(
    Wlr,
    wlr_manager::ZwlrDataControlManagerV1,
    wlr_device::ZwlrDataControlDeviceV1,
    wlr_offer::ZwlrDataControlOfferV1,
    wlr_source::ZwlrDataControlSourceV1
);

impl Dispatch<WlRegistry, GlobalListContents> for State {
    fn event(
        _: &mut Self,
        _: &WlRegistry,
        _: wayland_client::protocol::wl_registry::Event,
        _: &GlobalListContents,
        _: &Connection,
        _: &QueueHandle<Self>,
    ) {
    }
}

impl Dispatch<WlSeat, ()> for State {
    fn event(
        _: &mut Self,
        _: &WlSeat,
        _: wayland_client::protocol::wl_seat::Event,
        _: &(),
        _: &Connection,
        _: &QueueHandle<Self>,
    ) {
    }
}

struct Part {
    mime: String,
    fd: Option<OwnedFd>,
    data: Vec<u8>,
    complete: bool,
    /// Past the budget: read on and thrown away, so the source is never cut off mid-write
    discard: bool,
}

struct Capture {
    at: i64,
    deadline: Instant,
    parts: Vec<Part>,
}

impl Capture {
    fn size(&self) -> usize {
        self.parts.iter().map(|p| p.data.len()).sum()
    }

    fn done(&self) -> bool {
        self.parts.iter().all(|p| p.fd.is_none())
    }

    /// Reads what part `index` has ready. A part that fails is dropped, and one that overflows the
    /// budget is read to its end and thrown away.
    fn read(&mut self, index: usize) {
        let mut buf = vec![0u8; CHUNK];
        loop {
            let Some(fd) = self.parts[index].fd.as_ref() else { return };
            // SAFETY: buf is writable for its whole length and fd is open
            let n = unsafe { libc::read(fd.as_raw_fd(), buf.as_mut_ptr().cast(), buf.len()) };
            if n > 0 {
                let n = n as usize;
                if self.parts[index].discard {
                    continue;
                }
                if self.size() + n > MAX_CAPTURE {
                    let part = &mut self.parts[index];
                    part.discard = true;
                    part.data = Vec::new();
                    continue;
                }
                self.parts[index].data.extend_from_slice(&buf[..n]);
                continue;
            }
            let part = &mut self.parts[index];
            if n == 0 {
                part.fd = None;
                part.complete = !part.discard;
                return;
            }
            match std::io::Error::last_os_error().kind() {
                std::io::ErrorKind::Interrupted => continue,
                std::io::ErrorKind::WouldBlock => return,
                _ => {
                    part.fd = None;
                    part.data = Vec::new();
                    return;
                }
            }
        }
    }

    fn parts(self) -> Vec<(String, Vec<u8>)> {
        self.parts.into_iter().filter(|p| p.complete).map(|p| (p.mime, p.data)).collect()
    }
}

struct Write {
    fd: OwnedFd,
    data: Arc<Vec<u8>>,
    written: usize,
    deadline: Instant,
}

impl Write {
    /// Writes what the pipe takes; true once finished or failed
    fn advance(&mut self) -> bool {
        while self.written < self.data.len() {
            let rest = &self.data[self.written..];
            // SAFETY: rest is readable for its whole length and fd is open
            let n = unsafe { libc::write(self.fd.as_raw_fd(), rest.as_ptr().cast(), rest.len()) };
            if n >= 0 {
                self.written += n as usize;
                continue;
            }
            match std::io::Error::last_os_error().kind() {
                std::io::ErrorKind::Interrupted => continue,
                std::io::ErrorKind::WouldBlock => return false,
                _ => return true,
            }
        }
        true
    }
}

/// A selection core serves: each offered type with the data it is served from
struct Served {
    id: i64,
    source: Source,
    data: HashMap<String, Arc<Vec<u8>>>,
}

fn set_nonblocking(fd: RawFd) {
    // SAFETY: fcntl on an open descriptor with valid flags
    unsafe {
        let flags = libc::fcntl(fd, libc::F_GETFL);
        if flags >= 0 {
            libc::fcntl(fd, libc::F_SETFL, flags | libc::O_NONBLOCK);
        }
    }
}

/// A pipe whose write end goes to the source app as it is, blocking, as apps expect, and whose read
/// end is read here without blocking
fn pipe() -> Option<(OwnedFd, OwnedFd)> {
    let mut fds = [0; 2];
    // SAFETY: fds has room for the two descriptors pipe2 returns
    if unsafe { libc::pipe2(fds.as_mut_ptr(), libc::O_CLOEXEC) } != 0 {
        return None;
    }
    // SAFETY: both descriptors are fresh and owned from here on
    let (read, write) = unsafe { (OwnedFd::from_raw_fd(fds[0]), OwnedFd::from_raw_fd(fds[1])) };
    set_nonblocking(read.as_raw_fd());
    Some((read, write))
}

pub struct Client {
    conn: Connection,
    queue: EventQueue<State>,
    state: State,
    manager: Manager,
    device: Device,
    backend: &'static str,
    served: HashMap<ObjectId, Served>,
    captures: Vec<Capture>,
    /// False for a holder, which only serves
    record: bool,
    writes: Vec<Write>,
}

/// The socket `WAYLAND_DISPLAY` names, as libwayland finds it
fn socket_path(vars: &BTreeMap<String, String>) -> Result<PathBuf, String> {
    let display = vars.get("WAYLAND_DISPLAY").map(String::as_str).unwrap_or("wayland-0");
    if display.starts_with('/') {
        return Ok(display.into());
    }
    let runtime = vars.get("XDG_RUNTIME_DIR").ok_or("XDG_RUNTIME_DIR is not set")?;
    Ok(PathBuf::from(runtime).join(display))
}

/// Connects to the compositor that `vars` (`WAYLAND_DISPLAY`, `XDG_RUNTIME_DIR`) locate
pub fn connect(vars: &BTreeMap<String, String>) -> Result<Client, ConnectError> {
    let failed = |e: &dyn std::fmt::Display| ConnectError::Failed(e.to_string());
    let path = socket_path(vars).map_err(|e| failed(&e))?;
    let stream =
        UnixStream::connect(&path).map_err(|e| failed(&format!("cannot connect to {}: {e}", path.display())))?;
    let conn = Connection::from_socket(stream).map_err(|e| failed(&e))?;
    let (globals, mut queue) = registry_queue_init::<State>(&conn).map_err(|e| failed(&e))?;
    let qh = queue.handle();
    let seat: WlSeat = globals.bind(&qh, 1..=1, ()).map_err(|_| failed(&"the compositor has no seat"))?;
    let (manager, backend) = match globals.bind::<ext_manager::ExtDataControlManagerV1, _, _>(&qh, 1..=1, ()) {
        Ok(manager) => (Manager::Ext(manager), "ext-data-control-v1"),
        Err(_) => match globals.bind::<wlr_manager::ZwlrDataControlManagerV1, _, _>(&qh, 1..=2, ()) {
            Ok(manager) => (Manager::Wlr(manager), "wlr-data-control-unstable-v1"),
            Err(_) => return Err(ConnectError::Unsupported),
        },
    };
    let device = match &manager {
        Manager::Ext(m) => Device::Ext(m.get_data_device(&seat, &qh, ())),
        Manager::Wlr(m) => Device::Wlr(m.get_data_device(&seat, &qh, ())),
    };
    let mut state = State::default();
    queue.roundtrip(&mut state).map_err(|e| failed(&e))?;
    Ok(Client {
        conn,
        queue,
        state,
        manager,
        device,
        backend,
        served: HashMap::new(),
        captures: Vec::new(),
        record: true,
        writes: Vec::new(),
    })
}

fn wayland(error: impl std::fmt::Display) -> String {
    format!("the compositor connection failed: {error}")
}

impl Client {
    pub fn backend(&self) -> &'static str {
        self.backend
    }

    /// Follows the clipboard until the host stops wanting it and core holds no selection, or the
    /// connection fails
    pub fn run(&mut self, host: &dyn Host) -> Result<(), String> {
        loop {
            self.queue.dispatch_pending(&mut self.state).map_err(wayland)?;
            let mut held = Vec::new();
            for event in std::mem::take(&mut self.state.events) {
                match event {
                    Event::Selection(offer) => held.extend(self.selection(offer)),
                    Event::Finished => return Err("the compositor ended the clipboard device".into()),
                    Event::Send(source, mime, fd) => self.send(&source, &mime, fd),
                    Event::Cancelled(source) => {
                        if let Some(served) = self.served.remove(&source) {
                            served.source.destroy();
                            host.released(served.id);
                        }
                    }
                }
            }
            for copy in host.copies() {
                let done = copy.asked.elapsed() < super::COPY_WAIT && self.copy(copy.id, copy.parts);
                let _ = copy.reply.send(done);
            }
            let now = Instant::now();
            self.finish(host, now);
            self.writes.retain(|w| w.deadline > now);
            match self.conn.flush() {
                Ok(()) => {}
                Err(WaylandError::Io(e)) if e.kind() == std::io::ErrorKind::WouldBlock => {}
                Err(e) => return Err(wayland(e)),
            }
            drop(held);
            if !host.wanted() && self.served.is_empty() && self.captures.is_empty() && self.writes.is_empty() {
                return Ok(());
            }
            self.wait(host)?;
        }
    }

    /// Waits for the compositor, the waker or a transfer, and moves the transfers on
    fn wait(&mut self, host: &dyn Host) -> Result<(), String> {
        let Some(guard) = self.queue.prepare_read() else { return Ok(()) };
        let mut polls = vec![
            libc::pollfd { fd: guard.connection_fd().as_raw_fd(), events: libc::POLLIN, revents: 0 },
            libc::pollfd { fd: host.waker_fd(), events: libc::POLLIN, revents: 0 },
        ];
        let mut reads = Vec::new();
        for (c, capture) in self.captures.iter().enumerate() {
            for (p, part) in capture.parts.iter().enumerate() {
                if let Some(fd) = &part.fd {
                    polls.push(libc::pollfd { fd: fd.as_raw_fd(), events: libc::POLLIN, revents: 0 });
                    reads.push((c, p));
                }
            }
        }
        for write in &self.writes {
            polls.push(libc::pollfd { fd: write.fd.as_raw_fd(), events: libc::POLLOUT, revents: 0 });
        }
        let now = Instant::now();
        let deadline = self.captures.iter().map(|c| c.deadline).chain(self.writes.iter().map(|w| w.deadline)).min();
        let timeout = deadline.map_or(-1, |d| d.saturating_duration_since(now).as_millis().min(60_000) as i32 + 1);
        // SAFETY: polls is a valid array of pollfd of the given length
        let n = unsafe { libc::poll(polls.as_mut_ptr(), polls.len() as libc::nfds_t, timeout) };
        if n < 0 {
            drop(guard);
            let error = std::io::Error::last_os_error();
            return if error.kind() == std::io::ErrorKind::Interrupted { Ok(()) } else { Err(error.to_string()) };
        }
        if polls[0].revents != 0 {
            match guard.read() {
                Ok(_) => {}
                Err(WaylandError::Io(e)) if e.kind() == std::io::ErrorKind::WouldBlock => {}
                Err(e) => return Err(wayland(e)),
            }
        } else {
            drop(guard);
        }
        if polls[1].revents != 0 {
            host.drain_waker();
        }
        for (i, &(c, p)) in reads.iter().enumerate() {
            if polls[2 + i].revents != 0 {
                self.captures[c].read(p);
            }
        }
        let first_write = 2 + reads.len();
        let mut index = 0;
        self.writes.retain_mut(|write| {
            let ready = polls[first_write + index].revents != 0;
            index += 1;
            !(ready && write.advance())
        });
        Ok(())
    }

    /// Starts reading a new selection; returns the write ends to keep open until the requests are sent
    fn selection(&mut self, offer: Option<ObjectId>) -> Vec<OwnedFd> {
        let Some((offer, types)) = offer.and_then(|id| self.state.offers.remove(&id)) else { return Vec::new() };
        if !self.record {
            offer.destroy();
            return Vec::new();
        }
        let mut held = Vec::new();
        if let Some(wanted) = offer::wanted(&types) {
            let mut parts = Vec::new();
            for mime in wanted {
                let Some((read, write)) = pipe() else { continue };
                offer.receive(mime.clone(), write.as_fd());
                held.push(write);
                parts.push(Part { mime, fd: Some(read), data: Vec::new(), complete: false, discard: false });
            }
            if self.captures.len() >= MAX_CAPTURES {
                self.captures.remove(0);
            }
            self.captures.push(Capture { at: now_ms(), deadline: Instant::now() + CAPTURE_TIMEOUT, parts });
        }
        offer.destroy();
        held
    }

    /// Hands finished copies to the host, in the order they were made; one past its deadline keeps
    /// only the types that arrived whole
    fn finish(&mut self, host: &dyn Host, now: Instant) {
        while let Some(first) = self.captures.first() {
            if !first.done() && first.deadline > now {
                return;
            }
            let capture = self.captures.remove(0);
            let at = capture.at;
            let parts = capture.parts();
            if !parts.is_empty() {
                host.captured(parts, at);
            }
        }
    }

    /// Serves `parts` as the selection, under every type they answer to
    fn copy(&mut self, id: i64, parts: Vec<(String, Vec<u8>)>) -> bool {
        if parts.is_empty() {
            return false;
        }
        let qh = self.queue.handle();
        let source = match &self.manager {
            Manager::Ext(m) => Source::Ext(m.create_data_source(&qh, ())),
            Manager::Wlr(m) => Source::Wlr(m.create_data_source(&qh, ())),
        };
        let stored: HashMap<String, Arc<Vec<u8>>> = parts.into_iter().map(|(m, d)| (m, Arc::new(d))).collect();
        let mut types: Vec<String> = stored.keys().cloned().collect();
        types.sort();
        let mut data = HashMap::new();
        for (name, from) in offer::offers(&types) {
            source.offer(name.clone());
            data.insert(name, stored[&from].clone());
        }
        source.offer(MARKER.to_owned());
        data.insert(MARKER.to_owned(), Arc::new(Vec::new()));
        match &self.device {
            Device::Ext(d) => {
                if let Source::Ext(s) = &source {
                    d.set_selection(Some(s));
                }
            }
            Device::Wlr(d) => {
                if let Source::Wlr(s) = &source {
                    d.set_selection(Some(s));
                }
            }
        }
        self.served.insert(source.id(), Served { id, source, data });
        true
    }

    fn send(&mut self, source: &ObjectId, mime: &str, fd: OwnedFd) {
        let Some(data) = self.served.get(source).and_then(|s| s.data.get(mime)).cloned() else { return };
        set_nonblocking(fd.as_raw_fd());
        let mut write = Write { fd, data, written: 0, deadline: Instant::now() + WRITE_TIMEOUT };
        if !write.advance() {
            self.writes.push(write);
        }
    }
}

/// Only serves; it has no one to tell about copies
struct Holder(crate::compositor::Waker);

impl Host for Holder {
    fn waker_fd(&self) -> RawFd {
        self.0.fd()
    }

    fn drain_waker(&self) {
        self.0.drain();
    }

    fn wanted(&self) -> bool {
        false
    }

    fn copies(&self) -> Vec<Copy> {
        Vec::new()
    }

    fn captured(&self, _: Vec<(String, Vec<u8>)>, _: i64) {}

    fn released(&self, _: i64) {}
}

/// Serves `parts` as the selection of the compositor `vars` locate until something else is copied,
/// calling `ready` once the compositor took it
pub fn hold(
    vars: &BTreeMap<String, String>,
    parts: Vec<(String, Vec<u8>)>,
    ready: impl FnOnce(),
) -> Result<(), String> {
    let mut client = connect(vars).map_err(|error| match error {
        ConnectError::Unsupported => "the compositor offers no data-control protocol".to_owned(),
        ConnectError::Failed(error) => error,
    })?;
    client.record = false;
    if !client.copy(0, parts) {
        return Err("there is nothing to serve".into());
    }
    client.queue.roundtrip(&mut client.state).map_err(wayland)?;
    ready();
    client.run(&Holder(crate::compositor::Waker::new()))
}

impl Drop for Client {
    fn drop(&mut self) {
        for (_, served) in self.served.drain() {
            served.source.destroy();
        }
        for (_, (offer, _)) in self.state.offers.drain() {
            offer.destroy();
        }
        match &self.device {
            Device::Ext(d) => d.destroy(),
            Device::Wlr(d) => d.destroy(),
        }
        match &self.manager {
            Manager::Ext(m) => m.destroy(),
            Manager::Wlr(m) => m.destroy(),
        }
        let _ = self.conn.flush();
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_socket_is_found_as_libwayland_finds_it() {
        let vars = |pairs: &[(&str, &str)]| pairs.iter().map(|(k, v)| (k.to_string(), v.to_string())).collect();
        assert_eq!(
            socket_path(&vars(&[("WAYLAND_DISPLAY", "wayland-1"), ("XDG_RUNTIME_DIR", "/run/user/1")])).unwrap(),
            PathBuf::from("/run/user/1/wayland-1")
        );
        assert_eq!(socket_path(&vars(&[("XDG_RUNTIME_DIR", "/r")])).unwrap(), PathBuf::from("/r/wayland-0"));
        assert_eq!(socket_path(&vars(&[("WAYLAND_DISPLAY", "/abs/sock")])).unwrap(), PathBuf::from("/abs/sock"));
        assert!(socket_path(&vars(&[("WAYLAND_DISPLAY", "wayland-1")])).is_err());
    }

    fn capture_of(fds: Vec<(&str, OwnedFd)>) -> Capture {
        Capture {
            at: 1,
            deadline: Instant::now() + CAPTURE_TIMEOUT,
            parts: fds
                .into_iter()
                .map(|(mime, fd)| Part {
                    mime: mime.into(),
                    fd: Some(fd),
                    data: Vec::new(),
                    complete: false,
                    discard: false,
                })
                .collect(),
        }
    }

    #[test]
    fn a_part_is_kept_only_once_it_arrived_whole() {
        let (read_a, write_a) = pipe().unwrap();
        let (read_b, write_b) = pipe().unwrap();
        let mut capture = capture_of(vec![("text/plain", read_a), ("text/html", read_b)]);
        let mut a = std::fs::File::from(write_a);
        std::io::Write::write_all(&mut a, b"hello").unwrap();
        drop(a);
        std::io::Write::write_all(&mut std::fs::File::from(write_b.try_clone().unwrap()), b"<b>").unwrap();
        capture.read(0);
        capture.read(1);
        assert!(!capture.done(), "the second part is still open");
        drop(write_b);
        assert_eq!(capture.parts(), vec![("text/plain".to_owned(), b"hello".to_vec())]);
    }

    #[test]
    fn a_part_past_the_budget_is_read_to_its_end_and_dropped() {
        let (read, write) = pipe().unwrap();
        let mut capture = capture_of(vec![("image/png", read)]);
        capture.parts[0].data = vec![0; MAX_CAPTURE - 2];
        let writer = std::thread::spawn(move || {
            let mut file = std::fs::File::from(write);
            (0..64).all(|_| std::io::Write::write_all(&mut file, &[7u8; 65536]).is_ok())
        });
        while capture.parts[0].fd.is_some() {
            capture.read(0);
            std::thread::sleep(Duration::from_millis(1));
        }
        assert!(writer.join().unwrap(), "the source wrote everything without a broken pipe");
        assert!(capture.done());
        assert!(capture.parts().is_empty());
    }

    #[test]
    fn writes_finish_and_report_a_gone_reader() {
        let (read, write) = pipe().unwrap();
        set_nonblocking(write.as_raw_fd());
        let mut job =
            Write { fd: write, data: Arc::new(vec![1; 8]), written: 0, deadline: Instant::now() + WRITE_TIMEOUT };
        assert!(job.advance());
        let (read2, write2) = pipe().unwrap();
        set_nonblocking(write2.as_raw_fd());
        drop(read2);
        let mut gone =
            Write { fd: write2, data: Arc::new(vec![1; 8]), written: 0, deadline: Instant::now() + WRITE_TIMEOUT };
        assert!(gone.advance(), "a closed reader ends the write instead of raising SIGPIPE");
        let big = Arc::new(vec![2u8; 1 << 20]);
        let (read3, write3) = pipe().unwrap();
        set_nonblocking(write3.as_raw_fd());
        let mut slow = Write { fd: write3, data: big, written: 0, deadline: Instant::now() + WRITE_TIMEOUT };
        assert!(!slow.advance(), "a full pipe waits for the reader");
        drop((read, read3));
    }
}
