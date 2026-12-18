//! The lyrics formats the sources send, read into timed lines: NetEase's YRC and KRC word timing,
//! enhanced LRC with `<mm:ss.xx>` word tags, word-timed JSON, and plain LRC.

use std::sync::LazyLock;

use regex::Regex;
use serde_json::{Map, Value as Json, json};

#[derive(Debug, Clone, PartialEq)]
pub struct Word {
    pub time: f64,
    pub end: f64,
    pub text: String,
}

#[derive(Debug, Clone, PartialEq)]
pub struct Line {
    pub time: f64,
    pub text: String,
    pub words: Vec<Word>,
}

fn number(value: f64) -> Json {
    serde_json::Number::from_f64(value).map_or(Json::Null, Json::Number)
}

pub fn to_json(lines: &[Line]) -> Json {
    Json::Array(
        lines
            .iter()
            .map(|line| {
                let words: Vec<Json> = line
                    .words
                    .iter()
                    .map(|w| json!({"time": number(w.time), "endTime": number(w.end), "text": w.text}))
                    .collect();
                json!({"time": number(line.time), "text": line.text, "words": words})
            })
            .collect(),
    )
}

/// `String.prototype.trim`: Unicode white space and the byte order mark
pub fn js_trim(s: &str) -> &str {
    s.trim_matches(|c: char| c.is_whitespace() || c == '\u{feff}')
}

/// Lines by time in the order the shell's JavaScript sort gave them: Qt's V4 engine sorts arrays
/// with this quicksort, which moves lines that share a time, so bilingual lyrics keep the same line
/// as the current one
fn by_time(lines: &mut [Line]) {
    fn sort(v: &mut [Line], mut start: usize, mut end: usize) {
        let less = |a: &Line, b: &Line| a.time - b.time < 0.0;
        loop {
            let span = end - start;
            if span < 2 {
                return;
            }
            end -= 1;
            let (mut low, mut high, pivot) = (start, end - 1, start + span / 2);
            if less(&v[end], &v[start]) {
                v.swap(end, start);
            }
            if span == 2 {
                return;
            }
            if less(&v[pivot], &v[start]) {
                v.swap(pivot, start);
            }
            if less(&v[end], &v[pivot]) {
                v.swap(end, pivot);
            }
            if span == 3 {
                return;
            }
            v.swap(pivot, end);
            while low < high {
                while low < high && less(&v[low], &v[end]) {
                    low += 1;
                }
                while high > low && less(&v[end], &v[high]) {
                    high -= 1;
                }
                if low < high {
                    v.swap(low, high);
                    low += 1;
                    high -= 1;
                } else {
                    break;
                }
            }
            if less(&v[low], &v[end]) {
                low += 1;
            }
            v.swap(end, low);
            sort(v, start, low);
            start = low + 1;
            end += 1;
        }
    }
    let len = lines.len();
    sort(lines, 0, len);
}

fn float(text: &str) -> f64 {
    text.parse().unwrap_or(f64::NAN)
}

fn re(pattern: &str) -> Regex {
    Regex::new(pattern).unwrap()
}

static YRC_LINE: LazyLock<Regex> = LazyLock::new(|| re(r"^\[([0-9]+),([0-9]+)\]([^\r\u{2028}\u{2029}]*)$"));
static LRC_LINE: LazyLock<Regex> =
    LazyLock::new(|| re(r"^\[([0-9]{1,2}):([0-9]{1,2}(?:\.[0-9]{1,3})?)\]([^\r\u{2028}\u{2029}]*)$"));
