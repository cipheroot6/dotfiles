//! The clipboard history in sqlite. Only its owner may read it, and deleted entries are overwritten
//! in the file, since copies hold whatever was copied.

use std::fs::{DirBuilder, OpenOptions};
use std::os::unix::fs::{DirBuilderExt, OpenOptionsExt, PermissionsExt};
use std::path::Path;

use rusqlite::{Connection, OptionalExtension, params};

use super::offer::{Entry, Kind, TEXT, URI_LIST, uri_text};

/// Unpinned entries past this many are dropped, as cliphist does
pub const MAX_ENTRIES: usize = 750;
/// The oldest unpinned entries are dropped while all of them hold more than this
pub const MAX_BYTES: i64 = 512 * 1024 * 1024;

const SCHEMA: &str = "
    CREATE TABLE IF NOT EXISTS entries(
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        kind TEXT NOT NULL,
        hash BLOB NOT NULL UNIQUE,
        preview TEXT NOT NULL,
        used INTEGER NOT NULL,
        pinned INTEGER NOT NULL DEFAULT 0,
        size INTEGER NOT NULL
    );
    CREATE INDEX IF NOT EXISTS entries_order ON entries(pinned DESC, used DESC, id DESC);
    CREATE TABLE IF NOT EXISTS parts(
        entry INTEGER NOT NULL REFERENCES entries(id) ON DELETE CASCADE,
        mime TEXT NOT NULL,
        data BLOB NOT NULL,
        PRIMARY KEY(entry, mime)
    );
    CREATE TABLE IF NOT EXISTS meta(key TEXT PRIMARY KEY, value TEXT NOT NULL);
";

/// One listed entry
#[derive(Debug, Clone, PartialEq)]
pub struct Row {
    pub id: i64,
    pub kind: Kind,
    pub hash: Vec<u8>,
    pub preview: String,
    pub pinned: bool,
}

pub struct Store {
    conn: Connection,
    max_bytes: i64,
}

fn sql(error: rusqlite::Error) -> String {
    error.to_string()
}

impl Store {
    /// Opens the history at `path`, creating it and its folder readable by the owner only
    pub fn open(path: &Path) -> Result<Store, String> {
        if let Some(dir) = path.parent() {
            DirBuilder::new()
                .recursive(true)
                .mode(0o700)
                .create(dir)
                .map_err(|e| format!("cannot create {}: {e}", dir.display()))?;
        }
        OpenOptions::new()
            .create(true)
            .append(true)
            .mode(0o600)
            .open(path)
            .map_err(|e| format!("cannot open {}: {e}", path.display()))?;
        let _ = std::fs::set_permissions(path, std::fs::Permissions::from_mode(0o600));
        let conn = Connection::open(path).map_err(sql)?;
        conn.busy_timeout(std::time::Duration::from_secs(5)).map_err(sql)?;
        conn.execute_batch("PRAGMA foreign_keys=ON; PRAGMA secure_delete=ON; PRAGMA journal_mode=DELETE;")
            .map_err(sql)?;
        conn.execute_batch(SCHEMA).map_err(sql)?;
        Ok(Store { conn, max_bytes: MAX_BYTES })
    }

