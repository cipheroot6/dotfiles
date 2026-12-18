//! Synced lyrics for the playing track from NetEase and LRCLIB, and from local lyrics files.
//!
//! Both sources are searched at once. Word-timed lyrics from either, or line-timed lyrics from
//! LRCLIB, are the answer as soon as they arrive; NetEase's line-timed lyrics are kept for when
//! nothing else is found. Each source keeps its connection open between its requests, as the shell's
//! own requests did, so a search pays for one TLS handshake per source.

mod matching;
mod parse;

use std::sync::{Arc, mpsc};
use std::thread;
use std::time::Duration;

use serde_json::Value as Json;
use ureq::Agent;
use ureq::tls::{RootCerts, TlsConfig, TlsProvider};

pub use matching::Track;
use matching::{best_lrclib, best_netease, lrclib_queries, num_or_zero, str_or, truthy};
use parse::{Line, parse_lrc, parse_word_level};

const NETEASE: &str = "https://music.163.com";
const NETEASE_HEADERS: &[(&str, &str)] = &[("Referer", "https://music.163.com"), ("User-Agent", "Mozilla/5.0")];
const LRCLIB: &str = "https://lrclib.net/api";
const LRCLIB_HEADERS: &[(&str, &str)] = &[("Lrclib-Client", "serpantinum-shell")];
const REQUEST_SECONDS: u64 = 15;

#[derive(Debug, PartialEq)]
pub enum Request {
    Find(Track),
    File(String),
}

/// `serpantinum-core lyrics ...`, read
pub fn parse(args: &[String]) -> Result<Request, String> {
    match args {
        [first, rest @ ..] if first == "find" => Ok(Request::Find(parse_find(rest)?)),
        [first, path] if first == "file" => Ok(Request::File(path.clone())),
        _ => Err("lyrics takes find [OPTIONS] or file PATH".into()),
    }
}

/// The lines as JSON, an empty array when there are none
pub fn run(request: &Request) -> Result<String, String> {
    let lines = match request {
        Request::Find(track) => find(track),
        Request::File(path) => {
            let bytes = std::fs::read(path).map_err(|e| format!("cannot read {path}: {e}"))?;
            parse::parse_file(&String::from_utf8_lossy(&bytes))
        }
    };
    Ok(parse::to_json(&lines).to_string())
}

fn parse_find(args: &[String]) -> Result<Track, String> {
    let (mut title, mut artist, mut album, mut length) = (String::new(), String::new(), String::new(), 0.0);
    let mut iter = args.iter();
    while let Some(arg) = iter.next() {
        let name = arg.strip_prefix("--").ok_or_else(|| format!("unexpected argument: {arg}"))?;
        let value = iter.next().ok_or_else(|| format!("--{name} needs a value"))?;
        match name {
            "title" => title = value.clone(),
            "artist" => artist = value.clone(),
            "album" => album = value.clone(),
            "length" => length = parse::js_trim(value).parse().unwrap_or(0.0),
            _ => return Err(format!("unknown option --{name}")),
        }
    }
    Ok(Track::new(&title, &artist, &album, length))
}

enum Event {
    Found(Vec<Line>),
    NetEaseDone(Option<Vec<Line>>),
    LrclibDone,
}

fn find(track: &Track) -> Vec<Line> {
    let (tx, rx) = mpsc::channel();
    let agent = agent();
    let (netease_track, netease_tx, netease_agent) = (track.clone(), tx.clone(), agent.clone());
    thread::spawn(move || netease(&netease_agent, &netease_track, &netease_tx));
    let lrclib_track = track.clone();
    thread::spawn(move || lrclib(&agent, &lrclib_track, &tx));
    let (mut netease_done, mut lrclib_done, mut fallback) = (false, false, None);
    for event in rx {
        match event {
            Event::Found(lines) => return lines,
            Event::NetEaseDone(lines) => {
                netease_done = true;
                fallback = lines;
            }
            Event::LrclibDone => lrclib_done = true,
        }
        if netease_done && lrclib_done {
            break;
        }
    }
    fallback.unwrap_or_default()
}

/// `encodeURIComponent`
fn encode(s: &str) -> String {
    let mut out = String::with_capacity(s.len());
    for b in s.bytes() {
        if b.is_ascii_alphanumeric() || b"-_.!~*'()".contains(&b) {
            out.push(b as char);
        } else {
            out.push_str(&format!("%{b:02X}"));
        }
    }
    out
}

