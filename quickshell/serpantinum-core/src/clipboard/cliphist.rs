//! Reads cliphist's history from its bbolt database, without cliphist, so it can be imported once.
//! The file is only read, under the shared lock bbolt readers take.

use std::collections::{HashMap, HashSet};
use std::fs::File;
use std::os::fd::AsRawFd;
use std::os::unix::fs::FileExt;
use std::path::{Path, PathBuf};
use std::time::{Duration, Instant};

const MAGIC: u32 = 0xED0C_DAED;
const VERSION: u32 = 2;
const PAGE_HEADER: usize = 16;
const ELEMENT: usize = 16;
const BRANCH: u16 = 0x01;
const LEAF: u16 = 0x02;
const META: u16 = 0x04;
const BUCKET_LEAF: u32 = 0x01;
const BUCKET_HEADER: usize = 16;
const MAX_DEPTH: usize = 64;
const LOCK_WAIT: Duration = Duration::from_secs(3);

/// One cliphist entry: its bytes, when it was stored (seconds) and the type it was stored as
#[derive(Debug, Clone, PartialEq)]
pub struct Item {
    pub id: u64,
    pub data: Vec<u8>,
    pub timestamp: Option<i64>,
    pub mime: Option<String>,
    /// The format, width and height of an image, as newer cliphist versions keep them
    pub image: Option<(String, u32, u32)>,
}

fn u16_at(b: &[u8], at: usize) -> Option<u16> {
    Some(u16::from_le_bytes(b.get(at..at + 2)?.try_into().ok()?))
}

fn u32_at(b: &[u8], at: usize) -> Option<u32> {
    Some(u32::from_le_bytes(b.get(at..at + 4)?.try_into().ok()?))
}

fn u64_at(b: &[u8], at: usize) -> Option<u64> {
    Some(u64::from_le_bytes(b.get(at..at + 8)?.try_into().ok()?))
}

fn fnv64a(bytes: &[u8]) -> u64 {
    bytes.iter().fold(0xcbf2_9ce4_8422_2325, |hash, &b| (hash ^ u64::from(b)).wrapping_mul(0x0100_0000_01b3))
}

struct Meta {
    page_size: usize,
    root: u64,
    pages: u64,
    txid: u64,
}

/// The meta page at `bytes`, when its magic, version and checksum hold
fn meta(bytes: &[u8]) -> Option<Meta> {
    if u16_at(bytes, 8)? & META == 0 {
        return None;
    }
    let m = bytes.get(PAGE_HEADER..PAGE_HEADER + 64)?;
    if u32_at(m, 0)? != MAGIC || u32_at(m, 4)? != VERSION || fnv64a(&m[..56]) != u64_at(m, 56)? {
        return None;
    }
    let page_size = u32_at(m, 8)? as usize;
    (512..=1 << 20).contains(&page_size).then_some(())?;
    Some(Meta { page_size, root: u64_at(m, 16)?, pages: u64_at(m, 40)?, txid: u64_at(m, 48)? })
}

struct Db {
    file: File,
    page_size: usize,
    pages: u64,
}

impl Db {
    fn open(file: File) -> Result<(Db, u64), String> {
        let mut first = vec![0u8; 4096];
        let n = file.read_at(&mut first, 0).map_err(|e| e.to_string())?;
        first.truncate(n);
        let zero = meta(&first);
        let size = zero.as_ref().map_or(4096, |m| m.page_size);
        let mut second = vec![0u8; PAGE_HEADER + 64];
        let one = file.read_exact_at(&mut second, size as u64).ok().and_then(|()| meta(&second));
        let best = match (zero, one) {
            (Some(a), Some(b)) => Some(if b.txid > a.txid { b } else { a }),
            (a, b) => a.or(b),
        };
        let best = best.ok_or("not a bbolt database")?;
        Ok((Db { file, page_size: best.page_size, pages: best.pages }, best.root))
    }

    /// A page with its overflow pages
    fn page(&self, id: u64) -> Option<Vec<u8>> {
        if id < 2 || id >= self.pages {
            return None;
        }
        let offset = id.checked_mul(self.page_size as u64)?;
        let mut header = [0u8; PAGE_HEADER];
        self.file.read_exact_at(&mut header, offset).ok()?;
        if u64_at(&header, 0)? != id {
            return None;
        }
        let overflow = u64::from(u32_at(&header, 12)?);
        if id + overflow >= self.pages {
            return None;
        }
        let mut page = vec![0u8; (overflow as usize + 1).checked_mul(self.page_size)?];
        self.file.read_exact_at(&mut page, offset).ok()?;
        Some(page)
    }