    /// Keeps `entry` as used at `at` (milliseconds), merged into the entry it duplicates, and returns
    /// its id
    pub fn record(&mut self, entry: &Entry, at: i64) -> Result<i64, String> {
        let tx = self.conn.transaction().map_err(sql)?;
        let existing: Option<i64> = tx
            .query_row("SELECT id FROM entries WHERE hash = ?1", [&entry.hash], |r| r.get(0))
            .optional()
            .map_err(sql)?;
        let size = entry.size() as i64;
        let id = match existing {
            Some(id) => {
                tx.execute(
                    "UPDATE entries SET kind = ?2, preview = ?3, used = max(used, ?4), size = ?5 WHERE id = ?1",
                    params![id, entry.kind.name(), entry.preview, at, size],
                )
                .map_err(sql)?;
                tx.execute("DELETE FROM parts WHERE entry = ?1", [id]).map_err(sql)?;
                id
            }
            None => {
                tx.execute(
                    "INSERT INTO entries(kind, hash, preview, used, size) VALUES (?1, ?2, ?3, ?4, ?5)",
                    params![entry.kind.name(), entry.hash, entry.preview, at, size],
                )
                .map_err(sql)?;
                tx.last_insert_rowid()
            }
        };
        for (mime, data) in &entry.parts {
            tx.execute("INSERT OR REPLACE INTO parts(entry, mime, data) VALUES (?1, ?2, ?3)", params![id, mime, data])
                .map_err(sql)?;
        }
        Self::prune(&tx, self.max_bytes)?;
        tx.commit().map_err(sql)?;
        Ok(id)
    }

    fn prune(tx: &rusqlite::Transaction, max_bytes: i64) -> Result<(), String> {
        tx.execute(
            "DELETE FROM entries WHERE pinned = 0 AND id NOT IN
                (SELECT id FROM entries WHERE pinned = 0 ORDER BY used DESC, id DESC LIMIT ?1)",
            [MAX_ENTRIES as i64],
        )
        .map_err(sql)?;
        loop {
            let total: i64 = tx
                .query_row("SELECT coalesce(sum(size), 0) FROM entries WHERE pinned = 0", [], |r| r.get(0))
                .map_err(sql)?;
            let count: i64 =
                tx.query_row("SELECT count(*) FROM entries WHERE pinned = 0", [], |r| r.get(0)).map_err(sql)?;
            // The newest entry stays even when it alone is past the limit
            if total <= max_bytes || count <= 1 {
                return Ok(());
            }
            tx.execute(
                "DELETE FROM entries WHERE id = (SELECT id FROM entries WHERE pinned = 0 ORDER BY used ASC, id ASC LIMIT 1)",
                [],
            )
            .map_err(sql)?;
        }
    }

    /// Marks an entry used at `at`, which moves it to the top; false when there is no such entry
    pub fn touch(&mut self, id: i64, at: i64) -> Result<bool, String> {
        let changed = self.conn.execute("UPDATE entries SET used = max(used, ?2) WHERE id = ?1", params![id, at]);
        changed.map(|n| n > 0).map_err(sql)
    }

    /// Pinned entries first, then the rest, each newest first
    pub fn list(&self, offset: usize, limit: usize) -> Result<Vec<Row>, String> {
        let mut statement = self
            .conn
            .prepare(
                "SELECT id, kind, hash, preview, pinned FROM entries
                 ORDER BY pinned DESC, used DESC, id DESC LIMIT ?1 OFFSET ?2",
            )
            .map_err(sql)?;
        let rows = statement
            .query_map(params![limit as i64, offset as i64], |r| {
                Ok(Row {
                    id: r.get(0)?,
                    kind: Kind::from_name(&r.get::<_, String>(1)?),
                    hash: r.get(2)?,
                    preview: r.get(3)?,
                    pinned: r.get::<_, i64>(4)? != 0,
                })
            })
            .map_err(sql)?;
        rows.collect::<Result<_, _>>().map_err(sql)
    }

    /// Every entry, least recently used first, with when it was last used (milliseconds)
    pub fn by_use(&self) -> Result<Vec<(Row, i64)>, String> {
        let mut statement = self
            .conn
            .prepare("SELECT id, kind, hash, preview, pinned, used FROM entries ORDER BY used ASC, id ASC")
            .map_err(sql)?;
        let rows = statement
            .query_map([], |r| {
                let row = Row {
                    id: r.get(0)?,
                    kind: Kind::from_name(&r.get::<_, String>(1)?),
                    hash: r.get(2)?,
                    preview: r.get(3)?,
                    pinned: r.get::<_, i64>(4)? != 0,
                };
                Ok((row, r.get(5)?))
            })
            .map_err(sql)?;
        rows.collect::<Result<_, _>>().map_err(sql)
    }

