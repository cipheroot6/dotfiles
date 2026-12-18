//! The clipboard history core keeps itself: every new selection is read over a data-control
//! protocol and stored, and entries copied back are served by core. Images are written into the
//! shell's cache directory as `<id>-<hash>.<ext>` for it to show.

pub mod cliphist;
pub mod offer;
pub mod store;
pub mod wayland;

use std::collections::BTreeMap;
use std::fs::OpenOptions;
use std::io::Write;
use std::os::unix::ffi::OsStrExt;
use std::os::unix::fs::{DirBuilderExt, OpenOptionsExt};
use std::path::{Path, PathBuf};
use std::time::Duration;

use serde_json::json;

use self::offer::{Kind, TEXT, build, extension, sniff_image};
use self::store::{MAX_ENTRIES, Store};

const IMAGE_EXTENSIONS: &[&str] =
    &["png", "jpg", "jpeg", "webp", "gif", "bmp", "svg", "ico", "tiff", "tif", "avif", "jxl"];
/// Cached images of entries past this many are removed
const KEEP_IMAGES: usize = 100;
/// How long a copy waits for the compositor connection
pub const COPY_WAIT: Duration = Duration::from_secs(3);
/// How long a holder may take to take the selection
const HOLD_WAIT: Duration = Duration::from_millis(1500);
const IMPORTED: &str = "cliphist-imported";

fn percent_decode(text: &str) -> String {
    let bytes = text.as_bytes();
    let mut out = Vec::with_capacity(bytes.len());
    let mut i = 0;
    while i < bytes.len() {
        if bytes[i] == b'%'
            && let Some(byte) = text.get(i + 1..i + 3).and_then(|hex| u8::from_str_radix(hex, 16).ok())
        {
            out.push(byte);
            i += 3;
        } else {
            out.push(bytes[i]);
            i += 1;
        }
    }
    String::from_utf8_lossy(&out).into_owned()
}

fn file_url_path(url: &str) -> Option<String> {
    let rest = url.strip_prefix("file://")?;
    let path = &rest[rest.find('/')?..];
    let path = path.split(['?', '#']).next().unwrap_or(path);
    Some(percent_decode(path))
}

fn is_image(path: &Path) -> bool {
    path.extension()
        .and_then(|e| e.to_str())
        .is_some_and(|e| IMAGE_EXTENSIONS.contains(&e.to_ascii_lowercase().as_str()))
        && path.is_file()
}

/// `~/x` in `home` and `~user/x` in that user's home, as a shell expands them
pub fn expand_tilde(text: &str, home: &Path) -> Option<PathBuf> {
    let rest = text.strip_prefix('~')?;
    let (user, path) = rest.split_once('/').unwrap_or((rest, ""));
    let base = if user.is_empty() {
        home.to_path_buf()
    } else {
        let name = std::ffi::CString::new(user).ok()?;
        // SAFETY: name is a valid C string; the entry is read before any other passwd call
        let entry = unsafe { libc::getpwnam(name.as_ptr()) };
        if entry.is_null() {
            return None;
        }
        // SAFETY: a non-null entry has a valid pw_dir string
        let dir = unsafe { std::ffi::CStr::from_ptr((*entry).pw_dir) };
        PathBuf::from(std::ffi::OsStr::from_bytes(dir.to_bytes()))
    };
    Some(if path.is_empty() { base } else { base.join(path) })
}

/// The first existing image file the text names, as a path, `~/` path or `file://` URL
pub fn image_path(text: &str, home: &Path) -> Option<PathBuf> {
    let text = text.trim();
    let mut candidates: Vec<PathBuf> = Vec::new();
    for line in text.lines().map(str::trim).filter(|l| !l.is_empty()) {
        if let Some(path) = file_url_path(line) {
            candidates.push(path.into());
        } else if line.starts_with('~') {
            candidates.extend(expand_tilde(line, home));
        } else if line.starts_with('/') {
            candidates.push(line.into());
        }
    }
    candidates.extend(text.split_whitespace().filter_map(file_url_path).map(PathBuf::from));
    candidates.into_iter().find(|p| is_image(p))
}