    /// Every key and value of the bucket rooted at page `root`, or held inline in `inline`, in key order
    fn walk(&self, root: u64, inline: Option<&[u8]>, out: &mut Vec<(Vec<u8>, Vec<u8>, bool)>) -> Option<()> {
        let mut seen = HashSet::new();
        match inline {
            Some(page) => self.walk_page(page, 0, &mut seen, out),
            None => {
                let page = self.page(root)?;
                seen.insert(root);
                self.walk_page(&page, 0, &mut seen, out)
            }
        }
    }

    fn walk_page(
        &self,
        page: &[u8],
        depth: usize,
        seen: &mut HashSet<u64>,
        out: &mut Vec<(Vec<u8>, Vec<u8>, bool)>,
    ) -> Option<()> {
        if depth > MAX_DEPTH {
            return None;
        }
        let flags = u16_at(page, 8)?;
        let count = u16_at(page, 10)? as usize;
        for i in 0..count {
            let at = PAGE_HEADER + i * ELEMENT;
            if flags & BRANCH != 0 {
                let child = u64_at(page, at + 8)?;
                if !seen.insert(child) {
                    return None;
                }
                let child_page = self.page(child)?;
                self.walk_page(&child_page, depth + 1, seen, out)?;
            } else if flags & LEAF != 0 {
                let element_flags = u32_at(page, at)?;
                let start = at.checked_add(u32_at(page, at + 4)? as usize)?;
                let key_end = start.checked_add(u32_at(page, at + 8)? as usize)?;
                let value_end = key_end.checked_add(u32_at(page, at + 12)? as usize)?;
                let key = page.get(start..key_end)?.to_vec();
                let value = page.get(key_end..value_end)?.to_vec();
                out.push((key, value, element_flags & BUCKET_LEAF != 0));
            } else {
                return None;
            }
        }
        Some(())
    }

    /// The keys and values of the named bucket in the root bucket
    fn bucket(&self, root: u64, name: &[u8]) -> Option<Vec<(Vec<u8>, Vec<u8>)>> {
        let mut top = Vec::new();
        self.walk(root, None, &mut top)?;
        let (_, header, _) = top.into_iter().find(|(key, _, is_bucket)| *is_bucket && key == name)?;
        let bucket_root = u64_at(&header, 0)?;
        let inline = (bucket_root == 0).then(|| header.get(BUCKET_HEADER..)).flatten();
        if bucket_root == 0 && inline.is_none() {
            return None;
        }
        let mut items = Vec::new();
        self.walk(bucket_root, inline, &mut items)?;
        Some(items.into_iter().filter(|(_, _, is_bucket)| !is_bucket).map(|(k, v, _)| (k, v)).collect())
    }
}

/// Takes bbolt's shared reader lock, waiting a little for a writer to finish
fn lock_shared(file: &File) -> bool {
    let deadline = Instant::now() + LOCK_WAIT;
    loop {
        // SAFETY: flock on an open descriptor has no other preconditions
        if unsafe { libc::flock(file.as_raw_fd(), libc::LOCK_SH | libc::LOCK_NB) } == 0 {
            return true;
        }
        if Instant::now() >= deadline {
            return false;
        }
        std::thread::sleep(Duration::from_millis(50));
    }
}

/// Every entry of cliphist's database at `path`, oldest first
pub fn read(path: &Path) -> Result<Vec<Item>, String> {
    let file = File::open(path).map_err(|e| format!("cannot open {}: {e}", path.display()))?;
    if !lock_shared(&file) {
        return Err(format!("{} stays locked", path.display()));
    }
    let (db, root) = Db::open(file)?;
    let entries = db.bucket(root, b"b").ok_or("the database has no readable history bucket")?;
    Ok(items(entries, db.bucket(root, b"metadata").unwrap_or_default()))
}