    /// The kind of an entry
    pub fn kind(&self, id: i64) -> Result<Option<Kind>, String> {
        self.conn
            .query_row("SELECT kind FROM entries WHERE id = ?1", [id], |r| r.get::<_, String>(0))
            .optional()
            .map(|k| k.map(|k| Kind::from_name(&k)))
            .map_err(sql)
    }

    /// The ids of every entry, newest first
    pub fn ids(&self) -> Result<Vec<i64>, String> {
        let mut statement = self.conn.prepare("SELECT id FROM entries ORDER BY used DESC, id DESC").map_err(sql)?;
        let ids = statement.query_map([], |r| r.get(0)).map_err(sql)?;
        ids.collect::<Result<_, _>>().map_err(sql)
    }

    #[cfg(test)]
    pub fn len(&self) -> Result<usize, String> {
        self.conn.query_row("SELECT count(*) FROM entries", [], |r| r.get::<_, i64>(0)).map(|n| n as usize).map_err(sql)
    }

    /// The stored parts of an entry, by type
    pub fn parts(&self, id: i64) -> Result<Vec<(String, Vec<u8>)>, String> {
        let mut statement =
            self.conn.prepare("SELECT mime, data FROM parts WHERE entry = ?1 ORDER BY rowid").map_err(sql)?;
        let parts = statement.query_map([id], |r| Ok((r.get(0)?, r.get(1)?))).map_err(sql)?;
        parts.collect::<Result<_, _>>().map_err(sql)
    }

    pub fn part(&self, id: i64, mime: &str) -> Result<Option<Vec<u8>>, String> {
        self.conn
            .query_row("SELECT data FROM parts WHERE entry = ?1 AND mime = ?2", params![id, mime], |r| r.get(0))
            .optional()
            .map_err(sql)
    }

    /// The image of an entry, with its type
    pub fn image(&self, id: i64) -> Result<Option<(String, Vec<u8>)>, String> {
        self.conn
            .query_row(
                "SELECT mime, data FROM parts WHERE entry = ?1 AND mime LIKE 'image/%' ORDER BY rowid LIMIT 1",
                [id],
                |r| Ok((r.get(0)?, r.get(1)?)),
            )
            .optional()
            .map_err(sql)
    }

    /// The whole text of an entry: its text, else the paths of its files
    pub fn text(&self, id: i64) -> Result<Option<String>, String> {
        if let Some(text) = self.part(id, TEXT)? {
            return Ok(Some(String::from_utf8_lossy(&text).into_owned()));
        }
        Ok(self.part(id, URI_LIST)?.map(|list| uri_text(&list)))
    }

    /// Pins or unpins an entry; false when there is no such entry
    pub fn toggle_pin(&mut self, id: i64) -> Result<bool, String> {
        let changed = self.conn.execute("UPDATE entries SET pinned = 1 - pinned WHERE id = ?1", [id]).map_err(sql)?;
        Ok(changed > 0)
    }

    pub fn set_pinned(&mut self, id: i64, pinned: bool) -> Result<(), String> {
        self.conn.execute("UPDATE entries SET pinned = ?2 WHERE id = ?1", params![id, pinned as i64]).map_err(sql)?;
        Ok(())
    }

    pub fn delete(&mut self, id: i64) -> Result<bool, String> {
        Ok(self.conn.execute("DELETE FROM entries WHERE id = ?1", [id]).map_err(sql)? > 0)
    }

    /// Deletes every entry and shrinks the file, so nothing of them is left in it
    pub fn wipe(&mut self) -> Result<(), String> {
        self.conn.execute_batch("DELETE FROM parts; DELETE FROM entries; VACUUM;").map_err(sql)
    }

    /// The oldest time any entry was used, in milliseconds
    pub fn oldest(&self) -> Result<Option<i64>, String> {
        self.conn.query_row("SELECT min(used) FROM entries", [], |r| r.get(0)).map_err(sql)
    }