static YRC_WORD: LazyLock<Regex> = LazyLock::new(|| re(r"\(([0-9]+),([0-9]+)(?:,[0-9]+)?\)([^\(\[\n\r]*)"));
static ALT_WORD: LazyLock<Regex> = LazyLock::new(|| re(r"<([0-9]+),([0-9]+)>([^<]*)"));
static YRC_TAG: LazyLock<Regex> = LazyLock::new(|| re(r"\([0-9]+,[0-9]+(?:,[0-9]+)?\)"));
static ALT_TAG: LazyLock<Regex> = LazyLock::new(|| re(r"<[0-9]+,[0-9]+>"));
static LINE_TIME: LazyLock<Regex> = LazyLock::new(|| re(r"^\[([0-9]{1,2}):([0-9]{1,2}(?:\.[0-9]{1,3})?)\]"));
static LRC_WORD: LazyLock<Regex> = LazyLock::new(|| re(r"<([0-9]{1,2}):([0-9]{1,2}(?:\.[0-9]{1,3})?)>\s*([^<]*)"));
static LRC_WORD_TAG: LazyLock<Regex> = LazyLock::new(|| re(r"<[0-9]{1,2}:[0-9]{1,2}(?:\.[0-9]{1,3})?>"));
static LRC_TIME: LazyLock<Regex> = LazyLock::new(|| re(r"\[([0-9]{1,2}):([0-9]{1,2}(?:\.[0-9]{1,3})?)\]"));
static SPACES: LazyLock<Regex> = LazyLock::new(|| re(r"\s+"));
static FLOAT_PREFIX: LazyLock<Regex> =
    LazyLock::new(|| re(r"^[+-]?(?:Infinity|(?:[0-9]+\.?[0-9]*|\.[0-9]+)(?:[eE][+-]?[0-9]+)?)"));

fn yrc_words(pattern: &Regex, content: &str, line_time: f64) -> Vec<Word> {
    let mut words = Vec::new();
    for m in pattern.captures_iter(content) {
        let raw_start = float(&m[1]) / 1000.0;
        let dur = float(&m[2]) / 1000.0;
        let start = if raw_start < line_time { line_time + raw_start } else { raw_start };
        let text = &m[3];
        if !text.is_empty() {
            words.push(Word { time: start, end: start + if dur > 0.0 { dur } else { 0.25 }, text: text.to_string() });
        }
    }
    words
}

/// NetEase's YRC (`[start,duration](start,duration,0)word`) or KRC (`<start,duration>word`) lyrics.
/// None unless a word is timed
pub fn parse_yrc(text: &str) -> Option<Vec<Line>> {
    let mut result = Vec::new();
    let mut any_word = false;
    for raw in text.split('\n') {
        let line = js_trim(raw);
        if line.is_empty() {
            continue;
        }
        let (line_time, content) = if let Some(m) = YRC_LINE.captures(line) {
            (float(&m[1]) / 1000.0, m.get(3).unwrap().as_str())
        } else if let Some(m) = LRC_LINE.captures(line) {
            (float(&m[1]) * 60.0 + float(&m[2]), m.get(3).unwrap().as_str())
        } else {
            continue;
        };
        if line_time < 0.0 {
            continue;
        }
        let mut words = yrc_words(&YRC_WORD, content, line_time);
        if words.is_empty() {
            words = yrc_words(&ALT_WORD, content, line_time);
        }
        let stripped = YRC_TAG.replace_all(content, "");
        let stripped = ALT_TAG.replace_all(&stripped, "");
        let mut clean = js_trim(&stripped).to_string();
        if clean.is_empty() && !words.is_empty() {
            clean = js_trim(&words.iter().map(|w| w.text.as_str()).collect::<String>()).to_string();
        }
        if !words.is_empty() {
            any_word = true;
            result.push(Line { time: line_time, text: clean, words });
        } else if !clean.is_empty() {
            result.push(Line { time: line_time, text: clean, words: Vec::new() });
        }
    }
    if any_word && !result.is_empty() {
        by_time(&mut result);
        Some(result)
    } else {
        None
    }
}

/// LRC lines with `<mm:ss.xx>` tags before their words. None unless a word is timed
pub fn parse_enhanced_lrc(text: &str) -> Option<Vec<Line>> {
    let mut result = Vec::new();
    let mut any_word = false;
    for raw in text.split('\n') {
        let line = js_trim(raw);
        if line.is_empty() {
            continue;
        }
        let Some(m) = LINE_TIME.captures(line) else { continue };
        let line_time = float(&m[1]) * 60.0 + float(&m[2]);
        let content = js_trim(&LINE_TIME.replace(line, "")).to_string();
        let mut words: Vec<Word> = Vec::new();
        for w in LRC_WORD.captures_iter(&content) {
            let time = float(&w[1]) * 60.0 + float(&w[2]);
            let text = js_trim(&w[3]);
            if !text.is_empty() {
                words.push(Word { time, end: time + 0.3, text: text.to_string() });
            }
        }
        for j in 1..words.len() {
            words[j - 1].end = words[j].time;
        }
        if !words.is_empty() {
            any_word = true;
            let spaced = LRC_WORD_TAG.replace_all(&content, " ");
            let text = js_trim(&SPACES.replace_all(&spaced, " ")).to_string();
            result.push(Line { time: line_time, text, words });
        } else {
            let text = js_trim(&content).to_string();
            result.push(Line { time: line_time, text, words: Vec::new() });
        }
    }
    if any_word && !result.is_empty() {
        by_time(&mut result);
        Some(result)
    } else {
        None
    }
}

