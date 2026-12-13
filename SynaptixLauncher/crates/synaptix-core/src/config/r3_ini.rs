//! Line-preserving `R3Engine.ini` editing (legacy `ConfigService` semantics).
//! Sections are ignored: a key lives wherever it first appears, unknown lines survive untouched.
use std::collections::HashMap;

pub fn split_lines(text: &str) -> Vec<String> {
    text.lines().map(str::to_owned).collect()
}

/// Windows line endings, as the legacy `File.WriteAllLines` produced.
pub fn join_lines(lines: &[String]) -> String {
    lines.iter().map(|l| format!("{l}\r\n")).collect()
}

/// Every `key=value` line; later duplicates win. Keys and values are trimmed.
pub fn values(lines: &[String]) -> HashMap<String, String> {
    let mut map = HashMap::new();
    for line in lines {
        if let Some((k, v)) = line.split_once('=') {
            map.insert(k.trim().to_owned(), v.trim().to_owned());
        }
    }
    map
}

/// Replaces the first line beginning `key=`, or appends one.
pub fn set_value(lines: &mut Vec<String>, key: &str, value: &str) {
    let prefix = format!("{key}=");
    let entry = format!("{key}={value}");
    match lines.iter_mut().find(|l| l.starts_with(&prefix)) {
        Some(line) => *line = entry,
        None => lines.push(entry),
    }
}

/// Update the engine's actual section, creating it when necessary.
pub fn set_section_value(lines: &mut Vec<String>, section: &str, key: &str, value: &str) {
    let header = format!("[{section}]");
    let start = match lines.iter().position(|l| l.trim().eq_ignore_ascii_case(&header)) {
        Some(i) => i + 1,
        None => { lines.push(header); lines.len() }
    };
    let end = (start..lines.len()).find(|&i| lines[i].trim_start().starts_with('[')).unwrap_or(lines.len());
    let entry = format!("{key}={value}");
    let mut found = false;
    for line in &mut lines[start..end] {
        if line.split_once('=').is_some_and(|(k, _)| k.trim().eq_ignore_ascii_case(key)) {
            *line = entry.clone(); found = true;
        }
    }
    if !found { lines.insert(end, entry); }
}

pub fn get_bool(map: &HashMap<String, String>, key: &str, default: bool) -> bool {
    map.get(key).map_or(default, |v| v.eq_ignore_ascii_case("TRUE"))
}

pub fn bool_text(v: bool) -> &'static str {
    if v { "TRUE" } else { "FALSE" }
}

pub fn get_int(map: &HashMap<String, String>, key: &str, default: i32) -> i32 {
    map.get(key).and_then(|v| v.parse().ok()).unwrap_or(default)
}

#[cfg(test)]
mod tests {
    use super::*;

    const SAMPLE: &str = "[Setup]\nLanguage=Philippines\n;;Language=Russia\n[RenderState]\nScreenXSize=1366\nGamma=1.0\nbFullScreen=FALSE\n";

    #[test]
    fn set_replaces_first_match_and_keeps_the_rest() {
        let mut l = split_lines(SAMPLE);
        set_value(&mut l, "ScreenXSize", "1920");
        assert_eq!(l[4], "ScreenXSize=1920");
        assert_eq!(l.len(), 7);
        assert_eq!(l[2], ";;Language=Russia");
    }

    #[test]
    fn set_appends_when_missing_and_is_prefix_exact() {
        let mut l = split_lines(SAMPLE);
        set_value(&mut l, "Screen", "1");
        assert_eq!(l.last().unwrap(), "Screen=1");
        assert_eq!(l[4], "ScreenXSize=1366");
    }

    #[test]
    fn values_trim_and_last_wins() {
        let m = values(&split_lines("a = 1\na=2\nnoequals\nb=x=y\n"));
        assert_eq!(m["a"], "2");
        assert_eq!(m["b"], "x=y");
        assert!(!m.contains_key("noequals"));
    }

    #[test]
    fn typed_getters_fall_back() {
        let m = values(&split_lines("t=true\nn=7\nbad=zz\n"));
        assert!(get_bool(&m, "t", false));
        assert!(get_bool(&m, "missing", true));
        assert_eq!(get_int(&m, "n", 0), 7);
        assert_eq!(get_int(&m, "bad", 3), 3);
    }

    #[test]
    fn join_uses_crlf() {
        assert_eq!(join_lines(&split_lines("a=1\nb=2")), "a=1\r\nb=2\r\n");
    }
}