/// The entries of the `b` bucket, oldest first, with what the `metadata` bucket of newer cliphist
/// versions tells of each: `{"timestamp": seconds, "mime": type}`
fn items(entries: Vec<(Vec<u8>, Vec<u8>)>, metadata: Vec<(Vec<u8>, Vec<u8>)>) -> Vec<Item> {
    let metadata: HashMap<Vec<u8>, serde_json::Value> =
        metadata.into_iter().filter_map(|(k, v)| Some((k, serde_json::from_slice(&v).ok()?))).collect();
    let mut items: Vec<Item> = entries
        .into_iter()
        .filter_map(|(key, data)| {
            let id = u64::from_be_bytes(key.as_slice().try_into().ok()?);
            let meta = metadata.get(&key);
            let timestamp = meta.and_then(|m| m.get("timestamp")?.as_i64()).filter(|t| *t > 0);
            let mime = meta.and_then(|m| m.get("mime")?.as_str()).filter(|m| !m.is_empty()).map(str::to_owned);
            let image = meta.and_then(|m| {
                let image = m.get("image")?;
                let format = image.get("format")?.as_str().filter(|f| !f.is_empty())?;
                let size = |key| image.get(key).and_then(serde_json::Value::as_u64).unwrap_or(0) as u32;
                Some((format.to_owned(), size("width"), size("height")))
            });
            Some(Item { id, data, timestamp, mime, image })
        })
        .collect();
    items.sort_by_key(|item| item.id);
    items
}

const PAGE_SIZE: usize = 4096;
const FREELIST: u16 = 0x10;

/// Pages of a bbolt file being written; page 0 and 1 are the meta pages, 2 the freelist
struct Pages(Vec<Vec<u8>>);

impl Pages {
    /// Places a page whose header is still blank, sized to whole pages, and returns its id
    fn add(&mut self, mut page: Vec<u8>, flags: u16, count: usize) -> u64 {
        let id = self.0.len() as u64;
        let span = page.len().div_ceil(PAGE_SIZE).max(1);
        page.resize(span * PAGE_SIZE, 0);
        page[0..8].copy_from_slice(&id.to_le_bytes());
        page[8..10].copy_from_slice(&flags.to_le_bytes());
        page[10..12].copy_from_slice(&(count as u16).to_le_bytes());
        page[12..16].copy_from_slice(&((span - 1) as u32).to_le_bytes());
        self.0.push(page);
        self.0.extend((1..span).map(|_| Vec::new()));
        id
    }

    /// A leaf page of `(key, value, element flags)`
    fn leaf(&mut self, items: &[(Vec<u8>, Vec<u8>, u32)]) -> u64 {
        let mut page = vec![0u8; PAGE_HEADER + items.len() * ELEMENT];
        for (i, (key, value, flags)) in items.iter().enumerate() {
            let at = PAGE_HEADER + i * ELEMENT;
            let pos = (page.len() - at) as u32;
            page[at..at + 4].copy_from_slice(&flags.to_le_bytes());
            page[at + 4..at + 8].copy_from_slice(&pos.to_le_bytes());
            page[at + 8..at + 12].copy_from_slice(&(key.len() as u32).to_le_bytes());
            page[at + 12..at + 16].copy_from_slice(&(value.len() as u32).to_le_bytes());
            page.extend_from_slice(key);
            page.extend_from_slice(value);
        }
        self.add(page, LEAF, items.len())
    }

    /// A branch page of `(first key, child page)`
    fn branch(&mut self, children: &[(Vec<u8>, u64)]) -> u64 {
        let mut page = vec![0u8; PAGE_HEADER + children.len() * ELEMENT];
        for (i, (key, child)) in children.iter().enumerate() {
            let at = PAGE_HEADER + i * ELEMENT;
            let pos = (page.len() - at) as u32;
            page[at..at + 4].copy_from_slice(&pos.to_le_bytes());
            page[at + 4..at + 8].copy_from_slice(&(key.len() as u32).to_le_bytes());
            page[at + 8..at + 16].copy_from_slice(&child.to_le_bytes());
            page.extend_from_slice(key);
        }
        self.add(page, BRANCH, children.len())
    }

    /// A tree of the sorted `items`, filling pages as far as they go; returns its root page
    fn tree(&mut self, items: &[(Vec<u8>, Vec<u8>, u32)]) -> u64 {
        let mut level: Vec<(Vec<u8>, u64)> = Vec::new();
        let mut start = 0;
        while start < items.len() || level.is_empty() {
            let mut end = start;
            let mut size = PAGE_HEADER;
            while end < items.len() {
                let more = ELEMENT + items[end].0.len() + items[end].1.len();
                if end > start && size + more > PAGE_SIZE {
                    break;
                }
                size += more;
                end += 1;
            }
            let first = items.get(start).map(|i| i.0.clone()).unwrap_or_default();
            level.push((first, self.leaf(&items[start..end])));
            start = end;
            if start >= items.len() {
                break;
            }
        }
        while level.len() > 1 {
            let mut parents = Vec::new();
            for chunk in level.chunks((PAGE_SIZE - PAGE_HEADER) / (ELEMENT + 8)) {
                parents.push((chunk[0].0.clone(), self.branch(chunk)));
            }
            level = parents;
        }
        level[0].1
    }
}