    pub fn meta(&self, key: &str) -> Result<Option<String>, String> {
        self.conn.query_row("SELECT value FROM meta WHERE key = ?1", [key], |r| r.get(0)).optional().map_err(sql)
    }

    pub fn set_meta(&mut self, key: &str, value: &str) -> Result<(), String> {
        self.conn.execute("INSERT OR REPLACE INTO meta(key, value) VALUES (?1, ?2)", [key, value]).map_err(sql)?;
        Ok(())
    }
}

#[cfg(test)]
mod tests {
    use super::super::offer::build;
    use super::*;

    fn text(text: &str) -> Entry {
        build(vec![(TEXT.to_owned(), text.as_bytes().to_vec())]).unwrap()
    }

    fn open() -> (tempfile::TempDir, Store) {
        let dir = tempfile::tempdir().unwrap();
        let store = Store::open(&dir.path().join("state/clipboard/history.sqlite")).unwrap();
        (dir, store)
    }

    fn previews(store: &Store) -> Vec<String> {
        store.list(0, 10_000).unwrap().into_iter().map(|r| r.preview).collect()
    }

    #[test]
    fn only_the_owner_can_read_the_history() {
        let (dir, _store) = open();
        let mode = |p: &Path| std::fs::metadata(p).unwrap().permissions().mode() & 0o777;
        assert_eq!(mode(&dir.path().join("state/clipboard")), 0o700);
        assert_eq!(mode(&dir.path().join("state/clipboard/history.sqlite")), 0o600);
    }

    #[test]
    fn newest_first_and_duplicates_move_up_keeping_their_id() {
        let (_dir, mut store) = open();
        let a = store.record(&text("a"), 1).unwrap();
        let b = store.record(&text("b"), 2).unwrap();
        assert_eq!(previews(&store), ["b", "a"]);
        assert_eq!(store.record(&text("a"), 3).unwrap(), a);
        assert_eq!(previews(&store), ["a", "b"]);
        assert_eq!(store.len().unwrap(), 2);
        assert!(store.touch(b, 4).unwrap());
        assert_eq!(previews(&store), ["b", "a"]);
        assert!(!store.touch(999, 5).unwrap());
    }

    #[test]
    fn a_late_older_copy_does_not_jump_ahead() {
        let (_dir, mut store) = open();
        store.record(&text("new"), 20).unwrap();
        store.record(&text("old"), 10).unwrap();
        assert_eq!(previews(&store), ["new", "old"]);
    }

    #[test]
    fn a_duplicate_takes_the_parts_of_the_newer_copy() {
        let (_dir, mut store) = open();
        let id = store.record(&text("same"), 1).unwrap();
        let richer = build(vec![
            ("UTF8_STRING".to_owned(), b"same".to_vec()),
            ("text/html".to_owned(), b"<b>same</b>".to_vec()),
        ])
        .unwrap();
        assert_eq!(store.record(&richer, 2).unwrap(), id);
        let parts: Vec<String> = store.parts(id).unwrap().into_iter().map(|(m, _)| m).collect();
        assert_eq!(parts, ["text/plain;charset=utf-8", "text/html"]);
    }

    #[test]
    fn pins_stay_on_top_and_out_of_pruning() {
        let (_dir, mut store) = open();
        let first = store.record(&text("first"), 0).unwrap();
        assert!(store.toggle_pin(first).unwrap());
        for i in 1..=(MAX_ENTRIES as i64 + 5) {
            store.record(&text(&format!("e{i}")), i).unwrap();
        }
        let rows = store.list(0, 3).unwrap();
        assert_eq!(rows[0].preview, "first");
        assert!(rows[0].pinned);
        assert_eq!(rows[1].preview, format!("e{}", MAX_ENTRIES + 5));
        assert_eq!(store.len().unwrap(), MAX_ENTRIES + 1);
        assert!(previews(&store).contains(&"e6".to_owned()));
        assert!(!previews(&store).contains(&"e5".to_owned()));
        assert!(store.toggle_pin(first).unwrap());
        assert!(!store.list(0, 1).unwrap()[0].pinned);
        assert!(!store.toggle_pin(-3).unwrap());
    }

