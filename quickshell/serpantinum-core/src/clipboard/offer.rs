//! What to read of an offered selection, how to keep it, and what to offer when it is copied back.

use sha2::{Digest, Sha256};

/// Offered by every selection core serves, so it never records its own copies
pub const MARKER: &str = "application/x-serpantinum-core-history";
/// Password managers offer this type with their secrets
const SENSITIVE: &str = "x-kde-passwordManagerHint";
/// The type stored text is kept under
pub const TEXT: &str = "text/plain;charset=utf-8";
/// Text types in the order they are preferred
const TEXT_TYPES: &[&str] =
    &["text/plain;charset=utf-8", "text/plain;charset=UTF-8", "UTF8_STRING", "text/plain", "STRING", "TEXT"];
/// Types that carry no text of their own in another encoding
const LATIN1_TYPES: &[&str] = &["STRING", "TEXT"];
/// Text copied back is offered as all of these
const TEXT_ALIASES: &[&str] = &["text/plain;charset=utf-8", "text/plain", "UTF8_STRING", "STRING", "TEXT"];
pub const URI_LIST: &str = "text/uri-list";
/// How file managers mark copied or cut files
const FILE_TYPES: &[&str] = &["x-special/gnome-copied-files", "application/x-kde-cutselection"];
const HTML: &str = "text/html";
const IMAGE_TYPES: &[&str] = &["image/png", "image/jpeg", "image/webp", "image/gif", "image/bmp", "image/tiff"];
const PREVIEW_CHARS: usize = 100;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Kind {
    Text,
    Files,
    Image,
}

impl Kind {
    pub fn name(self) -> &'static str {
        match self {
            Kind::Text => "text",
            Kind::Files => "files",
            Kind::Image => "image",
        }
    }

    pub fn from_name(name: &str) -> Kind {
        match name {
            "files" => Kind::Files,
            "image" => Kind::Image,
            _ => Kind::Text,
        }
    }
}

/// An entry ready to be stored: its parts by type, and the hash that finds its duplicates
#[derive(Debug, Clone, PartialEq)]
pub struct Entry {
    pub kind: Kind,
    pub hash: Vec<u8>,
    pub preview: String,
    pub parts: Vec<(String, Vec<u8>)>,
}

impl Entry {
    pub fn size(&self) -> usize {
        self.parts.iter().map(|(_, data)| data.len()).sum()
    }
}

fn is_image(mime: &str) -> bool {
    mime.starts_with("image/")
}

/// The types worth reading of a selection offered as `mimes`, or `None` when it must not be
/// recorded: a password manager's secret, a copy core made itself, or nothing it can keep
pub fn wanted(mimes: &[String]) -> Option<Vec<String>> {
    let offered = |name: &str| mimes.iter().any(|m| m == name);
    if offered(MARKER) || offered(SENSITIVE) {
        return None;
    }
    let mut wanted: Vec<String> = Vec::new();
    if let Some(text) = TEXT_TYPES.iter().find(|t| offered(t)) {
        wanted.push((*text).to_owned());
    }
    for name in [URI_LIST].iter().chain(FILE_TYPES).chain([HTML].iter()) {
        if offered(name) {
            wanted.push((*name).to_owned());
        }
    }
    let image = IMAGE_TYPES
        .iter()
        .find(|t| offered(t))
        .map(|t| (*t).to_owned())
        .or_else(|| mimes.iter().find(|m| is_image(m) && *m != "image/svg+xml").cloned())
        .or_else(|| offered("image/svg+xml").then(|| "image/svg+xml".to_owned()));
    wanted.extend(image);
    wanted.iter().any(|m| !FILE_TYPES.contains(&m.as_str())).then_some(wanted)
}

/// Text as UTF-8: as it is when valid, else read as Latin-1, as X11's `STRING` is
fn utf8(mime: &str, mut data: Vec<u8>) -> Vec<u8> {
    while data.last() == Some(&0) {
        data.pop();
    }
    match String::from_utf8(data) {
        Ok(text) => text.into_bytes(),
        Err(error) if LATIN1_TYPES.contains(&mime) || mime == "text/plain" => {
            error.into_bytes().iter().map(|&b| b as char).collect::<String>().into_bytes()
        }
        Err(error) => String::from_utf8_lossy(error.as_bytes()).into_owned().into_bytes(),
    }
}

