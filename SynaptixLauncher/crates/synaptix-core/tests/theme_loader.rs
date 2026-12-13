mod common;

use common::*;
use synaptix_core::theme::css_guard::check_css;
use synaptix_core::theme::tokens::missing_tokens;
use synaptix_core::theme::{bundled_default, discover, load, load_or_default, resolve_file};
use tempfile::tempdir;

#[test]
fn bundled_default_defines_every_token_and_passes_the_css_guard() {
    let b = bundled_default();
    let css = b.inline_css.as_deref().unwrap();
    assert!(missing_tokens(css).is_empty(), "missing: {:?}", missing_tokens(css));
    check_css(css).unwrap();
    assert!(b.bundled && b.manifest.stylesheets.is_empty());
}

#[test]
fn missing_themes_directory_falls_back_to_bundled() {
    let t = tempdir().unwrap();
    let loaded = load_or_default(&t.path().join("does-not-exist"), "ether-of-heaven");
    assert!(loaded.bundled);
}

#[test]
fn invalid_pack_falls_back_but_valid_pack_loads() {
    let t = tempdir().unwrap();
    write_good_pack(t.path(), "good-pack");
    let bad = write_good_pack(t.path(), "bad-pack");
    put(&bad, "theme.css", "@import 'x.css';");

    assert!(load_or_default(t.path(), "bad-pack").bundled);
    let ok = load_or_default(t.path(), "good-pack");
    assert!(!ok.bundled);
    assert_eq!(ok.copy["brand.title"], "Test");
    assert_eq!(ok.copy["start.label"], "Start", "missing keys come from the bundled copy");
}

#[test]
fn discover_lists_valid_and_invalid_and_skips_underscore_folders() {
    let t = tempdir().unwrap();
    write_good_pack(t.path(), "good-pack");
    let bad = write_good_pack(t.path(), "bad-pack");
    put(&bad, "theme.css", "@import 'x.css';");
    write_good_pack(t.path(), "_template");

    let list = discover(t.path());
    let ids: Vec<_> = list.iter().map(|s| (s.id.as_str(), s.valid)).collect();
    assert_eq!(ids, vec![("bad-pack", false), ("good-pack", true)]);
    assert_eq!(list[0].error.as_deref(), Some("theme.css"));
}

#[test]
fn load_rejects_bad_ids_without_touching_disk() {
    let t = tempdir().unwrap();
    assert_rule(load(t.path(), "../etc"), "theme.id");
    assert_rule(load(t.path(), "UPPER"), "theme.id");
    assert_rule(load(t.path(), "absent-pack"), "theme.notFound");
}

#[test]
fn resolve_file_serves_inside_the_pack_only() {
    let t = tempdir().unwrap();
    write_good_pack(t.path(), "good-pack");
    std::fs::write(t.path().join("secret.png"), b"x").unwrap();

    assert!(resolve_file(t.path(), "good-pack", "assets/poster.png").is_ok());
    assert_rule(resolve_file(t.path(), "good-pack", "../secret.png"), "theme.path");
    assert_rule(resolve_file(t.path(), "good-pack", "assets/missing.png"), "theme.io");
    assert_rule(resolve_file(t.path(), "good-pack", "OFL.exe"), "theme.ext");
    assert_rule(resolve_file(t.path(), "..", "theme.json"), "theme.id");
}