/// `parseFloat`: the number a value starts with, or NaN
fn js_float(value: &Json) -> f64 {
    match value {
        Json::Number(n) => n.as_f64().unwrap_or(f64::NAN),
        Json::String(s) => {
            let s = s.trim_start_matches(|c: char| c.is_whitespace() || c == '\u{feff}');
            match FLOAT_PREFIX.find(s).map(|m| m.as_str()) {
                Some(p) if p.ends_with("Infinity") => {
                    if p.starts_with('-') {
                        f64::NEG_INFINITY
                    } else {
                        f64::INFINITY
                    }
                }
                Some(p) => p.parse().unwrap_or(f64::NAN),
                None => f64::NAN,
            }
        }
        Json::Array(items) if items.len() == 1 => js_float(&items[0]),
        _ => f64::NAN,
    }
}

fn truthy(value: &Json) -> bool {
    match value {
        Json::Null => false,
        Json::Bool(b) => *b,
        Json::Number(n) => n.as_f64().is_some_and(|f| f != 0.0 && !f.is_nan()),
        Json::String(s) => !s.is_empty(),
        Json::Array(_) | Json::Object(_) => true,
    }
}

fn text_of(value: &Json) -> String {
    match value {
        Json::String(s) => s.clone(),
        Json::Number(n) => n.to_string(),
        Json::Bool(b) => b.to_string(),
        _ => String::new(),
    }
}

fn first_truthy<'a>(object: &'a Map<String, Json>, keys: &[&str]) -> Option<&'a Json> {
    keys.iter().filter_map(|k| object.get(*k)).find(|v| truthy(v))
}

/// A start or end in seconds where values over 1000 are milliseconds
fn seconds(value: &Json) -> f64 {
    let v = js_float(value);
    if v > 1000.0 { v / 1000.0 } else { v }
}

fn line_start(l: &Map<String, Json>, default: f64) -> f64 {
    if let Some(v) = l.get("time") {
        js_float(v)
    } else if let Some(v) = l.get("start_ms") {
        js_float(v) / 1000.0
    } else if let Some(v) = l.get("startTime") {
        js_float(v) / 1000.0
    } else if let Some(v) = l.get("start") {
        seconds(v)
    } else {
        default
    }
}

/// None when the JSON has a null where a line or a word should be, which ends the whole reading
fn json_lines(list: &[Json]) -> Option<Vec<Line>> {
    let empty = Map::new();
    let mut parsed = Vec::new();
    for item in list {
        let l = match item {
            Json::Null => return None,
            Json::Object(o) => o,
            _ => &empty,
        };
        let mut line_time = line_start(l, 0.0);
        let mut words: Vec<Word> = Vec::new();
        let mut line_text = first_truthy(l, &["text", "line"]).map(text_of).unwrap_or_default();
        let word_list = match first_truthy(l, &["words", "syllables"]) {
            Some(Json::Array(items)) => items.as_slice(),
            _ => &[],
        };
        for item in word_list {
            let w = match item {
                Json::Null => return None,
                Json::Object(o) => o,
                _ => &empty,
            };
            let time = line_start(w, line_time);
            let end = if let Some(v) = w.get("endTime") {
                seconds(v)
            } else if let Some(v) = w.get("end_ms") {
                js_float(v) / 1000.0
            } else if let Some(v) = w.get("duration") {
                time + seconds(v)
            } else {
                time + 0.3
            };
            let text = match (w.get("text"), w.get("word")) {
                (Some(t), _) | (None, Some(t)) => text_of(t),
                (None, None) => String::new(),
            };
            if !text.is_empty() {
                words.push(Word { time, end, text });
            }
        }
        for j in 1..words.len() {
            if words[j - 1].end <= words[j - 1].time {
                words[j - 1].end = words[j].time;
            }
        }
        if !words.is_empty() && line_text.is_empty() {
            line_text = js_trim(&words.iter().map(|w| w.text.as_str()).collect::<Vec<_>>().join(" ")).to_string();
        }
        if !words.is_empty() || !line_text.is_empty() {
            if !words.is_empty() && line_time == 0.0 {
                line_time = words[0].time;
            }
            parsed.push(Line { time: line_time, text: line_text, words });
        }
    }
    Some(parsed)
}