/// HTTPS with Mozilla's roots, proxies from the environment, and connections kept for reuse
#[expect(deprecated, reason = "ring lacks post-quantum key exchange, which public lyrics do not need")]
fn agent() -> Agent {
    let tls = TlsConfig::builder()
        .provider(TlsProvider::Rustls)
        .root_certs(RootCerts::WebPki)
        .unversioned_rustls_crypto_provider(Arc::new(rustls::crypto::ring::default_provider()))
        .build();
    Agent::config_builder()
        .tls_config(tls)
        .timeout_global(Some(Duration::from_secs(REQUEST_SECONDS)))
        .http_status_as_error(false)
        .build()
        .into()
}

/// The JSON a GET answers with status 200, or None
fn get(agent: &Agent, url: &str, headers: &[(&str, &str)]) -> Option<Json> {
    let mut request = agent.get(url);
    for (name, value) in headers {
        request = request.header(*name, *value);
    }
    let mut response = request.call().ok()?;
    if response.status() != 200 {
        return None;
    }
    serde_json::from_slice(&response.body_mut().read_to_vec().ok()?).ok()
}

/// A JSON number or string as JavaScript prints it in a URL
fn id_text(value: &Json) -> String {
    match value {
        Json::String(s) => s.clone(),
        Json::Number(n) => match (n.as_u64(), n.as_i64()) {
            (Some(u), _) => u.to_string(),
            (_, Some(i)) => i.to_string(),
            _ => n.to_string(),
        },
        other => other.to_string(),
    }
}

fn netease_songs(response: &Json) -> &[Json] {
    response.get("result").and_then(|r| r.get("songs")).and_then(Json::as_array).map_or(&[], Vec::as_slice)
}

fn netease(agent: &Agent, track: &Track, tx: &mpsc::Sender<Event>) {
    let mut query = format!("{} {}", track.artist, track.title).trim().to_string();
    if query.is_empty() {
        query = track.title.clone();
    }
    let q = encode(&query);
    let searches = [
        format!("{NETEASE}/api/cloudsearch/pc?s={q}&type=1&limit=8&offset=0"),
        format!(
            "{NETEASE}/api/search/get/web?csrf_token=&hlpretag=&hlposttag=&s={q}&type=1&offset=0&total=true&limit=8"
        ),
    ];
    for url in searches {
        let Some(response) = get(agent, &url, NETEASE_HEADERS) else { continue };
        if let Some(id) =
            best_netease(netease_songs(&response), track).and_then(|s| s.get("id")).filter(|i| truthy(Some(i)))
        {
            let _ = tx.send(netease_lyric(agent, &id_text(id)));
            return;
        }
    }
    let _ = tx.send(Event::NetEaseDone(None));
}

fn netease_lyric(agent: &Agent, id: &str) -> Event {
    let url = format!("{NETEASE}/api/song/lyric?id={id}&lv=1&kv=1&tv=-1&yv=1");
    let Some(response) = get(agent, &url, NETEASE_HEADERS) else { return Event::NetEaseDone(None) };
    let lyric = |key: &str| response.get(key).and_then(|v| v.get("lyric")).filter(|v| truthy(Some(v)));
    let word_level = |key: &str| lyric(key).map_or(Ok(None), parse_word_level);
    let word = match word_level("yrc") {
        Ok(None) => word_level("klyric"),
        found => found,
    };
    match word {
        Ok(Some(lines)) => return Event::Found(lines),
        Err(()) => return Event::NetEaseDone(None),
        Ok(None) => {}
    }
    let lines = lyric("lrc").and_then(Json::as_str).map(parse_lrc).filter(|l| !l.is_empty());
    Event::NetEaseDone(lines)
}

fn lrclib(agent: &Agent, track: &Track, tx: &mpsc::Sender<Event>) {
    if !track.artist.is_empty() && !track.title.is_empty() {
        let mut url = format!("{LRCLIB}/get?track_name={}&artist_name={}", encode(&track.title), encode(&track.artist));
        if track.duration > 1.0 {
            url += &format!("&duration={}", track.duration.round());
        }
        if let Some(lines) = get(agent, &url, LRCLIB_HEADERS).and_then(|r| lrclib_lines(&r)) {
            let _ = tx.send(Event::Found(lines));
            return;
        }
    }
    for query in lrclib_queries(track) {
        let Some(list) = get(agent, &format!("{LRCLIB}/search?q={}", encode(&query)), LRCLIB_HEADERS) else { continue };
        let Some(best) = best_lrclib(&list, track) else { continue };
        if let Some(lines) = lrclib_lines(best) {
            let _ = tx.send(Event::Found(lines));
            return;
        }
        if !truthy(best.get("id")) {
            continue;
        }
        let record = get(agent, &lrclib_get_url(best, track), LRCLIB_HEADERS);
        if let Some(lines) = record.and_then(|r| lrclib_lines(&r)).or_else(|| lrclib_lines(best)) {
            let _ = tx.send(Event::Found(lines));
            return;
        }
    }
    let _ = tx.send(Event::LrclibDone);
}