fn meta_page(id: u64, root: u64, pages: u64, txid: u64) -> Vec<u8> {
    let mut page = vec![0u8; PAGE_SIZE];
    page[0..8].copy_from_slice(&id.to_le_bytes());
    page[8..10].copy_from_slice(&META.to_le_bytes());
    let m = &mut page[PAGE_HEADER..PAGE_HEADER + 64];
    m[0..4].copy_from_slice(&MAGIC.to_le_bytes());
    m[4..8].copy_from_slice(&VERSION.to_le_bytes());
    m[8..12].copy_from_slice(&(PAGE_SIZE as u32).to_le_bytes());
    m[16..24].copy_from_slice(&root.to_le_bytes());
    m[32..40].copy_from_slice(&2u64.to_le_bytes());
    m[40..48].copy_from_slice(&pages.to_le_bytes());
    m[48..56].copy_from_slice(&txid.to_le_bytes());
    let checksum = fnv64a(&m[..56]);
    m[56..64].copy_from_slice(&checksum.to_le_bytes());
    page
}

/// The bytes of a cliphist database holding `items`, ids and all, with the metadata newer
/// cliphist versions keep; cliphist goes on numbering after the highest id
pub fn database(items: &[Item]) -> Vec<u8> {
    let mut pages = Pages(vec![Vec::new(), Vec::new()]);
    pages.add(Vec::new(), FREELIST, 0);
    let mut items: Vec<&Item> = items.iter().collect();
    items.sort_by_key(|i| i.id);
    let data: Vec<(Vec<u8>, Vec<u8>, u32)> =
        items.iter().map(|i| (i.id.to_be_bytes().to_vec(), i.data.clone(), 0)).collect();
    let metadata: Vec<(Vec<u8>, Vec<u8>, u32)> = items
        .iter()
        .map(|i| {
            let mut meta =
                serde_json::json!({ "timestamp": i.timestamp.unwrap_or(0), "mime": i.mime.clone().unwrap_or_default() });
            if let Some((format, width, height)) = &i.image {
                meta["image"] = serde_json::json!({ "format": format, "width": width, "height": height });
            }
            (i.id.to_be_bytes().to_vec(), meta.to_string().into_bytes(), 0)
        })
        .collect();
    let sequence = items.last().map_or(0, |i| i.id);
    let mut buckets = Vec::new();
    for (name, tree, sequence) in [(&b"b"[..], &data, sequence), (&b"metadata"[..], &metadata, 0)] {
        let root = pages.tree(tree);
        let mut header = root.to_le_bytes().to_vec();
        header.extend_from_slice(&sequence.to_le_bytes());
        buckets.push((name.to_vec(), header, BUCKET_LEAF));
    }
    let root = pages.tree(&buckets);
    let count = pages.0.len() as u64;
    pages.0[0] = meta_page(0, root, count, 0);
    pages.0[1] = meta_page(1, root, count, 1);
    pages.0.concat()
}

/// Writes a cliphist database to `path`, which must not exist yet, readable by its owner only
pub fn export(path: &Path, items: &[Item]) -> Result<(), String> {
    use std::io::Write;
    use std::os::unix::fs::OpenOptionsExt;
    let mut file = std::fs::OpenOptions::new()
        .write(true)
        .create_new(true)
        .mode(0o600)
        .open(path)
        .map_err(|e| format!("cannot create {}: {e}", path.display()))?;
    file.write_all(&database(items)).and_then(|()| file.sync_all()).map_err(|e| {
        let _ = std::fs::remove_file(path);
        format!("cannot write {}: {e}", path.display())
    })
}

/// Where cliphist keeps its database: `CLIPHIST_DB_PATH`, `db-path` in its config, else its default
pub fn db_path(home: &Path) -> PathBuf {
    db_path_from(home, &|name| std::env::var_os(name))
}

