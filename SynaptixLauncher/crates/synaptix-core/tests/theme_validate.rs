//! Hostile-pack fixtures (R-T5). Each test builds a good pack, breaks exactly one rule,
//! and expects the matching rule key.
mod common;

use common::*;
use serde_json::json;
use synaptix_core::theme::validate::validate_pack;
use tempfile::tempdir;

fn good() -> (tempfile::TempDir, std::path::PathBuf) {
    let tmp = tempdir().unwrap();
    let dir = write_good_pack(tmp.path(), "test-pack");
    (tmp, dir)
}

#[test]
fn good_pack_is_accepted() {
    let (_t, dir) = good();
    let m = validate_pack(&dir).expect("good pack");
    assert_eq!(m.id, "test-pack");
}

#[test]
fn rejects_parent_traversal_in_manifest() {
    let (_t, dir) = good();
    edit_manifest(&dir, |m| m["assets"]["poster"] = json!("../secret.png"));
    assert_rule(validate_pack(&dir), "theme.path");
}

#[test]
fn rejects_absolute_drive_and_backslash_paths() {
    for bad in ["/etc/x.png", "C:/x.png", "assets\\poster.png", "assets//poster.png", "assets/con.png", "assets/x.png."] {
        let (_t, dir) = good();
        edit_manifest(&dir, |m| m["assets"]["poster"] = json!(bad));
        assert_rule(validate_pack(&dir), "theme.path");
    }
}

#[test]
fn rejects_css_import_and_remote_url() {
    for css in ["@import 'other.css';", ".a{background:url(https://evil.example/x.png)}", ".a{background:url(/abs.png)}"] {
        let (_t, dir) = good();
        put(&dir, "theme.css", css);
        assert_rule(validate_pack(&dir), "theme.css");
    }
}

#[test]
fn rejects_svg_with_active_content() {
    for svg in ["<svg><script>alert(1)</script></svg>", "<svg onload=\"x()\"></svg>", "<svg><a href=\"javascript:x\"/></svg>"] {
        let (_t, dir) = good();
        put(&dir, "assets/crest.svg", svg);
        assert_rule(validate_pack(&dir), "theme.svg");
    }
}

#[test]
fn rejects_oversize_file_and_oversize_pack() {
    let (_t, dir) = good();
    std::fs::write(dir.join("assets/poster.png"), vec![0u8; 24 * 1024 * 1024 + 1]).unwrap();
    assert_rule(validate_pack(&dir), "theme.size");

    let (_t2, dir2) = good();
    for i in 0..3 {
        std::fs::write(dir2.join(format!("assets/big{i}.png")), vec![0u8; 22 * 1024 * 1024]).unwrap();
    }
    assert_rule(validate_pack(&dir2), "theme.size");
}

#[test]
fn rejects_missing_token() {
    let (_t, dir) = good();
    put(&dir, "tokens.css", &tokens_css().replace("--gold:", "--not-gold:"));
    assert_rule(validate_pack(&dir), "theme.tokens");
}

#[test]
fn rejects_id_mismatch_and_bad_schema() {
    let (_t, dir) = good();
    edit_manifest(&dir, |m| m["id"] = json!("other-id"));
    assert_rule(validate_pack(&dir), "theme.id");

    let (_t2, dir2) = good();
    edit_manifest(&dir2, |m| m["schema"] = json!(2));
    assert_rule(validate_pack(&dir2), "theme.schema");
}

#[test]
fn rejects_code_and_unknown_file_types() {
    for name in ["theme.js", "run.exe", "page.html", "a.dll"] {
        let (_t, dir) = good();
        std::fs::write(dir.join(name), b"x").unwrap();
        assert_rule(validate_pack(&dir), "theme.ext");
    }
}

#[test]
fn rejects_unknown_manifest_field_and_missing_file() {
    let (_t, dir) = good();
    edit_manifest(&dir, |m| m["scripts"] = json!(["main.js"]));
    assert_rule(validate_pack(&dir), "theme.manifest");

    let (_t2, dir2) = good();
    std::fs::remove_file(dir2.join("assets/poster.png")).unwrap();
    assert_rule(validate_pack(&dir2), "theme.file");
}

#[test]
fn rejects_wrong_type_for_role() {
    let (_t, dir) = good();
    edit_manifest(&dir, |m| m["stylesheets"] = json!(["copy.json"]));
    assert_rule(validate_pack(&dir), "theme.ext");
}
