#![allow(dead_code)]
use std::fs;
use std::path::{Path, PathBuf};

use serde_json::json;
use synaptix_core::error::ThemeError;
use synaptix_core::theme::tokens::REQUIRED_TOKENS;

pub fn tokens_css() -> String {
    let body: String = REQUIRED_TOKENS.iter().map(|t| format!("  {t}: 1;\n")).collect();
    format!(":root {{\n{body}}}\n")
}

pub fn manifest_json(id: &str) -> serde_json::Value {
    json!({
        "schema": 1, "id": id, "episode": 1, "name": "Test Pack", "shell": "ether-classic",
        "window": { "width": 1280, "height": 720, "minWidth": 1024, "minHeight": 600, "resizable": true },
        "stylesheets": ["tokens.css", "theme.css"],
        "fonts": [{ "family": "Test", "file": "fonts/Test.woff2", "weight": "400 900" }],
        "assets": { "poster": "assets/poster.png", "crest": "assets/crest.svg" },
        "copy": "copy.json",
        "features": { "particles": true, "shimmer": true, "video": false }
    })
}

/// Writes a pack that passes validation and returns its directory.
pub fn write_good_pack(root: &Path, id: &str) -> PathBuf {
    let dir = root.join(id);
    fs::create_dir_all(dir.join("fonts")).unwrap();
    fs::create_dir_all(dir.join("assets")).unwrap();
    put(&dir, "theme.json", &manifest_json(id).to_string());
    put(&dir, "tokens.css", &tokens_css());
    put(&dir, "theme.css", ".hero { background: url(\"assets/poster.png\"); }\n");
    put(&dir, "copy.json", "{\"brand.title\": \"Test\"}");
    fs::write(dir.join("fonts/Test.woff2"), b"wOF2").unwrap();
    fs::write(dir.join("assets/poster.png"), b"\x89PNG").unwrap();
    put(&dir, "assets/crest.svg", "<svg xmlns=\"http://www.w3.org/2000/svg\"><circle r=\"4\"/></svg>");
    dir
}

pub fn put(dir: &Path, rel: &str, text: &str) {
    fs::write(dir.join(rel), text).unwrap();
}

/// Rewrites `theme.json` after applying `edit` to the parsed manifest.
pub fn edit_manifest(dir: &Path, edit: impl FnOnce(&mut serde_json::Value)) {
    let path = dir.join("theme.json");
    let mut v: serde_json::Value = serde_json::from_slice(&fs::read(&path).unwrap()).unwrap();
    edit(&mut v);
    fs::write(path, v.to_string()).unwrap();
}

#[track_caller]
pub fn assert_rule<T>(result: Result<T, ThemeError>, rule: &str) {
    match result {
        Ok(_) => panic!("expected rule '{rule}' to reject the pack, but it was accepted"),
        Err(e) => assert_eq!(e.code(), rule, "wrong rule: {e}"),
    }
}
