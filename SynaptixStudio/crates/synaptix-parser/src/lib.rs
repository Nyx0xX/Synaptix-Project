//! Synaptix engine: opens RF Online .edf/.dat data files as editable tables
//! and writes them back byte-exact.
//!
//! The row buffers read from disk are the source of truth. Schemas are a lens
//! over those bytes; only fields the user edits are ever re-encoded, so every
//! byte the editor doesn't understand (padding, trailing string garbage,
//! unknown blocks) survives a save unchanged.

pub mod assets;
pub mod codec;
pub mod doc;
pub mod edf;
pub mod encoding;
pub mod extended_importer;
pub mod ffi;
pub mod formula;
pub mod health;
pub mod inspector;
pub mod item_importer;
pub mod item_version;
pub mod joins;
pub mod layout;
pub mod links;
pub mod localize;
pub mod nested;
pub mod query;
pub mod rich;
pub mod schema;
pub mod stream;
pub mod workbook;
pub mod workbook_api;
pub mod workspace;
pub mod xlsx;

pub(crate) mod embedded {
    include!(concat!(env!("OUT_DIR"), "/embedded_data.rs"));
}
