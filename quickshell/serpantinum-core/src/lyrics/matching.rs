//! How a search result is matched to the playing track: titles and artists cleaned of video-site
//! and release tags, scored with the duration, and kept only above a minimum score.

use std::sync::LazyLock;

use regex::Regex;
use serde_json::Value as Json;

use super::parse::js_trim;

const MIN_ACCEPT_SCORE: f64 = 55.0;
const OTHER_VERSION_PENALTY: f64 = 30.0;

/// What is playing, as searched for
#[derive(Debug, Clone, Default, PartialEq)]
pub struct Track {
    pub title: String,
    pub artist: String,
    pub album: String,
    pub raw_title: String,
    pub raw_artist: String,
    pub duration: f64,
}

impl Track {
    pub fn new(title: &str, artist: &str, album: &str, length: f64) -> Track {
        let clean_title = clean(title);
        Track {
            title: if clean_title.is_empty() { title.to_string() } else { clean_title },
            artist: clean(artist),
            album: clean(album),
            raw_title: title.to_string(),
            raw_artist: artist.to_string(),
            duration: duration_from_mpris(length),
        }
    }
}

fn re(pattern: &str) -> Regex {
    Regex::new(pattern).unwrap()
}

static EXTENSION: LazyLock<Regex> = LazyLock::new(|| re(r"(?i)\.(?:mp3|flac|wav|m4a|ogg|aac|wma|opus)$"));
static RELEASE_TAG: LazyLock<Regex> = LazyLock::new(|| {
    re(
        r"(?i)\s*[\(\[\{](?:feat\.?|ft\.?|with|official|video|audio|lyrics?|(?:[0-9]{4}\s+)?remaster(?:ed)?|deluxe|version|live|radio\s*edit|explicit|clean|bonus|mono|stereo)[^)\]\}]*[)\]\}]",
    )
});
static VIDEO_SUFFIX: LazyLock<Regex> =
    LazyLock::new(|| re(r"(?i)\s*[-–—|/]\s*(?:official(?:\s+music)?\s+video|lyrics?\s+video|audio|visualizer|mv)\s*$"));
static REMASTER_SUFFIX: LazyLock<Regex> =
    LazyLock::new(|| re(r"(?i)\s+[-–—]\s+(?:[0-9]{4}\s+)?remaster(?:ed)?(?:\s+[0-9]{4})?(?:\s+version)?\s*$"));
static TRAILING_SEPARATOR: LazyLock<Regex> = LazyLock::new(|| re(r"\s*[-–—|/]\s*$"));
static BAND_PREFIX: LazyLock<Regex> = LazyLock::new(|| re(r"(?i)^(?:группа|виа|the\s+band)\s+"));
static MANY_SPACES: LazyLock<Regex> = LazyLock::new(|| re(r"\s{2,}"));
static SPACES: LazyLock<Regex> = LazyLock::new(|| re(r"\s+"));
static DASH: LazyLock<Regex> = LazyLock::new(|| re(r"\s*[-–—]\s*"));

/// A title or artist without file extensions, release tags and video-site suffixes
pub fn clean(s: &str) -> String {
    let s = EXTENSION.replace(s, "");
    let s: String = s
        .chars()
        .map(|c| if "\u{2018}\u{2019}\u{201A}\u{201B}\u{2032}\u{2035}".contains(c) { '\'' } else { c })
        .collect();
    let s = RELEASE_TAG.replace_all(&s, "");
    let s = VIDEO_SUFFIX.replace_all(&s, "");
    let s = REMASTER_SUFFIX.replace_all(&s, "");
    let s = TRAILING_SEPARATOR.replace_all(&s, "");
    let s = BAND_PREFIX.replace_all(&s, "");
    let s = MANY_SPACES.replace_all(&s, " ");
    js_trim(&s).to_string()
}

/// `Artist - Title` given as one title: both halves
fn split_compound(s: &str) -> Option<(String, String)> {
    let cleaned = clean(s);
    let parts: Vec<&str> = DASH.split(&cleaned).collect();
    if parts.len() >= 2 && !js_trim(parts[0]).is_empty() && !js_trim(parts[1]).is_empty() {
        Some((clean(parts[0]), clean(&parts[1..].join(" - "))))
    } else {
        None
    }
}

fn normalize(s: &str) -> String {
    let lower = clean(s).to_lowercase();
    let unquoted: String = lower
        .chars()
        .filter(|c| !"\u{2018}\u{2019}\u{201A}\u{201B}\u{2032}\u{2035}\u{201C}\u{201D}\"'".contains(*c))
        .collect();
    js_trim(&SPACES.replace_all(&unquoted, " ")).to_string()
}