/// Where the history is kept: `$XDG_STATE_HOME/serpantinum/clipboard/history.sqlite`
pub fn store_path(home: &Path) -> PathBuf {
    std::env::var_os("XDG_STATE_HOME")
        .filter(|v| !v.is_empty())
        .map(PathBuf::from)
        .filter(|p| p.is_absolute())
        .unwrap_or_else(|| home.join(".local/state"))
        .join("serpantinum/clipboard/history.sqlite")
}

/// Stores a selection read at `at` milliseconds; the id it was stored under, when it was kept
pub fn record(store: &mut Store, parts: Vec<(String, Vec<u8>)>, at: i64) -> Result<Option<i64>, String> {
    match build(parts) {
        Some(entry) => store.record(&entry, at).map(Some),
        None => Ok(None),
    }
}

fn hex(bytes: &[u8]) -> String {
    bytes.iter().take(6).map(|b| format!("{b:02x}")).collect()
}

/// The cache file of an image entry
fn image_file(cache: &Path, id: i64, hash: &[u8], mime: &str) -> PathBuf {
    cache.join(format!("{id}-{}.{}", hex(hash), extension(mime)))
}

/// The id of a cache file written by `image_file`
fn cached_id(name: &str) -> Option<i64> {
    let (id, rest) = name.split_once('-')?;
    let (hash, ext) = rest.split_once('.')?;
    let valid = hash.len() == 12
        && hash.bytes().all(|b| b.is_ascii_hexdigit())
        && !ext.is_empty()
        && ext.bytes().all(|b| b.is_ascii_alphanumeric());
    valid.then(|| id.parse().ok()).flatten()
}

fn create_cache(cache: &Path) {
    let _ = std::fs::DirBuilder::new().recursive(true).mode(0o700).create(cache);
}

/// Writes through a temporary file, readable by the owner only, so the shell never sees half an image
fn write_private(path: &Path, data: &[u8]) -> std::io::Result<()> {
    let temp = path.with_extension(format!("tmp{}", std::process::id()));
    let mut file = OpenOptions::new().write(true).create(true).truncate(true).mode(0o600).open(&temp)?;
    file.write_all(data)?;
    drop(file);
    std::fs::rename(&temp, path).inspect_err(|_| {
        let _ = std::fs::remove_file(&temp);
    })
}

/// Removes cached images of entries that are gone or past the newest `KEEP_IMAGES`
fn clean_images(cache: &Path, ids: &[i64]) {
    let keep = &ids[..ids.len().min(KEEP_IMAGES)];
    for entry in std::fs::read_dir(cache).into_iter().flatten().flatten() {
        let name = entry.file_name();
        if let Some(id) = name.to_str().and_then(cached_id)
            && !keep.contains(&id)
        {
            let _ = std::fs::remove_file(entry.path());
        }
    }
}

fn remove_images_of(cache: &Path, id: i64) {
    for entry in std::fs::read_dir(cache).into_iter().flatten().flatten() {
        if entry.file_name().to_str().and_then(cached_id) == Some(id) {
            let _ = std::fs::remove_file(entry.path());
        }
    }
}