fn db_path_from(home: &Path, var: &dyn Fn(&str) -> Option<std::ffi::OsString>) -> PathBuf {
    let env = |name: &str| var(name).filter(|v| !v.is_empty()).map(PathBuf::from);
    if let Some(path) = env("CLIPHIST_DB_PATH") {
        return path;
    }
    let config_home = env("XDG_CONFIG_HOME").unwrap_or_else(|| home.join(".config"));
    let config = env("CLIPHIST_CONFIG_PATH").unwrap_or_else(|| config_home.join("cliphist/config"));
    let configured = std::fs::read_to_string(config).ok().and_then(|text| {
        text.lines().find_map(|line| {
            let (name, value) = line.trim().split_once(char::is_whitespace)?;
            (name == "db-path").then(|| value.trim().to_owned()).filter(|v| !v.is_empty())
        })
    });
    if let Some(path) = configured {
        return super::expand_tilde(&path, home).unwrap_or_else(|| PathBuf::from(path));
    }
    env("XDG_CACHE_HOME").unwrap_or_else(|| home.join(".cache")).join("cliphist/db")
}

#[cfg(test)]
mod tests {
    use super::*;

    const FIXTURE: &str = concat!(env!("CARGO_MANIFEST_DIR"), "/src/clipboard/testdata/cliphist.db");
    const EXPECTED: &str = concat!(env!("CARGO_MANIFEST_DIR"), "/src/clipboard/testdata/cliphist.json");

    #[test]
    fn reads_what_cliphist_itself_lists() {
        let items = read(Path::new(FIXTURE)).unwrap();
        let expected: Vec<serde_json::Value> =
            serde_json::from_str(&std::fs::read_to_string(EXPECTED).unwrap()).unwrap();
        assert_eq!(items.len(), expected.len());
        for (item, want) in items.iter().zip(&expected) {
            use sha2::Digest;
            let digest: String = sha2::Sha256::digest(&item.data).iter().map(|b| format!("{b:02x}")).collect();
            assert_eq!(item.id, want["id"].as_u64().unwrap());
            assert_eq!(digest, want["sha256"].as_str().unwrap(), "entry {}", item.id);
            assert_eq!(item.mime, None, "cliphist 0.7 keeps no metadata");
            assert_eq!(item.timestamp, None);
        }
        assert!(items.iter().any(|i| i.data.len() > 3 * 4096), "the fixture holds an overflow page");
    }

    #[test]
    fn reads_the_metadata_of_newer_cliphist() {
        let dir = concat!(env!("CARGO_MANIFEST_DIR"), "/src/clipboard/testdata/");
        let items = read(&Path::new(dir).join("cliphist-master.db")).unwrap();
        let expected: Vec<serde_json::Value> =
            serde_json::from_str(&std::fs::read_to_string(Path::new(dir).join("cliphist-master.json")).unwrap())
                .unwrap();
        assert_eq!(items.len(), expected.len());
        for (item, want) in items.iter().zip(&expected) {
            use sha2::Digest;
            let digest: String = sha2::Sha256::digest(&item.data).iter().map(|b| format!("{b:02x}")).collect();
            assert_eq!(item.id, want["id"].as_u64().unwrap());
            assert_eq!(digest, want["sha256"].as_str().unwrap(), "entry {}", item.id);
            assert_eq!(item.mime.as_deref(), want["mime"].as_str().filter(|m| !m.is_empty()), "entry {}", item.id);
            assert!(item.timestamp.is_some_and(|t| t > 1_700_000_000));
        }
        let image = items.iter().find(|i| i.mime.as_deref() == Some("image/png")).unwrap();
        assert_eq!(image.image, Some(("png".to_owned(), 80, 80)));
        assert!(image.data.len() > 3 * 4096);
        assert!(items.iter().filter(|i| i.mime.as_deref() != Some("image/png")).all(|i| i.image.is_none()));
    }

    #[test]
    fn reads_a_bucket_held_inline() {
        let path = concat!(env!("CARGO_MANIFEST_DIR"), "/src/clipboard/testdata/cliphist-inline.db");
        let items = read(Path::new(path)).unwrap();
        let data: Vec<(u64, &[u8])> = items.iter().map(|i| (i.id, i.data.as_slice())).collect();
        assert_eq!(data, [(1, &b"tiny one"[..]), (2, &b"tiny two"[..])]);
    }