/// The MPRIS length in seconds: microseconds from 1000000, milliseconds above 1000, else seconds
pub fn duration_from_mpris(length: f64) -> f64 {
    if !length.is_finite() || length <= 0.0 {
        0.0
    } else if length >= 1_000_000.0 {
        length / 1_000_000.0
    } else if length > 1000.0 {
        length / 1000.0
    } else {
        length
    }
}

static OTHER_VERSION: LazyLock<Regex> = LazyLock::new(|| {
    re(
        r"(?i)\b(?:live|en vivo|ao vivo|en directo|unplugged|acoustic|ac[uú]stic[oa]|remix(?:ed)?|mix|sped up|speed up|slowed|nightcore|karaoke|instrumental|off vocal)\b|现场|ライブ|カラオケ",
    )
});

/// A live, remixed or other take of the song that what is playing does not name: its lyrics are
/// timed for another recording, so the studio one is preferred
fn other_version(title: &str, album: &str, track: &Track) -> bool {
    let playing = format!("{} {}", track.raw_title, track.album).to_lowercase();
    OTHER_VERSION
        .find_iter(&format!("{title} {album}"))
        .any(|m| !OTHER_VERSION.find_iter(&playing).any(|p| p.as_str() == m.as_str().to_lowercase()))
}

fn score_direct(title: &str, artist: &str, want_title: &str, want_artist: &str) -> f64 {
    let (t, a, want_t, want_a) = (normalize(title), normalize(artist), normalize(want_title), normalize(want_artist));
    let partial = |x: &str, y: &str| !x.is_empty() && !y.is_empty() && (x.contains(y) || y.contains(x));
    let title_score = if !t.is_empty() && t == want_t {
        40.0
    } else if partial(&t, &want_t) {
        18.0
    } else {
        0.0
    };
    let artist_score = if !a.is_empty() && a == want_a {
        35.0
    } else if partial(&a, &want_a) {
        18.0
    } else {
        0.0
    };
    if (!want_a.is_empty() && artist_score < 18.0) || (!want_t.is_empty() && title_score < 18.0) {
        return -100.0;
    }
    title_score + artist_score
}

fn score_title_artist(title: &str, artist: &str, want_title: &str, want_artist: &str) -> f64 {
    let direct = score_direct(title, artist, want_title, want_artist);
    match split_compound(want_title) {
        Some((first, second)) => {
            direct.max(score_direct(title, artist, &second, &first)).max(score_direct(title, artist, &first, &second))
        }
        None => direct,
    }
}

fn score_duration(candidate: f64, target: f64) -> f64 {
    if !(candidate > 0.0 && target > 0.0) {
        return 0.0;
    }
    let diff = (candidate - target).abs();
    if diff <= 1.5 {
        28.0
    } else if diff <= 3.0 {
        18.0
    } else if diff <= 6.0 {
        8.0
    } else if diff > 15.0 {
        -40.0
    } else {
        -diff.min(24.0)
    }
}

pub fn truthy(value: Option<&Json>) -> bool {
    match value {
        None | Some(Json::Null) => false,
        Some(Json::Bool(b)) => *b,
        Some(Json::Number(n)) => n.as_f64().is_some_and(|f| f != 0.0 && !f.is_nan()),
        Some(Json::String(s)) => !s.is_empty(),
        Some(_) => true,
    }
}

/// The first of `keys` that is set, as text, or ""
pub fn str_or<'a>(item: &'a Json, keys: &[&str]) -> &'a str {
    keys.iter().map(|k| item.get(*k)).find(|v| truthy(*v)).flatten().and_then(Json::as_str).unwrap_or("")
}

/// `Number(x || 0)`
pub fn num_or_zero(value: Option<&Json>) -> f64 {
    if !truthy(value) {
        return 0.0;
    }
    match value {
        Some(Json::Number(n)) => n.as_f64().unwrap_or(f64::NAN),
        Some(Json::String(s)) => {
            let t = js_trim(s);
            if t.is_empty() { 0.0 } else { t.parse().unwrap_or(f64::NAN) }
        }
        Some(Json::Bool(true)) => 1.0,
        _ => f64::NAN,
    }
}

fn has_text(value: Option<&Json>) -> bool {
    match value {
        Some(Json::String(s)) => !js_trim(s).is_empty(),
        other => truthy(other),
    }
}