/// One page of the history, pinned entries first, then newest first, as a JSON array of
/// {id, content, type, pinned}: text shows its preview, and images the path of their cached file
pub fn list(store: &Store, cache: &Path, home: &Path, offset: usize, limit: usize) -> Result<String, String> {
    create_cache(cache);
    if offset == 0 {
        clean_images(cache, &store.ids()?);
    }
    let mut items = Vec::new();
    for row in store.list(offset, limit)? {
        let (kind, content) = match row.kind {
            Kind::Image => match store.image(row.id)? {
                Some((mime, data)) => {
                    let path = image_file(cache, row.id, &row.hash, &mime);
                    if !path.exists() {
                        let _ = write_private(&path, &data);
                    }
                    ("image", path.to_string_lossy().into_owned())
                }
                None => continue,
            },
            Kind::Files => match store.text(row.id)?.and_then(|paths| image_path(&paths, home)) {
                Some(path) => ("image", path.to_string_lossy().into_owned()),
                None => ("text", row.preview),
            },
            Kind::Text => match image_path(&row.preview, home) {
                Some(path) => ("image", path.to_string_lossy().into_owned()),
                None => ("text", row.preview),
            },
        };
        items.push(json!({ "id": row.id.to_string(), "content": content, "type": kind, "pinned": row.pinned }));
    }
    Ok(serde_json::Value::Array(items).to_string())
}

pub fn delete(store: &mut Store, cache: &Path, id: i64) -> Result<bool, String> {
    remove_images_of(cache, id);
    store.delete(id)
}

/// Deletes the whole history and the images written for it
pub fn wipe(store: &mut Store, cache: &Path) -> Result<(), String> {
    store.wipe()?;
    for entry in std::fs::read_dir(cache).into_iter().flatten().flatten() {
        if entry.file_name().to_str().and_then(cached_id).is_some() {
            let _ = std::fs::remove_file(entry.path());
        }
    }
    Ok(())
}

/// What an entry pastes as on its own, as cliphist would have kept it: an image, else its text,
/// else its file list
pub fn primary(store: &Store, id: i64) -> Result<Option<(String, Vec<u8>)>, String> {
    let Some(kind) = store.kind(id)? else { return Ok(None) };
    if kind == Kind::Image {
        return store.image(id);
    }
    for mime in [TEXT, offer::URI_LIST, "text/html"] {
        if let Some(data) = store.part(id, mime)? {
            return Ok(Some((mime.to_owned(), data)));
        }
    }
    Ok(None)
}

/// The format, width and height of an image, named as cliphist names them
pub fn image_info(data: &[u8]) -> Option<(String, u32, u32)> {
    use image::ImageFormat::*;
    let reader = image::ImageReader::new(std::io::Cursor::new(data)).with_guessed_format().ok()?;
    let name = match reader.format()? {
        Png => "png",
        Jpeg => "jpeg",
        Gif => "gif",
        Bmp => "bmp",
        WebP => "webp",
        Tiff => "tiff",
        _ => return None,
    };
    let (width, height) = reader.into_dimensions().ok()?;
    Some((name.to_owned(), width, height))
}

/// A size as cliphist writes it: `27 KiB`
fn size_text(size: usize) -> String {
    let units = ["B", "KiB", "MiB"];
    let (mut size, mut unit) = (size as f64, 0);
    while size >= 1024.0 && unit < units.len() - 1 {
        size /= 1024.0;
        unit += 1;
    }
    format!("{size:.0} {}", units[unit])
}

/// An entry's line in `cliphist list` form: its id, a tab, and its preview
fn cliphist_line(store: &Store, row: &store::Row) -> Result<Option<String>, String> {
    let preview = if row.kind == Kind::Image {
        let Some((mime, data)) = store.image(row.id)? else { return Ok(None) };
        match image_info(&data) {
            Some((format, width, height)) => {
                format!("[[ binary data {} {format} {width}x{height} ]]", size_text(data.len()))
            }
            None => format!("[[ binary data {} {mime} ]]", size_text(data.len())),
        }
    } else {
        row.preview.clone()
    };
    Ok(Some(format!("{}\t{preview}", row.id)))
}

/// The history as `cliphist list` prints it, pinned entries first, then newest first
pub fn export_lines(store: &Store) -> Result<Vec<String>, String> {
    let mut lines = Vec::new();
    for row in store.list(0, usize::MAX >> 1)? {
        lines.extend(cliphist_line(store, &row)?);
    }
    Ok(lines)
}