    #[test]
    fn pages_follow_each_other() {
        let (_dir, mut store) = open();
        for i in 0..10 {
            store.record(&text(&format!("e{i}")), i).unwrap();
        }
        let page: Vec<String> = store.list(3, 4).unwrap().into_iter().map(|r| r.preview).collect();
        assert_eq!(page, ["e6", "e5", "e4", "e3"]);
        assert!(store.list(10, 5).unwrap().is_empty());
    }

    #[test]
    fn big_entries_push_out_the_oldest() {
        let (_dir, mut store) = open();
        store.max_bytes = 3000;
        let chunk = 1001;
        let big = |byte: u8| build(vec![("image/png".to_owned(), vec![byte; chunk])]).unwrap();
        let small = store.record(&text("small"), 0).unwrap();
        store.toggle_pin(small).unwrap();
        for i in 1..=4u8 {
            store.record(&big(i), i64::from(i)).unwrap();
        }
        assert_eq!(store.len().unwrap(), 3, "two big entries and the pinned one fit");
        let alone = build(vec![("image/png".to_owned(), vec![9; 3001])]).unwrap();
        let id = store.record(&alone, 10).unwrap();
        assert_eq!(store.ids().unwrap()[0], id, "the newest stays even past the limit");
    }

    #[test]
    fn delete_and_wipe_remove_the_parts_too() {
        let (_dir, mut store) = open();
        let a = store.record(&text("a"), 1).unwrap();
        let b = store.record(&text("b"), 2).unwrap();
        assert!(store.delete(a).unwrap());
        assert!(!store.delete(a).unwrap());
        assert!(store.parts(a).unwrap().is_empty());
        assert_eq!(store.text(b).unwrap().as_deref(), Some("b"));
        store.wipe().unwrap();
        assert_eq!(store.len().unwrap(), 0);
        assert!(store.parts(b).unwrap().is_empty());
        let c = store.record(&text("c"), 3).unwrap();
        assert!(c > b, "ids are never given out twice");
    }

    #[test]
    fn deleted_text_leaves_no_trace_in_the_file() {
        let dir = tempfile::tempdir().unwrap();
        let path = dir.path().join("h.sqlite");
        let mut store = Store::open(&path).unwrap();
        let secret = "hunter2-secret-token-0123456789";
        let id = store.record(&text(secret), 1).unwrap();
        store.record(&text("kept"), 2).unwrap();
        store.delete(id).unwrap();
        drop(store);
        let bytes = std::fs::read(&path).unwrap();
        assert!(!bytes.windows(secret.len()).any(|w| w == secret.as_bytes()));
    }

    #[test]
    fn text_of_files_is_their_paths() {
        let (_dir, mut store) = open();
        let files = build(vec![(URI_LIST.to_owned(), b"file:///a%20b.txt\r\nfile:///c".to_vec())]).unwrap();
        let id = store.record(&files, 1).unwrap();
        assert_eq!(store.text(id).unwrap().as_deref(), Some("/a b.txt\n/c"));
        let image = build(vec![("image/png".to_owned(), b"png".to_vec())]).unwrap();
        let id = store.record(&image, 2).unwrap();
        assert_eq!(store.text(id).unwrap(), None);
        assert_eq!(store.image(id).unwrap(), Some(("image/png".to_owned(), b"png".to_vec())));
    }

    #[test]
    fn meta_values_persist() {
        let dir = tempfile::tempdir().unwrap();
        let path = dir.path().join("h.sqlite");
        Store::open(&path).unwrap().set_meta("k", "v").unwrap();
        assert_eq!(Store::open(&path).unwrap().meta("k").unwrap().as_deref(), Some("v"));
    }
}