fn score_lrclib(item: &Json, track: &Track) -> f64 {
    if truthy(item.get("instrumental")) {
        return -50.0;
    }
    let mut score = score_title_artist(
        str_or(item, &["trackName", "name"]),
        str_or(item, &["artistName"]),
        &track.title,
        &track.artist,
    );
    if score < 0.0 {
        return score;
    }
    let album = normalize(str_or(item, &["albumName"]));
    let want_album = normalize(&track.album);
    if !album.is_empty() && album == want_album {
        score += 12.0;
    }
    score += score_duration(num_or_zero(item.get("duration")), track.duration);
    if has_text(item.get("syncedLyrics")) {
        score += 20.0;
    } else if has_text(item.get("plainLyrics")) {
        score += 2.0;
    }
    if truthy(item.get("hasWordSync")) {
        score += 8.0;
    }
    if other_version(str_or(item, &["trackName", "name"]), str_or(item, &["albumName"]), track) {
        score -= OTHER_VERSION_PENALTY;
    }
    score
}

/// The LRCLIB search result that fits the track best, if it fits well enough
pub fn best_lrclib<'a>(list: &'a Json, track: &Track) -> Option<&'a Json> {
    let items = list.as_array()?;
    let mut best = None;
    let mut best_score = -999.0;
    for item in items {
        if !truthy(Some(item)) {
            continue;
        }
        let score = score_lrclib(item, track);
        if score > best_score {
            best_score = score;
            best = Some(item);
        }
    }
    best.filter(|_| best_score >= MIN_ACCEPT_SCORE)
}

/// The NetEase song that fits the track best, if it fits well enough
pub fn best_netease<'a>(songs: &'a [Json], track: &Track) -> Option<&'a Json> {
    let mut best = None;
    let mut best_score = -999.0;
    for song in songs {
        let first_artist = |key: &str| song.get(key).and_then(Json::as_array).and_then(|a| a.first()).cloned();
        let artist = first_artist("ar").or_else(|| first_artist("artists"));
        let artist = artist.as_ref().map_or("", |a| str_or(a, &["name"]));
        let mut score = score_title_artist(str_or(song, &["name"]), artist, &track.title, &track.artist);
        if score < 0.0 {
            continue;
        }
        let ms = if truthy(song.get("dt")) { song.get("dt") } else { song.get("duration") };
        score += score_duration(num_or_zero(ms) / 1000.0, track.duration);
        let album = song.get("al").or_else(|| song.get("album")).map_or("", |a| str_or(a, &["name"]));
        if other_version(str_or(song, &["name"]), album, track) {
            score -= OTHER_VERSION_PENALTY;
        }
        if score > best_score {
            best_score = score;
            best = Some(song);
        }
    }
    best.filter(|_| best_score >= MIN_ACCEPT_SCORE)
}