/// The entry id at the start of a `cliphist list` line, or the line itself as an id
pub fn line_id(line: &str) -> Option<i64> {
    line.trim_start().split(['\t', ' ']).next()?.trim().parse().ok()
}

/// The history as cliphist entries, renumbered oldest first, so cliphist lists them in the same
/// order
pub fn cliphist_items(store: &Store) -> Result<Vec<cliphist::Item>, String> {
    let mut items = Vec::new();
    for (row, used) in store.by_use()? {
        let Some((mime, data)) = primary(store, row.id)? else { continue };
        let image = if row.kind == Kind::Image { image_info(&data) } else { None };
        let id = items.len() as u64 + 1;
        items.push(cliphist::Item { id, data, timestamp: Some(used / 1000), mime: Some(mime), image });
    }
    Ok(items)
}

/// Parts framed for `clipboard hold`: each a 4-byte type length, the type, an 8-byte data length
/// and the data
pub fn encode_parts(parts: &[(String, Vec<u8>)]) -> Vec<u8> {
    let mut out = Vec::new();
    for (mime, data) in parts {
        out.extend_from_slice(&(mime.len() as u32).to_le_bytes());
        out.extend_from_slice(mime.as_bytes());
        out.extend_from_slice(&(data.len() as u64).to_le_bytes());
        out.extend_from_slice(data);
    }
    out
}

pub fn decode_parts(mut bytes: &[u8]) -> Option<Vec<(String, Vec<u8>)>> {
    let mut parts = Vec::new();
    while !bytes.is_empty() {
        let len = u32::from_le_bytes(bytes.get(..4)?.try_into().ok()?) as usize;
        let mime = std::str::from_utf8(bytes.get(4..4 + len)?).ok()?.to_owned();
        bytes = &bytes[4 + len..];
        let len = usize::try_from(u64::from_le_bytes(bytes.get(..8)?.try_into().ok()?)).ok()?;
        let data = bytes.get(8..8usize.checked_add(len)?)?.to_vec();
        bytes = &bytes[8 + len..];
        parts.push((mime, data));
    }
    Some(parts)
}

/// Starts a `clipboard hold` process of its own that serves `parts` as the selection of the
/// compositor `vars` locate until something else is copied, and waits until it does
pub fn spawn_hold(vars: &BTreeMap<String, String>, parts: &[(String, Vec<u8>)]) -> Result<(), String> {
    use std::io::{BufRead, BufReader};
    use std::os::unix::process::CommandExt;
    use std::process::{Command, Stdio};
    let exe = std::env::current_exe().map_err(|e| format!("cannot find this program: {e}"))?;
    let mut command = Command::new(exe);
    command.args(["clipboard", "hold"]).stdin(Stdio::piped()).stdout(Stdio::piped()).stderr(Stdio::null());
    for name in ["WAYLAND_DISPLAY", "XDG_RUNTIME_DIR"] {
        match vars.get(name) {
            Some(value) => command.env(name, value),
            None => command.env_remove(name),
        };
    }
    // SAFETY: setsid is async-signal-safe, so it may run between fork and exec. A session of its own
    // keeps the holder alive when whoever started it goes away.
    unsafe {
        command.pre_exec(|| {
            libc::setsid();
            Ok(())
        });
    }
    let mut child = command.spawn().map_err(|e| format!("cannot start a clipboard holder: {e}"))?;
    let (stdin, stdout) = (child.stdin.take(), child.stdout.take());
    let payload = encode_parts(parts);
    let writer = std::thread::spawn(move || {
        if let Some(mut stdin) = stdin {
            let _ = stdin.write_all(&payload);
        }
    });
    let (tell, ready) = std::sync::mpsc::channel();
    std::thread::spawn(move || {
        let mut line = String::new();
        let read = stdout.map(|out| BufReader::new(out).read_line(&mut line));
        let _ = tell.send(matches!(read, Some(Ok(_))) && line.trim() == "ready");
    });
    let done = ready.recv_timeout(HOLD_WAIT).unwrap_or(false);
    let _ = writer.join();
    if done {
        Ok(())
    } else {
        let _ = child.kill();
        let _ = child.wait();
        Err("the clipboard holder did not take the selection".into())
    }
}