/// Word-timed lyrics as JSON (an array of lines, or an object with `lines`, `lyrics` or `sync`),
/// else enhanced LRC. Err when the JSON holds a null line or word
pub fn parse_word_synced(raw: &Json) -> Result<Option<Vec<Line>>, ()> {
    if !truthy(raw) {
        return Ok(None);
    }
    let parsed_text;
    let data = match raw {
        Json::String(s) => {
            let trimmed = js_trim(s);
            if trimmed.starts_with('{') || trimmed.starts_with('[') {
                parsed_text = serde_json::from_str::<Json>(trimmed).unwrap_or(Json::Null);
                &parsed_text
            } else {
                raw
            }
        }
        _ => raw,
    };
    let list = match data {
        Json::Array(items) => Some(items),
        Json::Object(o) => match first_truthy(o, &["lines", "lyrics", "sync"]) {
            Some(Json::Array(items)) => Some(items),
            _ => None,
        },
        _ => None,
    };
    if let Some(items) = list.filter(|items| !items.is_empty()) {
        let mut parsed = json_lines(items).ok_or(())?;
        if parsed.iter().any(|l| !l.words.is_empty()) {
            by_time(&mut parsed);
            return Ok(Some(parsed));
        }
    }
    Ok(match raw {
        Json::String(s) => parse_enhanced_lrc(s),
        _ => None,
    })
}

/// Lyrics timed word by word in any format the sources use. Err as for `parse_word_synced`
pub fn parse_word_level(raw: &Json) -> Result<Option<Vec<Line>>, ()> {
    if !truthy(raw) {
        return Ok(None);
    }
    if let Json::String(s) = raw
        && let Some(lines) = parse_yrc(s).filter(|l| !l.is_empty())
    {
        return Ok(Some(lines));
    }
    Ok(parse_word_synced(raw)?.filter(|l| !l.is_empty()))
}

/// Plain LRC: every `[mm:ss.xx]` tag of a line gives the line at that time
pub fn parse_lrc(text: &str) -> Vec<Line> {
    let mut result = Vec::new();
    for raw in text.split('\n') {
        let line = js_trim(raw);
        if line.is_empty() {
            continue;
        }
        let times: Vec<f64> = LRC_TIME.captures_iter(line).map(|m| float(&m[1]) * 60.0 + float(&m[2])).collect();
        if !times.is_empty() {
            let text = js_trim(&LRC_TIME.replace_all(line, "")).to_string();
            for time in times {
                result.push(Line { time, text: text.clone(), words: Vec::new() });
            }
        }
    }
    by_time(&mut result);
    result
}