/// The URIs of a `text/uri-list`, without its comments
pub fn uris(list: &[u8]) -> Vec<String> {
    String::from_utf8_lossy(list)
        .lines()
        .map(str::trim)
        .filter(|l| !l.is_empty() && !l.starts_with('#'))
        .map(str::to_owned)
        .collect()
}

/// How a list of URIs reads: local files as paths, the rest as they are
pub fn uri_text(list: &[u8]) -> String {
    uris(list).iter().map(|uri| super::file_url_path(uri).unwrap_or_else(|| uri.clone())).collect::<Vec<_>>().join("\n")
}

/// The text cliphist would preview: trimmed, blanks collapsed, at most 100 characters
pub fn preview(text: &str) -> String {
    let collapsed = text.split_whitespace().collect::<Vec<_>>().join(" ");
    match collapsed.char_indices().nth(PREVIEW_CHARS) {
        Some((end, _)) => format!("{}…", &collapsed[..end]),
        None => collapsed,
    }
}

fn hash(kind: Kind, payload: &[u8]) -> Vec<u8> {
    let mut digest = Sha256::new();
    digest.update(kind.name().as_bytes());
    digest.update([0]);
    digest.update(payload);
    digest.finalize().to_vec()
}

/// The entry made of what was read, or `None` when nothing in it is worth keeping
pub fn build(parts: Vec<(String, Vec<u8>)>) -> Option<Entry> {
    let mut kept: Vec<(String, Vec<u8>)> = Vec::new();
    for (mime, data) in parts {
        if data.is_empty() {
            continue;
        }
        if TEXT_TYPES.contains(&mime.as_str()) {
            let text = utf8(&mime, data);
            if !kept.iter().any(|(m, _)| m == TEXT) {
                kept.push((TEXT.to_owned(), text));
            }
        } else {
            kept.push((mime, data));
        }
    }
    let part = |name: &str| kept.iter().find(|(m, _)| m == name).map(|(_, d)| d.as_slice());
    let text = part(TEXT).filter(|t| !t.trim_ascii().is_empty());
    let files = part(URI_LIST).filter(|l| !uris(l).is_empty());
    let image = kept.iter().find(|(m, _)| is_image(m)).map(|(_, d)| d.as_slice());

    let (kind, payload, shown) = if let Some(list) = files {
        let shown = text.map(|t| String::from_utf8_lossy(t).into_owned()).unwrap_or_else(|| uri_text(list));
        (Kind::Files, uris(list).join("\n").into_bytes(), shown)
    } else if let Some(text) = text {
        (Kind::Text, text.to_vec(), String::from_utf8_lossy(text).into_owned())
    } else if let Some(image) = image {
        (Kind::Image, image.to_vec(), String::new())
    } else {
        let html = part(HTML).filter(|h| !h.trim_ascii().is_empty())?;
        (Kind::Text, html.to_vec(), String::from_utf8_lossy(html).into_owned())
    };
    let has_text = text.is_some();
    if kind == Kind::Text && !has_text {
        kept.retain(|(m, _)| m != TEXT);
        kept.push((TEXT.to_owned(), payload.clone()));
    }
    let preview = match kind {
        Kind::Image => String::new(),
        _ => preview(&shown),
    };
    Some(Entry { kind, hash: hash(kind, &payload), preview, parts: kept })
}

/// The types an entry is offered as when copied back, each with the stored type it is served from
pub fn offers(parts: &[String]) -> Vec<(String, String)> {
    let mut offers: Vec<(String, String)> = Vec::new();
    for mime in parts {
        let names: Vec<&str> = if mime == TEXT { TEXT_ALIASES.to_vec() } else { vec![mime.as_str()] };
        for name in names {
            if !offers.iter().any(|(offered, _)| offered == name) {
                offers.push((name.to_owned(), mime.clone()));
            }
        }
    }
    offers
}

/// The extension an image is cached under
pub fn extension(mime: &str) -> &str {
    match mime {
        "image/jpeg" => "jpg",
        "image/svg+xml" => "svg",
        "image/x-icon" | "image/vnd.microsoft.icon" => "ico",
        other => other.strip_prefix("image/").filter(|e| e.chars().all(|c| c.is_ascii_alphanumeric())).unwrap_or("img"),
    }
}

