//! Pack validation (design §4.5). A pack is accepted only if every rule holds.
use std::fs;
use std::path::Path;

use super::css_guard::check_css;
use super::manifest::{ThemeManifest, SCHEMA_VERSION};
use super::tokens::missing_tokens;
use crate::error::ThemeError;

pub const MAX_PACK_BYTES: u64 = 64 * 1024 * 1024;
pub const MAX_FILE_BYTES: u64 = 24 * 1024 * 1024;
pub const MAX_JSON_BYTES: u64 = 128 * 1024;
const MAX_DEPTH: usize = 6;

/// Extensions a manifest may reference.
pub const SERVED_EXT: &[&str] = &["css", "json", "woff2", "png", "jpg", "webp", "svg", "ogg", "mp3", "wav", "webm"];
/// Inert documentation (licences) allowed on disk, never referenced or served.
const INERT_EXT: &[&str] = &["txt", "md"];
const RESERVED: &[&str] = &[
    "CON", "PRN", "AUX", "NUL", "COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7", "COM8", "COM9",
    "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9",
];

/// `^[a-z0-9-]{3,40}$`
pub fn is_valid_id(id: &str) -> bool {
    (3..=40).contains(&id.len()) && id.bytes().all(|b| b.is_ascii_lowercase() || b.is_ascii_digit() || b == b'-')
}

pub fn extension(rel: &str) -> String {
    rel.rsplit_once('.').map(|(_, e)| e.to_ascii_lowercase()).unwrap_or_default()
}

/// Relative, normalised, forward-slash path that cannot leave the pack or name a device.
pub fn check_rel_path(rel: &str) -> Result<(), ThemeError> {
    let bad = |why: &str| ThemeError::rule("theme.path", format!("'{rel}': {why}"));
    if rel.is_empty() || rel.len() > 200 {
        return Err(bad("empty or too long"));
    }
    if rel.starts_with('/') || rel.contains(['\\', ':', '\0']) || rel.chars().any(char::is_control) {
        return Err(bad("must be a relative forward-slash path"));
    }
    for seg in rel.split('/') {
        if seg.is_empty() || seg == "." || seg == ".." {
            return Err(bad("empty, '.' or '..' segment"));
        }
        if seg.ends_with('.') || seg.ends_with(' ') {
            return Err(bad("trailing dot or space"));
        }
        let stem = seg.split('.').next().unwrap_or("").to_ascii_uppercase();
        if RESERVED.contains(&stem.as_str()) {
            return Err(bad("reserved device name"));
        }
    }
    Ok(())
}

pub fn validate_pack(dir: &Path) -> Result<ThemeManifest, ThemeError> {
    let folder = dir.file_name().and_then(|n| n.to_str()).unwrap_or_default().to_owned();
    scan_tree(dir, 0, &mut 0)?;
    let manifest = read_manifest(dir)?;
    check_header(&manifest, &folder)?;
    check_references(dir, &manifest)?;
    let css = read_stylesheets(dir, &manifest)?;
    let missing = missing_tokens(&css);
    if !missing.is_empty() {
        return Err(ThemeError::rule("theme.tokens", format!("missing {}", missing.join(", "))));
    }
    check_copy(dir, &manifest)?;
    Ok(manifest)
}

fn scan_tree(dir: &Path, depth: usize, total: &mut u64) -> Result<(), ThemeError> {
    if depth > MAX_DEPTH {
        return Err(ThemeError::rule("theme.path", "directory nesting too deep"));
    }
    for entry in fs::read_dir(dir).map_err(|e| ThemeError::io(dir, e))? {
        let entry = entry.map_err(|e| ThemeError::io(dir, e))?;
        let path = entry.path();
        let meta = fs::symlink_metadata(&path).map_err(|e| ThemeError::io(&path, e))?;
        if meta.file_type().is_symlink() {
            return Err(ThemeError::rule("theme.symlink", path.display().to_string()));
        }
        if meta.is_dir() {
            scan_tree(&path, depth + 1, total)?;
            continue;
        }
        let name = path.to_string_lossy().to_ascii_lowercase();
        let ext = extension(&name);
        if !SERVED_EXT.contains(&ext.as_str()) && !INERT_EXT.contains(&ext.as_str()) {
            return Err(ThemeError::rule("theme.ext", format!("{} is not an allowed file type", path.display())));
        }
        *total += meta.len();
        if meta.len() > MAX_FILE_BYTES || *total > MAX_PACK_BYTES {
            return Err(ThemeError::rule("theme.size", format!("{} exceeds the size cap", path.display())));
        }
        if ext == "svg" {
            check_svg(&path)?;
        }
    }
    Ok(())
}

