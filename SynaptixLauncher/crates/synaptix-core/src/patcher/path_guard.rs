//! Manifest paths come from a remote host: normalise them and refuse anything that could
//! escape the game directory (R-B3).
use std::path::{Path, PathBuf};

use super::PatchError;

const MAX_LEN: usize = 260;
const RESERVED: &[&str] = &[
    "CON", "PRN", "AUX", "NUL", "COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7", "COM8", "COM9",
    "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9",
];

/// Returns the forward-slash form of `rel` (legacy `\` separators accepted) or the reason it is unsafe.
pub fn normalize(rel: &str) -> Result<String, PatchError> {
    let bad = |why| PatchError::path(rel, why);
    if rel.is_empty() || rel.len() > MAX_LEN {
        return Err(bad("empty or too long"));
    }
    if rel.chars().any(|c| c.is_control() || matches!(c, ':' | '*' | '?' | '"' | '<' | '>' | '|')) {
        return Err(bad("drive letter, stream or illegal character"));
    }
    let unified = rel.replace('\\', "/");
    if unified.starts_with('/') {
        return Err(bad("absolute or UNC path"));
    }
    for seg in unified.split('/') {
        match seg {
            "" => return Err(bad("empty segment")),
            "." | ".." => return Err(bad("'.' or '..' segment")),
            _ => {}
        }
        if seg.ends_with('.') || seg.ends_with(' ') {
            return Err(bad("trailing dot or space"));
        }
        let stem = seg.split('.').next().unwrap_or("").trim_end().to_ascii_uppercase();
        if RESERVED.contains(&stem.as_str()) {
            return Err(bad("reserved device name"));
        }
    }
    Ok(unified)
}

/// `base` joined with a validated relative path, rejecting any reparse-point ancestors.
pub fn safe_join(base: &Path, rel: &str) -> Result<PathBuf, PatchError> {
    let clean = normalize(rel)?;
    let mut out = base.to_path_buf();
    out.extend(clean.split('/'));
    crate::process::safe_fs::check_ancestors_no_reparse(base, &out).map_err(|e| PatchError::io(&e))?;
    Ok(out)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn accepts_ordinary_paths_and_legacy_separators() {
        assert_eq!(normalize("Data/map.bin").unwrap(), "Data/map.bin");
        assert_eq!(normalize("System\\Default Set.tmp").unwrap(), "System/Default Set.tmp");
        assert_eq!(normalize("a.b.c/d").unwrap(), "a.b.c/d");
    }

    #[test]
    fn rejects_hostile_paths() {
        let hostile = [
            "", "../x", "a/../../x", "..\\x", "a/./b", "/etc/passwd", "\\\\server\\share\\f", "//srv/f",
            "C:\\Windows\\x.dll", "C:x", "a//b", "a/", "file.", "file ", "CON", "dir/nul.txt", "LPT1.log",
            "a\0b", "a:stream", "a*b", "a|b", "a\nb",
        ];
        for p in hostile {
            assert!(normalize(p).is_err(), "should reject {p:?}");
        }
        assert!(normalize(&"a/".repeat(200)).is_err());
    }

    #[test]
    fn safe_join_stays_under_base() {
        let base = Path::new("game");
        let p = safe_join(base, "Data\\a.bin").unwrap();
        assert_eq!(p, Path::new("game").join("Data").join("a.bin"));
        assert!(safe_join(base, "..\\evil.dll").is_err());
    }

    #[test]
    fn names_that_merely_contain_device_names_are_fine() {
        assert!(normalize("console/auxiliary.txt").is_ok());
        assert!(normalize("com10.txt").is_ok());
    }
}