/// The type of an image by its first bytes
pub fn sniff_image(data: &[u8]) -> Option<&'static str> {
    let starts = |magic: &[u8]| data.starts_with(magic);
    if starts(b"\x89PNG\r\n\x1a\n") {
        Some("image/png")
    } else if starts(b"\xff\xd8\xff") {
        Some("image/jpeg")
    } else if starts(b"GIF87a") || starts(b"GIF89a") {
        Some("image/gif")
    } else if data.len() >= 12 && &data[..4] == b"RIFF" && &data[8..12] == b"WEBP" {
        Some("image/webp")
    } else if starts(b"BM") && data.len() > 26 {
        Some("image/bmp")
    } else if starts(b"II*\0") || starts(b"MM\0*") {
        Some("image/tiff")
    } else {
        None
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn names(list: &[&str]) -> Vec<String> {
        list.iter().map(|s| (*s).to_owned()).collect()
    }

    fn part(mime: &str, data: &[u8]) -> (String, Vec<u8>) {
        (mime.to_owned(), data.to_vec())
    }

    #[test]
    fn secrets_and_own_copies_are_not_read() {
        assert_eq!(wanted(&names(&["text/plain", "x-kde-passwordManagerHint"])), None);
        assert_eq!(wanted(&names(&[TEXT, MARKER])), None);
        assert_eq!(wanted(&names(&["SAVE_TARGETS", "application/x-qt-image"])), None);
        assert_eq!(wanted(&[]), None);
    }

    #[test]
    fn one_text_type_is_read_in_order_of_preference() {
        let offered = names(&["TEXT", "STRING", "text/plain", "UTF8_STRING", "text/plain;charset=utf-8"]);
        assert_eq!(wanted(&offered), Some(names(&["text/plain;charset=utf-8"])));
        assert_eq!(wanted(&names(&["STRING", "UTF8_STRING"])), Some(names(&["UTF8_STRING"])));
    }

    #[test]
    fn a_file_manager_copy_reads_the_list_and_its_markers() {
        let nautilus = names(&[
            "x-special/gnome-copied-files",
            "application/vnd.portal.files",
            "text/uri-list",
            "text/plain;charset=utf-8",
        ]);
        assert_eq!(
            wanted(&nautilus),
            Some(names(&["text/plain;charset=utf-8", "text/uri-list", "x-special/gnome-copied-files"]))
        );
        let dolphin = names(&["text/uri-list", "application/x-kde-cutselection", "text/plain"]);
        assert_eq!(wanted(&dolphin), Some(names(&["text/plain", "text/uri-list", "application/x-kde-cutselection"])));
    }

    #[test]
    fn one_image_is_read_preferring_png() {
        let browser = names(&["text/html", "image/jpeg", "image/png", "image/bmp"]);
        assert_eq!(wanted(&browser), Some(names(&["text/html", "image/png"])));
        assert_eq!(wanted(&names(&["image/avif"])), Some(names(&["image/avif"])));
        assert_eq!(wanted(&names(&["image/svg+xml", "image/x-foo"])), Some(names(&["image/x-foo"])));
        assert_eq!(wanted(&names(&["image/svg+xml"])), Some(names(&["image/svg+xml"])));
    }

    #[test]
    fn markers_alone_are_not_worth_reading() {
        assert_eq!(wanted(&names(&["application/x-kde-cutselection"])), None);
        assert_eq!(wanted(&names(&["text/html"])), Some(names(&["text/html"])));
    }

    #[test]
    fn text_is_kept_as_utf8() {
        let entry = build(vec![part("STRING", b"caf\xe9\0")]).unwrap();
        assert_eq!(entry.kind, Kind::Text);
        assert_eq!(entry.parts, vec![part(TEXT, "café".as_bytes())]);
        let entry = build(vec![part("UTF8_STRING", "héllo".as_bytes())]).unwrap();
        assert_eq!(entry.parts, vec![part(TEXT, "héllo".as_bytes())]);
        assert_eq!(entry.preview, "héllo");
    }

    #[test]
    fn blank_text_is_not_kept() {
        assert_eq!(build(vec![part(TEXT, b" \n\t ")]), None);
        assert_eq!(build(vec![part(TEXT, b"")]), None);
        assert_eq!(build(vec![]), None);
    }

    #[test]
    fn files_show_their_text_or_their_paths() {
        let list = b"# copied\r\nfile:///home/me/My%20Doc.txt\r\nfile:///tmp/b.png\r\n";
        let entry =
            build(vec![part(URI_LIST, list), part("x-special/gnome-copied-files", b"copy\nfile:///x")]).unwrap();
        assert_eq!(entry.kind, Kind::Files);
        assert_eq!(entry.preview, "/home/me/My Doc.txt /tmp/b.png");
        assert_eq!(entry.parts.len(), 2);
        let with_text = build(vec![part(TEXT, b"My Doc.txt"), part(URI_LIST, list)]).unwrap();
        assert_eq!(with_text.preview, "My Doc.txt");
        assert_eq!(with_text.hash, entry.hash, "the same files are the same entry");
    }

    #[test]
    fn text_wins_over_an_image_rendering_of_it() {
        let entry = build(vec![part(TEXT, b"cell"), part("image/png", b"\x89PNG..")]).unwrap();
        assert_eq!(entry.kind, Kind::Text);
        assert_eq!(entry.parts.len(), 2);
        let image = build(vec![part(HTML, b"<img src=x>"), part("image/png", b"\x89PNG..")]).unwrap();
        assert_eq!(image.kind, Kind::Image);
        assert_eq!(image.preview, "");
    }

    #[test]
    fn html_alone_is_kept_as_text_too() {
        let entry = build(vec![part(HTML, b"<b>hi</b>")]).unwrap();
        assert_eq!(entry.kind, Kind::Text);
        assert_eq!(entry.parts, vec![part(HTML, b"<b>hi</b>"), part(TEXT, b"<b>hi</b>")]);
    }

    #[test]
    fn blank_text_beside_html_is_replaced_by_it() {
        let entry = build(vec![part(TEXT, b"  "), part(HTML, b"<i>x</i>")]).unwrap();
        assert_eq!(entry.parts, vec![part(HTML, b"<i>x</i>"), part(TEXT, b"<i>x</i>")]);
    }

    #[test]
    fn duplicates_share_a_hash_and_kinds_do_not() {
        let a = build(vec![part(TEXT, b"same")]).unwrap();
        let b = build(vec![part("UTF8_STRING", b"same"), part(HTML, b"<p>same</p>")]).unwrap();
        assert_eq!(a.hash, b.hash);
        let image = build(vec![part("image/png", b"same")]).unwrap();
        assert_ne!(a.hash, image.hash);
    }

    #[test]
    fn previews_collapse_blanks_and_cut_at_a_hundred_characters() {
        assert_eq!(preview("  a \n\n b\tc  "), "a b c");
        let long = "é".repeat(150);
        assert_eq!(preview(&long), format!("{}…", "é".repeat(100)));
        assert_eq!(preview(&"x".repeat(100)), "x".repeat(100));
    }

    #[test]
    fn text_is_offered_under_every_text_name() {
        let offers = offers(&names(&[TEXT, URI_LIST, TEXT]));
        let offered: Vec<&str> = offers.iter().map(|(name, _)| name.as_str()).collect();
        assert_eq!(offered, ["text/plain;charset=utf-8", "text/plain", "UTF8_STRING", "STRING", "TEXT", URI_LIST]);
        assert!(offers.iter().all(|(name, from)| name == from || from == TEXT));
    }

    #[test]
    fn images_are_recognised_and_named() {
        assert_eq!(sniff_image(b"\x89PNG\r\n\x1a\n...."), Some("image/png"));
        assert_eq!(sniff_image(b"\xff\xd8\xff\xe0"), Some("image/jpeg"));
        assert_eq!(sniff_image(b"RIFF\0\0\0\0WEBPVP8 "), Some("image/webp"));
        assert_eq!(sniff_image(b"hello"), None);
        assert_eq!(extension("image/jpeg"), "jpg");
        assert_eq!(extension("image/png"), "png");
        assert_eq!(extension("image/../x"), "img");
    }
}