fn check_svg(path: &Path) -> Result<(), ThemeError> {
    let text = fs::read_to_string(path).map_err(|e| ThemeError::io(path, e))?.to_ascii_lowercase();
    let scripted = ["<script", "javascript:", "<foreignobject", "<!entity", "<iframe"]
        .iter()
        .any(|p| text.contains(p))
        || has_event_attribute(&text);
    if scripted {
        return Err(ThemeError::rule("theme.svg", format!("{} contains active content", path.display())));
    }
    Ok(())
}

/// Detects ` onload=`, `"onclick ="` style attributes in lower-cased markup.
fn has_event_attribute(text: &str) -> bool {
    text.match_indices("on").any(|(i, _)| {
        let prev_ok = text[..i].chars().next_back().is_some_and(|c| c.is_whitespace() || c == '"' || c == '\'' || c == '/');
        let tail = &text[i + 2..];
        let name_len = tail.chars().take_while(char::is_ascii_lowercase).count();
        name_len >= 3 && prev_ok && tail[name_len..].trim_start().starts_with('=')
    })
}

fn read_limited(path: &Path, cap: u64) -> Result<Vec<u8>, ThemeError> {
    let meta = fs::metadata(path).map_err(|e| ThemeError::io(path, e))?;
    if meta.len() > cap {
        return Err(ThemeError::rule("theme.size", format!("{} exceeds {cap} bytes", path.display())));
    }
    fs::read(path).map_err(|e| ThemeError::io(path, e))
}

fn read_manifest(dir: &Path) -> Result<ThemeManifest, ThemeError> {
    let bytes = read_limited(&dir.join("theme.json"), MAX_JSON_BYTES)?;
    serde_json::from_slice(&bytes).map_err(|e| ThemeError::Manifest(e.to_string()))
}

fn check_header(m: &ThemeManifest, folder: &str) -> Result<(), ThemeError> {
    if m.schema != SCHEMA_VERSION {
        return Err(ThemeError::rule("theme.schema", format!("schema {} is not supported", m.schema)));
    }
    if !is_valid_id(&m.id) || m.id != folder {
        return Err(ThemeError::rule("theme.id", format!("id '{}' must match folder '{folder}' and ^[a-z0-9-]{{3,40}}$", m.id)));
    }
    if !is_valid_id(&m.shell) {
        return Err(ThemeError::rule("theme.shell", format!("shell id '{}' is invalid", m.shell)));
    }
    let w = &m.window;
    let sane = (640..=3840).contains(&w.width)
        && (360..=2160).contains(&w.height)
        && w.min_width.is_none_or(|v| v <= w.width)
        && w.min_height.is_none_or(|v| v <= w.height);
    if !sane || m.name.trim().is_empty() || m.name.len() > 80 {
        return Err(ThemeError::rule("theme.window", "window size or name out of range"));
    }
    Ok(())
}

fn check_references(dir: &Path, m: &ThemeManifest) -> Result<(), ThemeError> {
    for (role, rel) in m.referenced_paths() {
        check_rel_path(rel)?;
        let ext = extension(rel);
        let ok = match role {
            "stylesheet" => ext == "css",
            "font" => ext == "woff2",
            "copy" => ext == "json",
            _ => SERVED_EXT.contains(&ext.as_str()) && !["css", "json", "woff2"].contains(&ext.as_str()),
        };
        if !ok {
            return Err(ThemeError::rule("theme.ext", format!("{role} '{rel}' has the wrong file type")));
        }
        if !dir.join(rel).is_file() {
            return Err(ThemeError::rule("theme.file", format!("{role} '{rel}' is missing")));
        }
    }
    Ok(())
}

fn read_stylesheets(dir: &Path, m: &ThemeManifest) -> Result<String, ThemeError> {
    let mut all = String::new();
    for rel in &m.stylesheets {
        let bytes = read_limited(&dir.join(rel), MAX_FILE_BYTES)?;
        let css = String::from_utf8(bytes).map_err(|_| ThemeError::rule("theme.css", format!("'{rel}' is not UTF-8")))?;
        check_css(&css).map_err(|why| ThemeError::rule("theme.css", format!("'{rel}': {why}")))?;
        all.push_str(&css);
        all.push('\n');
    }
    Ok(all)
}

fn check_copy(dir: &Path, m: &ThemeManifest) -> Result<(), ThemeError> {
    let bytes = read_limited(&dir.join(&m.copy), MAX_JSON_BYTES)?;
    match serde_json::from_slice::<serde_json::Value>(&bytes) {
        Ok(v) if v.is_object() => Ok(()),
        _ => Err(ThemeError::rule("theme.copy", format!("'{}' must be a JSON object", m.copy))),
    }
}