/// The LRCLIB searches to try in order, without repeats
pub fn lrclib_queries(track: &Track) -> Vec<String> {
    let mut queries = vec![
        format!("{} {}", track.artist, track.title),
        format!("{} {}", track.title, track.artist),
        track.title.clone(),
    ];
    if let Some((first, second)) = split_compound(&track.title) {
        queries.push(format!("{first} {second}"));
        queries.push(format!("{second} {first}"));
        queries.push(second);
        queries.push(first);
    }
    queries.push(format!("{} {}", track.raw_artist, track.raw_title));
    queries.push(track.raw_title.clone());
    let mut unique: Vec<String> = Vec::new();
    for query in queries {
        let query = js_trim(&query).to_string();
        if !query.is_empty() && !unique.contains(&query) {
            unique.push(query);
        }
    }
    unique
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;

    fn track(title: &str, artist: &str, length: f64) -> Track {
        Track::new(title, artist, "", length)
    }

    #[test]
    fn cleans_release_tags_suffixes_and_prefixes() {
        assert_eq!(clean("Song (feat. Someone) [Remastered 2011]"), "Song");
        assert_eq!(clean("Song - Official Music Video"), "Song");
        assert_eq!(clean("track.FLAC"), "track");
        assert_eq!(clean("Группа Кино"), "Кино");
        assert_eq!(clean("It\u{2019}s  here -"), "It's here");
        assert_eq!(clean("Song (Acoustic)"), "Song (Acoustic)");
        assert_eq!(clean("Song (2013 Remaster)"), "Song");
        assert_eq!(clean("Song - 2011 Remaster"), "Song");
        assert_eq!(clean("Song - Remastered 2009"), "Song");
        assert_eq!(clean("Band - Song"), "Band - Song");
    }

    #[test]
    fn mpris_lengths_in_any_unit() {
        assert_eq!(duration_from_mpris(213_000_000.0), 213.0);
        assert_eq!(duration_from_mpris(213_000.0), 213.0);
        assert_eq!(duration_from_mpris(213.0), 213.0);
        assert_eq!(duration_from_mpris(f64::NAN), 0.0);
    }

    #[test]
    fn rejects_the_wrong_artist_and_scores_partial_titles() {
        assert_eq!(score_direct("Song", "Other", "Song", "Band"), -100.0);
        assert_eq!(score_direct("Song", "Band", "Song", "Band"), 75.0);
        assert_eq!(score_direct("Song Extended", "Band", "Song", "Band"), 53.0);
        assert_eq!(score_direct("Song", "", "Song", ""), 40.0);
    }

    #[test]
    fn compound_titles_score_both_ways() {
        assert_eq!(score_title_artist("Song", "Band", "Band - Song", ""), 75.0);
        assert_eq!(split_compound("A - B - C"), Some(("A".into(), "B - C".into())));
        assert_eq!(split_compound("Plain"), None);
    }

    #[test]
    fn duration_scores() {
        assert_eq!(score_duration(200.0, 201.0), 28.0);
        assert_eq!(score_duration(200.0, 210.0), -10.0);
        assert_eq!(score_duration(200.0, 230.0), -40.0);
        assert_eq!(score_duration(0.0, 230.0), 0.0);
    }

    #[test]
    fn picks_the_best_lrclib_result_above_the_minimum() {
        let t = track("Song", "Band", 200.0);
        let list = json!([
            {"trackName": "Song", "artistName": "Band", "duration": 260, "syncedLyrics": "[00:01.00]a"},
            {"trackName": "Song", "artistName": "Band", "duration": 200.4, "syncedLyrics": "[00:01.00]b"},
            {"trackName": "Song", "artistName": "Band", "instrumental": true},
        ]);
        assert_eq!(best_lrclib(&list, &t).unwrap()["duration"], json!(200.4));
        let weak = json!([{"trackName": "Song", "artistName": "Band", "duration": 400}]);
        assert!(best_lrclib(&weak, &t).is_none());
        assert!(best_lrclib(&json!({}), &t).is_none());
    }

    #[test]
    fn picks_netease_songs_by_title_artist_and_length() {
        let t = track("Song", "Band", 200.0);
        let songs = [
            json!({"id": 1, "name": "Song", "ar": [{"name": "Other"}], "dt": 200000}),
            json!({"id": 2, "name": "Song", "artists": [{"name": "Band"}], "duration": 201000}),
        ];
        assert_eq!(best_netease(&songs, &t).unwrap()["id"], json!(2));
    }

    #[test]
    fn studio_takes_win_over_live_and_remixed_ones_unless_those_play() {
        let studio = track("Song", "Band", 0.0);
        assert!(other_version("Song (Live)", "", &studio));
        assert!(other_version("Song", "Live at Wembley", &studio));
        assert!(other_version("Song - Club Remix", "", &studio));
        assert!(other_version("Song (现场)", "", &studio));
        assert!(!other_version("Song", "Debut", &studio));
        assert!(!other_version("Alive", "", &studio));
        assert!(!other_version("Song (Live)", "", &track("Song (Live)", "Band", 0.0)));
        assert!(!other_version("Song", "Live Through This", &Track::new("Song", "Band", "Live Through This", 0.0)));
        assert!(other_version("Song (Remix)", "", &track("Song (Live)", "Band", 0.0)));

        let list = json!([
            {"trackName": "Song (Live)", "artistName": "Band", "syncedLyrics": "[00:01.00]a"},
            {"trackName": "Song", "artistName": "Band", "syncedLyrics": "[00:01.00]b"},
        ]);
        assert_eq!(best_lrclib(&list, &studio).unwrap()["trackName"], json!("Song"));
        let only_live = json!([{"trackName": "Song (Live)", "artistName": "Band", "syncedLyrics": "[00:01.00]a"}]);
        assert!(best_lrclib(&only_live, &studio).is_some());
        let songs = [
            json!({"id": 1, "name": "Song", "ar": [{"name": "Band"}], "al": {"name": "Live in Tokyo"}}),
            json!({"id": 2, "name": "Song", "artists": [{"name": "Band"}], "album": {"name": "Song"}}),
        ];
        assert_eq!(best_netease(&songs, &studio).unwrap()["id"], json!(2));
        let songs = [
            json!({"id": 1, "name": "Song (2013 Remaster)", "ar": [{"name": "Band"}], "al": {"name": "Studio Albums"}}),
            json!({"id": 2, "name": "Song (Live on TV, 1994)", "ar": [{"name": "Band"}], "al": {"name": "Hell"}}),
        ];
        assert_eq!(best_netease(&songs, &studio).unwrap()["id"], json!(1));
    }

    #[test]
    fn queries_cover_compound_and_raw_titles_once_each() {
        let t = Track::new("Band - Song (Official Video)", "", "", 0.0);
        assert_eq!(t.title, "Band - Song");
        assert_eq!(
            lrclib_queries(&t),
            ["Band - Song", "Band Song", "Song Band", "Song", "Band", "Band - Song (Official Video)"]
        );
    }
}