/// The parts of a cliphist entry: its image, or its text
fn cliphist_parts(item: &cliphist::Item) -> Vec<(String, Vec<u8>)> {
    let mime = item.mime.as_deref().filter(|m| m.starts_with("image/")).or_else(|| sniff_image(&item.data));
    match mime {
        Some(mime) => vec![(mime.to_owned(), item.data.clone())],
        None if std::str::from_utf8(&item.data).is_ok() => vec![(TEXT.to_owned(), item.data.clone())],
        None => Vec::new(),
    }
}

/// Imports cliphist's history once, newest 750 entries, older than everything already kept, with
/// the pins the shell kept for them; the shell's old cache files go. Returns how many came in.
pub fn import_cliphist(store: &mut Store, cache: &Path, db: &Path) -> Result<usize, String> {
    if store.meta(IMPORTED)?.is_some() {
        return Ok(0);
    }
    let items = if db.exists() {
        cliphist::read(db).unwrap_or_else(|error| {
            eprintln!("serpantinum-core: cannot import the cliphist history: {error}");
            Vec::new()
        })
    } else {
        Vec::new()
    };
    let pins: Vec<String> = std::fs::read_to_string(cache.join("pinned.json"))
        .ok()
        .and_then(|text| serde_json::from_str(&text).ok())
        .unwrap_or_default();
    let items = &items[items.len().saturating_sub(MAX_ENTRIES)..];
    let base = store.oldest()?.unwrap_or_else(wayland::now_ms);
    let mut imported = 0;
    for (index, item) in items.iter().enumerate() {
        let at = base - (items.len() - index) as i64;
        if let Some(id) = record(store, cliphist_parts(item), at)? {
            imported += 1;
            if pins.contains(&item.id.to_string()) {
                store.set_pinned(id, true)?;
            }
        }
    }
    store.set_meta(IMPORTED, &imported.to_string())?;
    let _ = std::fs::remove_file(cache.join("pinned.json"));
    for entry in std::fs::read_dir(cache).into_iter().flatten().flatten() {
        let name = entry.file_name();
        let legacy = name.to_str().and_then(|n| n.strip_suffix(".png")).is_some_and(|id| id.parse::<u64>().is_ok());
        if legacy {
            let _ = std::fs::remove_file(entry.path());
        }
    }
    Ok(imported)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn file_urls_are_percent_decoded() {
        assert_eq!(file_url_path("file:///home/me/My%20Pics/a.png").as_deref(), Some("/home/me/My Pics/a.png"));
        assert_eq!(file_url_path("file://host/tmp/x.jpg").as_deref(), Some("/tmp/x.jpg"));
        assert_eq!(file_url_path("/tmp/x.jpg"), None);
        assert_eq!(percent_decode("100%"), "100%");
    }

    #[test]
    fn finds_existing_images_by_path_url_or_home() {
        let dir = tempfile::tempdir().unwrap();
        let image = dir.path().join("shot one.PNG");
        std::fs::write(&image, b"x").unwrap();
        std::fs::write(dir.path().join("notes.txt"), b"x").unwrap();
        let url = format!("file://{}", dir.path().join("shot%20one.PNG").display());
        assert_eq!(image_path(&url, Path::new("/")), Some(image.clone()));
        assert_eq!(image_path(&format!("  {}\n", image.display()), Path::new("/")), Some(image.clone()));
        assert_eq!(image_path("~/shot one.PNG", dir.path()), Some(image));
        assert_eq!(expand_tilde("~", dir.path()), Some(dir.path().to_path_buf()));
        // SAFETY: the entry of the current user is read before any other passwd call
        let (name, home) = unsafe {
            let entry = libc::getpwuid(libc::getuid());
            assert!(!entry.is_null());
            let name = std::ffi::CStr::from_ptr((*entry).pw_name).to_string_lossy().into_owned();
            (name, PathBuf::from(std::ffi::OsStr::from_bytes(std::ffi::CStr::from_ptr((*entry).pw_dir).to_bytes())))
        };
        assert_eq!(expand_tilde(&format!("~{name}/x.png"), dir.path()), Some(home.join("x.png")));
        assert_eq!(expand_tilde("~no-such-user-here/x.png", dir.path()), None);
        assert_eq!(image_path(&dir.path().join("notes.txt").to_string_lossy(), Path::new("/")), None);
        assert_eq!(image_path("hello world", Path::new("/")), None);
    }

    fn setup() -> (tempfile::TempDir, Store, PathBuf) {
        let dir = tempfile::tempdir().unwrap();
        let store = Store::open(&dir.path().join("history.sqlite")).unwrap();
        let cache = dir.path().join("cache");
        (dir, store, cache)
    }

    fn page(store: &Store, cache: &Path, home: &Path) -> Vec<serde_json::Value> {
        serde_json::from_str(&list(store, cache, home, 0, 100).unwrap()).unwrap()
    }

    const PNG: &[u8] = b"\x89PNG\r\n\x1a\nfake";

    #[test]
    fn listing_shows_text_and_writes_images_privately() {
        let (dir, mut store, cache) = setup();
        let text = record(&mut store, vec![(TEXT.into(), b"  hello\n world ".to_vec())], 1).unwrap().unwrap();
        let image = record(&mut store, vec![("image/png".into(), PNG.to_vec())], 2).unwrap().unwrap();
        let items = page(&store, &cache, dir.path());
        assert_eq!(items[0]["id"], image.to_string());
        assert_eq!(items[0]["type"], "image");
        let path = PathBuf::from(items[0]["content"].as_str().unwrap());
        assert_eq!(std::fs::read(&path).unwrap(), PNG);
        use std::os::unix::fs::PermissionsExt;
        assert_eq!(std::fs::metadata(&path).unwrap().permissions().mode() & 0o777, 0o600);
        assert_eq!(std::fs::metadata(&cache).unwrap().permissions().mode() & 0o777, 0o700);
        assert!(path.to_string_lossy().ends_with(".png"));
        assert_eq!(
            items[1],
            json!({"id": text.to_string(), "content": "hello world", "type": "text", "pinned": false})
        );
    }

    #[test]
    fn copied_image_files_show_as_images() {
        let (dir, mut store, cache) = setup();
        let shot = dir.path().join("a b.png");
        std::fs::write(&shot, PNG).unwrap();
        let url = format!("file://{}", dir.path().join("a%20b.png").display());
        record(&mut store, vec![("text/uri-list".into(), url.into_bytes())], 1).unwrap();
        record(&mut store, vec![("text/uri-list".into(), b"file:///nowhere/x.txt".to_vec())], 2).unwrap();
        let items = page(&store, &cache, dir.path());
        assert_eq!(items[0]["type"], "text");
        assert_eq!(items[0]["content"], "/nowhere/x.txt");
        assert_eq!(items[1]["type"], "image");
        assert_eq!(items[1]["content"], shot.to_string_lossy().as_ref());
    }

    #[test]
    fn cache_files_of_gone_entries_are_cleaned_and_others_kept() {
        let (dir, mut store, cache) = setup();
        let a = record(&mut store, vec![("image/png".into(), PNG.to_vec())], 1).unwrap().unwrap();
        page(&store, &cache, dir.path());
        std::fs::write(cache.join("notes.txt"), b"x").unwrap();
        delete(&mut store, &cache, a).unwrap();
        let left: Vec<String> =
            std::fs::read_dir(&cache).unwrap().flatten().map(|e| e.file_name().into_string().unwrap()).collect();
        assert_eq!(left, ["notes.txt"]);
        let b = record(&mut store, vec![("image/jpeg".into(), b"\xff\xd8\xff".to_vec())], 2).unwrap().unwrap();
        page(&store, &cache, dir.path());
        std::fs::write(cache.join(format!("{}-{}.png", b + 50, "0".repeat(12))), b"stale").unwrap();
        page(&store, &cache, dir.path());
        let mut left: Vec<String> =
            std::fs::read_dir(&cache).unwrap().flatten().map(|e| e.file_name().into_string().unwrap()).collect();
        left.sort();
        assert_eq!(left.len(), 2);
        assert!(left[0].starts_with(&format!("{b}-")) && left[0].ends_with(".jpg"));
        wipe(&mut store, &cache).unwrap();
        let left: Vec<String> =
            std::fs::read_dir(&cache).unwrap().flatten().map(|e| e.file_name().into_string().unwrap()).collect();
        assert_eq!(left, ["notes.txt"], "wipe leaves files it did not write");
    }

    #[test]
    fn cache_names_are_recognised_exactly() {
        assert_eq!(cached_id("12-0123456789ab.png"), Some(12));
        assert_eq!(cached_id("12.png"), None);
        assert_eq!(cached_id("12-0123.png"), None);
        assert_eq!(cached_id("x-0123456789ab.png"), None);
        assert_eq!(cached_id("pinned.json"), None);
    }

    #[test]
    fn the_cliphist_history_is_imported_once_with_its_pins() {
        let (dir, mut store, cache) = setup();
        create_cache(&cache);
        std::fs::write(cache.join("pinned.json"), r#"["424","422","999"]"#).unwrap();
        std::fs::write(cache.join("424.png"), b"old").unwrap();
        let newer = record(&mut store, vec![(TEXT.into(), b"copied after the update".to_vec())], 5_000).unwrap();
        let db = Path::new(env!("CARGO_MANIFEST_DIR")).join("src/clipboard/testdata/cliphist.db");
        let count = import_cliphist(&mut store, &cache, &db).unwrap();
        assert_eq!(count, 423);
        assert_eq!(import_cliphist(&mut store, &cache, &db).unwrap(), 0, "only once");
        assert!(!cache.join("pinned.json").exists());
        assert!(!cache.join("424.png").exists());

        let items = page(&store, &cache, dir.path());
        let pinned: Vec<&serde_json::Value> = items.iter().filter(|i| i["pinned"] == true).collect();
        assert_eq!(pinned.len(), 2);
        assert_eq!(pinned[0]["type"], "image", "the newest pin first");
        assert_eq!(pinned[1]["content"], "unicodé ✓ 日本語");
        let rest: Vec<&serde_json::Value> = items.iter().filter(|i| i["pinned"] == false).collect();
        assert_eq!(rest[0]["id"], newer.unwrap().to_string(), "what came after the update stays newest");
        assert_eq!(rest[1]["content"], "last one");
        assert_eq!(rest[3]["content"], "copy file:///home/me/a%20b.txt");
        let multi = store.list(0, 1000).unwrap().into_iter().find(|r| r.preview.starts_with("multi")).unwrap();
        assert_eq!(store.text(multi.id).unwrap().as_deref(), Some("multi\nline\ttext  with   blanks\n"));
    }

    #[test]
    fn a_newer_cliphist_history_imports_with_its_kinds() {
        let (dir, mut store, cache) = setup();
        let db = Path::new(env!("CARGO_MANIFEST_DIR")).join("src/clipboard/testdata/cliphist-master.db");
        assert_eq!(import_cliphist(&mut store, &cache, &db).unwrap(), 152);
        let items = page(&store, &cache, dir.path());
        assert_eq!(items[0]["content"], "no type given");
        assert_eq!(items[1]["content"], "utf8 string ✓");
        assert_eq!(items[2]["type"], "image");
        assert_eq!(items[3]["content"], "master entry 150");
    }

    #[test]
    fn a_missing_cliphist_history_still_counts_as_imported() {
        let (_dir, mut store, cache) = setup();
        assert_eq!(import_cliphist(&mut store, &cache, Path::new("/nonexistent/cliphist/db")).unwrap(), 0);
        assert_eq!(store.meta(IMPORTED).unwrap().as_deref(), Some("0"));
    }

    #[test]
    fn exports_read_like_cliphist() {
        let (_dir, mut store, _cache) = setup();
        let png = {
            let mut out = std::io::Cursor::new(Vec::new());
            image::RgbImage::new(96, 40).write_to(&mut out, image::ImageFormat::Png).unwrap();
            out.into_inner()
        };
        let text = record(&mut store, vec![(TEXT.into(), b"  two\n  lines ".to_vec())], 1).unwrap().unwrap();
        let image = record(&mut store, vec![("image/png".into(), png.clone())], 2).unwrap().unwrap();
        let files = record(
            &mut store,
            vec![
                ("text/uri-list".into(), b"file:///a%20b".to_vec()),
                ("x-special/gnome-copied-files".into(), b"copy".to_vec()),
            ],
            3,
        )
        .unwrap()
        .unwrap();
        let odd = record(&mut store, vec![("image/x-foo".into(), vec![1; 2000])], 4).unwrap().unwrap();
        store.toggle_pin(text).unwrap();
        let lines = export_lines(&store).unwrap();
        assert_eq!(
            lines,
            [
                format!("{text}\ttwo lines"),
                format!("{odd}\t[[ binary data 2 KiB image/x-foo ]]"),
                format!("{files}\t/a b"),
                format!("{image}\t[[ binary data {} png 96x40 ]]", size_text(png.len())),
            ]
        );
        assert_eq!(line_id(&lines[2]), Some(files));
        assert_eq!(line_id(" 42 "), Some(42));
        assert_eq!(line_id("x\t42"), None);
        assert_eq!(primary(&store, image).unwrap(), Some(("image/png".into(), png)));
        assert_eq!(primary(&store, files).unwrap(), Some(("text/uri-list".into(), b"file:///a%20b".to_vec())));
        assert_eq!(primary(&store, 999).unwrap(), None);

        let items = cliphist_items(&store).unwrap();
        let ids: Vec<u64> = items.iter().map(|i| i.id).collect();
        assert_eq!(ids, [1, 2, 3, 4], "renumbered oldest first");
        assert_eq!(items[0].data, b"  two\n  lines ");
        assert_eq!(items[1].image, Some(("png".to_owned(), 96, 40)));
        assert_eq!(items[3].mime.as_deref(), Some("image/x-foo"));
    }

    #[test]
    fn sizes_are_written_as_cliphist_writes_them() {
        assert_eq!(size_text(500), "500 B");
        assert_eq!(size_text(27812), "27 KiB");
        assert_eq!(size_text(5 * 1024 * 1024), "5 MiB");
    }

    #[test]
    fn parts_survive_the_holder_framing() {
        let parts =
            vec![(TEXT.to_owned(), b"hi".to_vec()), ("image/png".to_owned(), vec![0; 70_000]), ("x".into(), vec![])];
        assert_eq!(decode_parts(&encode_parts(&parts)), Some(parts));
        assert_eq!(decode_parts(&[]), Some(vec![]));
        assert_eq!(decode_parts(&[9, 0, 0, 0, b'a']), None);
        let mut cut = encode_parts(&[(TEXT.to_owned(), b"hello".to_vec())]);
        cut.pop();
        assert_eq!(decode_parts(&cut), None);
    }

    #[test]
    fn the_history_lives_in_the_state_directory() {
        assert!(store_path(Path::new("/home/me")).ends_with("serpantinum/clipboard/history.sqlite"));
    }
}
