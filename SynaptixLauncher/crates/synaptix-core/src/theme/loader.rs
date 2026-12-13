use std::fs;
use std::path::{Path, PathBuf};

use serde::Serialize;

use super::manifest::ThemeManifest;
use super::validate::{check_rel_path, extension, is_valid_id, validate_pack, SERVED_EXT};
use crate::error::ThemeError;

const FALLBACK_MANIFEST: &str = include_str!("fallback/theme.json");
const FALLBACK_TOKENS: &str = include_str!("fallback/tokens.css");
const FALLBACK_COPY: &str = include_str!("fallback/copy.json");

/// A validated theme, ready to hand to the WebView. `bundled` packs have no files on
/// disk; their CSS arrives inline.
#[derive(Debug, Clone, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct LoadedTheme {
    pub manifest: ThemeManifest,
    pub copy: serde_json::Value,
    pub bundled: bool,
    pub inline_css: Option<String>,
}

#[derive(Debug, Clone, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct ThemeSummary {
    pub id: String,
    pub name: String,
    pub episode: u32,
    pub valid: bool,
    pub error: Option<String>,
}

/// The pack compiled into the binary. Used when nothing on disk validates (R-T6).
pub fn bundled_default() -> LoadedTheme {
    LoadedTheme {
        manifest: serde_json::from_str(FALLBACK_MANIFEST).expect("bundled theme.json is valid"),
        copy: serde_json::from_str(FALLBACK_COPY).expect("bundled copy.json is valid"),
        bundled: true,
        inline_css: Some(FALLBACK_TOKENS.to_owned()),
    }
}

/// Lists every pack folder (ignoring `_*`/`.*`), valid or not, with the reason when not.
pub fn discover(themes_dir: &Path) -> Vec<ThemeSummary> {
    let Ok(read) = fs::read_dir(themes_dir) else { return Vec::new() };
    let mut out: Vec<ThemeSummary> = read
        .flatten()
        .filter(|e| e.path().is_dir())
        .filter_map(|e| e.file_name().into_string().ok())
        .filter(|n| !n.starts_with('_') && !n.starts_with('.'))
        .map(|id| match validate_pack(&themes_dir.join(&id)) {
            Ok(m) => ThemeSummary { id, name: m.name, episode: m.episode, valid: true, error: None },
            Err(e) => ThemeSummary { name: id.clone(), id, episode: 0, valid: false, error: Some(e.code().to_owned()) },
        })
        .collect();
    out.sort_by(|a, b| a.id.cmp(&b.id));
    out
}

pub fn load(themes_dir: &Path, id: &str) -> Result<LoadedTheme, ThemeError> {
    load_localized(themes_dir, id, None)
}

pub fn load_localized(themes_dir: &Path, id: &str, lang: Option<&str>) -> Result<LoadedTheme, ThemeError> {
    if !is_valid_id(id) {
        return Err(ThemeError::rule("theme.id", format!("'{id}' is not a valid theme id")));
    }
    let dir = themes_dir.join(id);
    if !dir.is_dir() {
        return Err(ThemeError::NotFound(id.to_owned()));
    }
    let manifest = validate_pack(&dir)?;
    let copy_path = dir.join(&manifest.copy);
    let mut copy: serde_json::Value = fs::read(&copy_path)
        .map_err(|e| ThemeError::io(&copy_path, e))
        .and_then(|b| serde_json::from_slice(&b).map_err(|e| ThemeError::Manifest(e.to_string())))?;
    if lang.is_some_and(|l| l.eq_ignore_ascii_case("id")) {
        overlay_copy_file(&mut copy, &dir.join("copy.id.json"));
    }
    fill_missing_copy(&mut copy);
    Ok(LoadedTheme { manifest, copy, bundled: false, inline_css: None })
}

fn overlay_copy_file(dst_val: &mut serde_json::Value, path: &Path) {
    let Ok(bytes) = fs::read(path) else { return };
    let Ok(serde_json::Value::Object(src)) = serde_json::from_slice::<serde_json::Value>(&bytes) else { return };
    if let Some(dst) = dst_val.as_object_mut() {
        for (k, v) in src {
            dst.insert(k, v);
        }
    }
}

/// A pack may override only some strings; the bundled English copy supplies the rest.
fn fill_missing_copy(copy: &mut serde_json::Value) {
    let fallback: serde_json::Value = serde_json::from_str(FALLBACK_COPY).expect("bundled copy.json is valid");
    if let (Some(dst), Some(src)) = (copy.as_object_mut(), fallback.as_object()) {
        for (k, v) in src {
            dst.entry(k.clone()).or_insert_with(|| v.clone());
        }
    }
}

/// Never fails: an invalid or missing pack logs one `[Theme]` line and yields the bundled pack.
pub fn load_or_default(themes_dir: &Path, id: &str) -> LoadedTheme {
    load_or_default_localized(themes_dir, id, None)
}

pub fn load_or_default_localized(themes_dir: &Path, id: &str, lang: Option<&str>) -> LoadedTheme {
    load_localized(themes_dir, id, lang).unwrap_or_else(|e| {
        log::warn!("[Theme] '{id}' rejected ({}): {e}; using bundled default", e.code());
        bundled_default()
    })
}

/// Maps a pack-relative request path to a real file for the `theme` protocol handler.
/// The caller must only pass ids that `load` accepted.
pub fn resolve_file(themes_dir: &Path, id: &str, rel: &str) -> Result<PathBuf, ThemeError> {
    if !is_valid_id(id) {
        return Err(ThemeError::rule("theme.id", id));
    }
    check_rel_path(rel)?;
    if !SERVED_EXT.contains(&extension(rel).as_str()) {
        return Err(ThemeError::rule("theme.ext", rel));
    }
    let base = fs::canonicalize(themes_dir.join(id)).map_err(|e| ThemeError::io(themes_dir, e))?;
    let file = fs::canonicalize(base.join(rel)).map_err(|e| ThemeError::io(rel, e))?;
    if !file.starts_with(&base) || !file.is_file() {
        return Err(ThemeError::rule("theme.path", rel));
    }
    Ok(file)
}
