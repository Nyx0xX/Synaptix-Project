//! Patch manifest. v2 is JSON with SHA-256 hashes (signed); the legacy `path,md5,size` text
//! is readable only when the caller explicitly allows migration mode (R-B6, D2).
use std::collections::HashSet;

use serde::Deserialize;

use super::{hex, path_guard::normalize, PatchError};

pub const MAX_ENTRIES: usize = 100_000;
const SCHEMA: u32 = 2;

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum Hash {
    Sha256([u8; 32]),
    /// Legacy only; weaker, so callers surface a warning.
    Md5([u8; 16]),
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Entry {
    /// Normalised forward-slash relative path.
    pub path: String,
    pub size: u64,
    pub hash: Hash,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Manifest {
    pub entries: Vec<Entry>,
    pub legacy: bool,
    pub revision: u64,
    pub expires_at: u64,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct RawManifest {
    schema: u32,
    #[serde(default)]
    #[allow(dead_code)]
    generated: Option<String>,
    #[serde(default)]
    revision: u64,
    #[serde(default)]
    expires_at: u64,
    files: Vec<RawEntry>,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct RawEntry {
    path: String,
    size: u64,
    sha256: String,
}

/// Parses a manifest. A non-JSON body is treated as legacy text and refused unless `allow_legacy`.
pub fn parse(bytes: &[u8], allow_legacy: bool) -> Result<Manifest, PatchError> {
    let text = std::str::from_utf8(bytes).map_err(|_| PatchError::manifest("not UTF-8"))?;
    let manifest = if text.trim_start().starts_with('{') {
        parse_v2(text)?
    } else if allow_legacy {
        log::warn!("[Patch] legacy path,md5,size manifest in use; migrate to a signed v2 manifest");
        parse_legacy(text)?
    } else {
        return Err(PatchError::manifest("legacy manifest format is not allowed"));
    };
    check_unique(&manifest.entries)?;
    Ok(manifest)
}

fn parse_v2(text: &str) -> Result<Manifest, PatchError> {
    let raw: RawManifest = serde_json::from_str(text).map_err(|e| PatchError::manifest(e.to_string()))?;
    if raw.schema != SCHEMA {
        return Err(PatchError::manifest(format!("schema {} is not supported", raw.schema)));
    }
    if raw.files.len() > MAX_ENTRIES {
        return Err(PatchError::manifest("too many entries"));
    }
    crate::config::rollback::check_expiry(raw.expires_at, crate::config::rollback::now_unix())
        .map_err(PatchError::manifest)?;
    let entries = raw
        .files
        .into_iter()
        .map(|f| {
            let sha = hex::decode::<32>(&f.sha256).ok_or_else(|| PatchError::manifest(format!("bad sha256 for '{}'", f.path)))?;
            Ok(Entry { path: normalize(&f.path)?, size: f.size, hash: Hash::Sha256(sha) })
        })
        .collect::<Result<_, PatchError>>()?;
    Ok(Manifest { entries, legacy: false, revision: raw.revision, expires_at: raw.expires_at })
}

fn parse_legacy(text: &str) -> Result<Manifest, PatchError> {
    let mut entries = Vec::new();
    for (n, line) in text.lines().enumerate().filter(|(_, l)| !l.trim().is_empty()) {
        // Paths may contain commas, so split from the right.
        let mut parts = line.trim().rsplitn(3, ',');
        let (size, md5, path) = (parts.next(), parts.next(), parts.next());
        let (Some(size), Some(md5), Some(path)) = (size, md5, path) else {
            return Err(PatchError::manifest(format!("line {}: expected path,md5,size", n + 1)));
        };
        let size = size.trim().parse().map_err(|_| PatchError::manifest(format!("line {}: bad size", n + 1)))?;
        let md5 = hex::decode::<16>(md5).ok_or_else(|| PatchError::manifest(format!("line {}: bad md5", n + 1)))?;
        entries.push(Entry { path: normalize(path.trim())?, size, hash: Hash::Md5(md5) });
        if entries.len() > MAX_ENTRIES {
            return Err(PatchError::manifest("too many entries"));
        }
    }
    Ok(Manifest { entries, legacy: true, revision: 0, expires_at: 0 })
}

/// Windows is case-insensitive, so two paths differing only by case would collide on disk.
fn check_unique(entries: &[Entry]) -> Result<(), PatchError> {
    let mut seen = HashSet::new();
    match entries.iter().find(|e| !seen.insert(e.path.to_ascii_lowercase())) {
        Some(dup) => Err(PatchError::manifest(format!("duplicate path '{}'", dup.path))),
        None => Ok(()),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    const SHA: &str = "00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff";
    const MD5: &str = "d41d8cd98f00b204e9800998ecf8427e";

    fn v2(files: &str) -> String {
        format!(r#"{{"schema":2,"generated":"2026-11-10","files":[{files}]}}"#)
    }

    #[test]
    fn parses_v2() {
        let m = parse(v2(&format!(r#"{{"path":"Data\\a.bin","size":5,"sha256":"{SHA}"}}"#)).as_bytes(), false).unwrap();
        assert!(!m.legacy);
        assert_eq!(m.entries[0].path, "Data/a.bin");
        assert_eq!(m.entries[0].size, 5);
        assert!(matches!(m.entries[0].hash, Hash::Sha256(h) if h[0] == 0x00 && h[31] == 0xff));
    }

    #[test]
    fn v2_rejects_hostile_or_malformed_input() {
        let bad = [
            v2(&format!(r#"{{"path":"../x","size":1,"sha256":"{SHA}"}}"#)),
            v2(r#"{"path":"a","size":1,"sha256":"abcd"}"#),
            v2(&format!(r#"{{"path":"a","size":1,"sha256":"{SHA}","extra":1}}"#)),
            r#"{"schema":3,"files":[]}"#.to_owned(),
            r#"{"schema":2}"#.to_owned(),
            v2(&format!(
                r#"{{"path":"a","size":1,"sha256":"{SHA}"}},{{"path":"A","size":1,"sha256":"{SHA}"}}"#
            )),
        ];
        for b in bad {
            assert!(parse(b.as_bytes(), true).is_err(), "should reject {b}");
        }
    }

    #[test]
    fn legacy_needs_migration_mode() {
        let text = format!("System\\a.dll,{MD5},12\r\n\r\nData/b,c.bin,{MD5},0\n");
        assert!(parse(text.as_bytes(), false).is_err());
        let m = parse(text.as_bytes(), true).unwrap();
        assert!(m.legacy);
        assert_eq!(m.entries.len(), 2);
        assert_eq!(m.entries[0].path, "System/a.dll");
        assert_eq!(m.entries[1].path, "Data/b,c.bin");
        assert!(matches!(m.entries[0].hash, Hash::Md5(_)));
    }

    #[test]
    fn legacy_rejects_bad_lines() {
        for line in [format!("a,{MD5}"), format!("a,{MD5},x"), "a,nothex,1".into(), format!("..\\a,{MD5},1")] {
            assert!(parse(line.as_bytes(), true).is_err(), "should reject {line}");
        }
    }

    #[test]
    fn empty_and_non_utf8_are_handled() {
        assert!(parse(b"", true).unwrap().entries.is_empty());
        assert!(parse(&[0xFF, 0xFE], true).is_err());
    }

    #[test]
    fn parses_revision_and_rejects_expired_manifest() {
        let ok = format!(r#"{{"schema":2,"revision":7,"expires_at":4102444800,"files":[]}}"#);
        let m = parse(ok.as_bytes(), false).unwrap();
        assert_eq!((m.revision, m.expires_at), (7, 4102444800));
        let expired = r#"{"schema":2,"revision":8,"expires_at":1,"files":[]}"#;
        assert!(parse(expired.as_bytes(), false).is_err());
    }
}