/// The `get` request for a search result's own record
fn lrclib_get_url(best: &Json, track: &Track) -> String {
    let title = match str_or(best, &["trackName", "name"]) {
        "" => track.title.as_str(),
        t => t,
    };
    let artist = match str_or(best, &["artistName"]) {
        "" => track.artist.as_str(),
        a => a,
    };
    let mut url = format!("{LRCLIB}/get?track_name={}&artist_name={}", encode(title), encode(artist));
    let album = str_or(best, &["albumName"]);
    if !album.is_empty() {
        url += &format!("&album_name={}", encode(album));
    }
    if truthy(best.get("duration")) {
        url += &format!("&duration={}", num_or_zero(best.get("duration")).round());
    }
    url
}

/// The lyrics of an LRCLIB record: word-timed from its lyrics file or synced lyrics, else its
/// line-timed synced lyrics
fn lrclib_lines(record: &Json) -> Option<Vec<Line>> {
    if !truthy(Some(record)) {
        return None;
    }
    let file =
        ["lyricsfile", "lyricsFile", "lyrics_file"].iter().map(|k| record.get(*k)).find(|v| truthy(*v)).flatten();
    let synced = record.get("syncedLyrics");
    let word = match file.map(parse_word_level).unwrap_or(Ok(None)) {
        Ok(None) => synced.map(parse_word_level).unwrap_or(Ok(None)).unwrap_or(None),
        Ok(found) => found,
        Err(()) => None,
    };
    if word.is_some() {
        return word;
    }
    let text = synced.and_then(Json::as_str).filter(|s| !parse::js_trim(s).is_empty())?;
    Some(parse_lrc(text)).filter(|l| !l.is_empty())
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;

    fn args(list: &[&str]) -> Vec<String> {
        list.iter().map(|s| s.to_string()).collect()
    }

    #[test]
    fn encodes_like_encode_uri_component() {
        assert_eq!(encode("Hecha pa' mí & (you)"), "Hecha%20pa'%20m%C3%AD%20%26%20(you)");
        assert_eq!(encode("a/b?c=d#e"), "a%2Fb%3Fc%3Dd%23e");
    }

    #[test]
    fn reads_find_options() {
        let track = parse_find(&args(&["--title", "Song (Live)", "--artist", "Band", "--length", "213.4"])).unwrap();
        assert_eq!((track.title.as_str(), track.raw_title.as_str(), track.duration), ("Song", "Song (Live)", 213.4));
        assert!(parse_find(&args(&["--color", "red"])).is_err());
        assert!(parse_find(&args(&["--title"])).is_err());
        assert!(parse_find(&args(&["Song"])).is_err());
    }

    #[test]
    fn lrclib_records_prefer_word_timing_then_synced_lines() {
        let word = json!({"lyricsfile": "[00:01.00]<00:01.00>a", "syncedLyrics": "[00:02.00]b"});
        assert_eq!(lrclib_lines(&word).unwrap()[0].words.len(), 1);
        let lines = json!({"syncedLyrics": "[00:02.00]b"});
        assert_eq!(lrclib_lines(&lines).unwrap()[0].text, "b");
        assert!(lrclib_lines(&json!({"syncedLyrics": " ", "plainLyrics": "b"})).is_none());
        let broken = json!({"lyricsfile": [null], "syncedLyrics": "[00:02.00]<00:02.00>b"});
        assert_eq!(lrclib_lines(&broken).unwrap()[0].words.len(), 0);
    }

    #[test]
    fn record_url_falls_back_to_the_track() {
        let track = Track::new("Song", "Band", "", 0.0);
        let best = json!({"id": 3, "trackName": "Sóng", "albumName": "LP", "duration": 200.6});
        assert_eq!(
            lrclib_get_url(&best, &track),
            "https://lrclib.net/api/get?track_name=S%C3%B3ng&artist_name=Band&album_name=LP&duration=201"
        );
    }

    #[test]
    fn ids_print_as_integers() {
        assert_eq!(id_text(&json!(1234567890123u64)), "1234567890123");
        assert_eq!(id_text(&json!("42")), "42");
    }

    #[test]
    fn rejects_bad_commands_and_unreadable_files() {
        assert!(parse(&args(&["search"])).is_err());
        assert!(parse(&args(&["file"])).is_err());
        assert_eq!(parse(&args(&["file", "/a.lrc"])).unwrap(), Request::File("/a.lrc".into()));
        assert!(run(&Request::File("/nonexistent/lyrics.lrc".into())).is_err());
    }
}