/// A local lyrics file: word-timed if it can be, else plain LRC
pub fn parse_file(content: &str) -> Vec<Line> {
    if js_trim(content).is_empty() {
        return Vec::new();
    }
    match parse_word_level(&Json::String(content.to_string())) {
        Ok(Some(lines)) => lines,
        Ok(None) => parse_lrc(content),
        Err(()) => Vec::new(),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn w(time: f64, end: f64, text: &str) -> Word {
        Word { time, end, text: text.into() }
    }

    #[test]
    fn reads_yrc_words_relative_and_absolute() {
        let lines =
            parse_yrc("[1000,2000](1000,500,0)Hel(1500,500,0)lo\n[5000,1000](0,300,0)Rel(300,0,0)ative\n").unwrap();
        assert_eq!(
            lines[0],
            Line { time: 1.0, text: "Hello".into(), words: vec![w(1.0, 1.5, "Hel"), w(1.5, 2.0, "lo")] }
        );
        assert_eq!(lines[1].words, vec![w(5.0, 5.3, "Rel"), w(5.3, 5.55, "ative")]);
    }

    #[test]
    fn yrc_falls_back_to_krc_words_and_needs_a_timed_word() {
        let lines = parse_yrc("[00:01.50]<0,400>a <400,400>b").unwrap();
        assert_eq!(lines[0].time, 1.5);
        assert_eq!(lines[0].words, vec![w(1.5, 1.9, "a "), w(1.9, 2.3, "b")]);
        assert_eq!(lines[0].text, "a b");
        assert!(parse_yrc("[00:01.00]plain line").is_none());
        assert!(parse_yrc("no tags").is_none());
    }

    #[test]
    fn reads_enhanced_lrc_and_ends_words_at_the_next() {
        let lines = parse_enhanced_lrc("[00:10.00]<00:10.00> one <00:10.50> two\n[00:12.00]\n[00:09.00]first").unwrap();
        assert_eq!(lines.iter().map(|l| l.time).collect::<Vec<_>>(), [9.0, 10.0, 12.0]);
        assert_eq!(lines[1].words, vec![w(10.0, 10.5, "one"), w(10.5, 10.8, "two")]);
        assert_eq!(lines[1].text, "one two");
        assert_eq!(lines[2].text, "");
        assert!(parse_enhanced_lrc("[00:01.00]plain").is_none());
    }

    #[test]
    fn reads_word_timed_json_in_its_shapes() {
        let raw = Json::String(
            r#"{"lines":[{"start_ms":2000,"words":[{"start_ms":2000,"end_ms":2500,"text":"A"},{"start":2600,"word":"B"}]},{"time":1,"text":"plain"}]}"#
                .into(),
        );
        let lines = parse_word_synced(&raw).unwrap().unwrap();
        assert_eq!(lines[0], Line { time: 1.0, text: "plain".into(), words: vec![] });
        assert_eq!(lines[1].text, "A B");
        assert_eq!(lines[1].words, vec![w(2.0, 2.5, "A"), w(2.6, 2.9, "B")]);
        let words_only = json!([{"words": [{"time": 3.0, "endTime": 3.2, "text": "x"}]}]);
        assert_eq!(parse_word_synced(&words_only).unwrap().unwrap()[0].time, 3.0);
        assert!(parse_word_synced(&json!([null])).is_err());
        assert_eq!(parse_word_synced(&json!({"lines": [], "lyrics": [{"text": "t"}]})).unwrap(), None);
    }

    #[test]
    fn word_level_tries_yrc_then_json_then_enhanced_lrc() {
        assert!(parse_word_level(&Json::String("[0,1](0,1,0)a".into())).unwrap().is_some());
        assert!(parse_word_level(&Json::String("[00:01.00]<00:01.00>a".into())).unwrap().is_some());
        assert_eq!(parse_word_level(&Json::String("[00:01.00]a".into())).unwrap(), None);
        assert_eq!(parse_word_level(&Json::Null).unwrap(), None);
    }

    #[test]
    fn plain_lrc_repeats_lines_with_several_tags_and_sorts() {
        let lines = parse_lrc("[00:05.00][00:01.00]chorus\n[00:03.5]verse\n[ar:Someone]\n");
        let got: Vec<(f64, &str)> = lines.iter().map(|l| (l.time, l.text.as_str())).collect();
        assert_eq!(got, [(1.0, "chorus"), (3.5, "verse"), (5.0, "chorus")]);
    }

    #[test]
    fn lines_sharing_a_time_are_ordered_as_qt_sorted_them() {
        let text: String = (0..20).map(|i| format!("[00:{:02}.00]a{i}\n", i % 4)).collect();
        let order: Vec<String> = parse_lrc(&text).into_iter().map(|l| l.text).collect();
        assert_eq!(
            order,
            [
                "a8", "a12", "a4", "a16", "a0", "a13", "a9", "a17", "a5", "a1", "a18", "a14", "a10", "a6", "a2", "a3",
                "a19", "a15", "a7", "a11"
            ]
        );
    }

    #[test]
    fn a_file_is_word_timed_when_it_can_be() {
        assert!(!parse_file("[00:01.00]<00:01.00>a").is_empty());
        assert_eq!(parse_file("[00:01.00]a")[0].text, "a");
        assert!(parse_file("  \n ").is_empty());
    }

    #[test]
    fn parse_float_reads_a_leading_number() {
        assert_eq!(js_float(&json!(" 12.5s")), 12.5);
        assert_eq!(js_float(&json!(".5")), 0.5);
        assert!(js_float(&json!("x1")).is_nan());
        assert!(js_float(&Json::Null).is_nan());
        assert_eq!(js_float(&json!(7)), 7.0);
    }

    #[test]
    fn json_keeps_the_fields_the_shell_reads() {
        let out = to_json(&[Line { time: 1.0, text: "a".into(), words: vec![w(1.0, 1.5, "a")] }]);
        assert_eq!(out, json!([{"time": 1.0, "text": "a", "words": [{"time": 1.0, "endTime": 1.5, "text": "a"}]}]));
    }
}