    #[test]
    fn metadata_of_newer_versions_gives_the_time_and_type() {
        let key = |id: u64| id.to_be_bytes().to_vec();
        let entries = vec![(key(9), b"img".to_vec()), (key(3), b"text".to_vec()), (b"short".to_vec(), b"x".to_vec())];
        let metadata = vec![
            (key(9), br#"{"timestamp":1700000000,"mime":"image/png","image":{"format":"png"}}"#.to_vec()),
            (key(3), br#"{"timestamp":0,"mime":""}"#.to_vec()),
            (key(4), b"not json".to_vec()),
        ];
        let items = items(entries, metadata);
        assert_eq!(items.len(), 2, "keys that are not ids are skipped");
        assert_eq!((items[0].id, items[0].timestamp, items[0].mime.as_deref()), (3, None, None));
        assert_eq!(
            (items[1].id, items[1].timestamp, items[1].mime.as_deref()),
            (9, Some(1_700_000_000), Some("image/png"))
        );
        assert_eq!(items[1].image, Some(("png".to_owned(), 0, 0)));
        assert_eq!(items[0].image, None);
    }

    #[test]
    fn written_databases_read_back_whole() {
        let mut items: Vec<Item> = (1..=900u64)
            .map(|id| Item {
                id,
                data: format!("entry {id} {}", "x".repeat((id % 50) as usize)).into_bytes(),
                timestamp: Some(1_700_000_000 + id as i64),
                mime: Some("text/plain;charset=utf-8".into()),
                image: None,
            })
            .collect();
        items.push(Item {
            id: 901,
            data: vec![7u8; 3 * PAGE_SIZE + 5],
            timestamp: None,
            mime: Some("image/png".into()),
            image: Some(("png".into(), 96, 64)),
        });
        items.push(Item { id: 902, data: Vec::new(), timestamp: Some(5), mime: None, image: None });
        let dir = tempfile::tempdir().unwrap();
        let path = dir.path().join("db");
        export(&path, &items).unwrap();
        use std::os::unix::fs::PermissionsExt;
        assert_eq!(std::fs::metadata(&path).unwrap().permissions().mode() & 0o777, 0o600);
        let back = read(&path).unwrap();
        assert_eq!(back.len(), items.len());
        for (a, b) in back.iter().zip(&items) {
            assert_eq!((a.id, &a.data), (b.id, &b.data));
            assert_eq!(a.timestamp, b.timestamp);
            assert_eq!(a.mime, b.mime);
            assert_eq!(a.image, b.image);
        }
        assert!(export(&path, &items).is_err(), "an existing file is never overwritten");
        let empty = dir.path().join("empty");
        export(&empty, &[]).unwrap();
        assert!(read(&empty).unwrap().is_empty());
    }

    #[test]
    fn rejects_files_that_are_not_bbolt() {
        let dir = tempfile::tempdir().unwrap();
        let path = dir.path().join("db");
        std::fs::write(&path, vec![7u8; 9000]).unwrap();
        assert!(read(&path).is_err());
        std::fs::write(&path, b"").unwrap();
        assert!(read(&path).is_err());
        assert!(read(&dir.path().join("missing")).is_err());
    }

    #[test]
    fn a_corrupted_page_fails_instead_of_misreading() {
        let dir = tempfile::tempdir().unwrap();
        let path = dir.path().join("db");
        let mut bytes = std::fs::read(FIXTURE).unwrap();
        let page_size = u32_at(&bytes, PAGE_HEADER + 8).unwrap() as usize;
        for page in 2..bytes.len() / page_size {
            let at = page * page_size;
            bytes[at..at + 8].copy_from_slice(&u64::MAX.to_le_bytes());
        }
        std::fs::write(&path, &bytes).unwrap();
        assert!(read(&path).is_err());
    }

    #[test]
    fn the_database_path_follows_cliphist() {
        let dir = tempfile::tempdir().unwrap();
        let root = dir.path().to_path_buf();
        let vars = move |name: &str| match name {
            "XDG_CONFIG_HOME" => Some(root.join("config").into_os_string()),
            "XDG_CACHE_HOME" => Some(root.join("cache").into_os_string()),
            _ => None,
        };
        assert_eq!(db_path_from(dir.path(), &vars), dir.path().join("cache/cliphist/db"));
        std::fs::create_dir_all(dir.path().join("config/cliphist")).unwrap();
        std::fs::write(dir.path().join("config/cliphist/config"), "max-items 20\ndb-path ~/clips.db\n").unwrap();
        assert_eq!(db_path_from(dir.path(), &vars), dir.path().join("clips.db"));
        let explicit = |name: &str| (name == "CLIPHIST_DB_PATH").then(|| "/x/db".into());
        assert_eq!(db_path_from(dir.path(), &explicit), PathBuf::from("/x/db"));
    }
}
