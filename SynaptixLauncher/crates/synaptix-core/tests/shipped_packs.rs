//! The packs that ship in `themes/` must themselves pass the loader.
use std::path::PathBuf;

use synaptix_core::theme::{discover, load};

fn themes_dir() -> PathBuf {
    PathBuf::from(env!("CARGO_MANIFEST_DIR")).join("../../themes")
}

#[test]
fn every_shipped_pack_validates() {
    let list = discover(&themes_dir());
    assert!(list.iter().any(|s| s.id == "ether-of-heaven"), "Episode 1 pack missing");
    for s in &list {
        assert!(s.valid, "{} rejected: {:?}", s.id, s.error);
    }
}

#[test]
fn episode_one_pack_is_complete() {
    let t = load(&themes_dir(), "ether-of-heaven").unwrap();
    assert_eq!(t.manifest.window.width, 1280);
    assert_eq!(t.manifest.shell, "ether-classic");
    assert!(t.copy.as_object().unwrap().contains_key("start.label"));
    assert_eq!(t.manifest.fonts.len(), 4);
}
