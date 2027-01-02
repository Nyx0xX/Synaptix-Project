use crate::types::{
    CanonicalRow, ClientTablePayload, CombineRecipe, CompileManifest, GapReport, IdLedgerEntry,
    ItemRecord, ServerTablePayload, SpriteAtlasMeta, StringEntry, StringTablePayload, TableMeta,
    TombstoneEntry, WebTablePayload,
};
use schemars::schema_for;
use std::fs;
use std::path::{Path, PathBuf};
use thiserror::Error;

#[derive(Debug, Error)]
pub enum SchemaError {
    #[error("I/O error writing schema {path}: {source}")]
    Io {
        path: PathBuf,
        #[source]
        source: std::io::Error,
    },
    #[error("JSON serialization error for {name}: {source}")]
    Serialize {
        name: String,
        #[source]
        source: serde_json::Error,
    },
}

/// Generates deterministic, LF-terminated JSON Schema (`*.schema.json`) files for
/// all canonical SynaptixData types into `out_dir`.
pub fn generate_json_schemas(out_dir: &Path) -> Result<Vec<PathBuf>, SchemaError> {
    fs::create_dir_all(out_dir).map_err(|source| SchemaError::Io {
        path: out_dir.to_path_buf(),
        source,
    })?;

    let entries: Vec<(&str, serde_json::Value)> = vec![
        (
            "canonical_row.schema.json",
            to_value("CanonicalRow", &schema_for!(CanonicalRow))?,
        ),
        (
            "table_meta.schema.json",
            to_value("TableMeta", &schema_for!(TableMeta))?,
        ),
        (
            "client_table_payload.schema.json",
            to_value("ClientTablePayload", &schema_for!(ClientTablePayload))?,
        ),
        (
            "server_table_payload.schema.json",
            to_value("ServerTablePayload", &schema_for!(ServerTablePayload))?,
        ),
        (
            "web_table_payload.schema.json",
            to_value("WebTablePayload", &schema_for!(WebTablePayload))?,
        ),
        (
            "item_record.schema.json",
            to_value("ItemRecord", &schema_for!(ItemRecord))?,
        ),
        (
            "combine_recipe.schema.json",
            to_value("CombineRecipe", &schema_for!(CombineRecipe))?,
        ),
        (
            "string_entry.schema.json",
            to_value("StringEntry", &schema_for!(StringEntry))?,
        ),
        (
            "string_table_payload.schema.json",
            to_value("StringTablePayload", &schema_for!(StringTablePayload))?,
        ),
        (
            "sprite_atlas_meta.schema.json",
            to_value("SpriteAtlasMeta", &schema_for!(SpriteAtlasMeta))?,
        ),
        (
            "id_ledger_entry.schema.json",
            to_value("IdLedgerEntry", &schema_for!(IdLedgerEntry))?,
        ),
        (
            "tombstone_entry.schema.json",
            to_value("TombstoneEntry", &schema_for!(TombstoneEntry))?,
        ),
        (
            "compile_manifest.schema.json",
            to_value("CompileManifest", &schema_for!(CompileManifest))?,
        ),
        (
            "gap_report.schema.json",
            to_value("GapReport", &schema_for!(GapReport))?,
        ),
    ];

    let mut written = Vec::with_capacity(entries.len());
    for (filename, value) in entries {
        let path = out_dir.join(filename);
        let mut text = serde_json::to_string_pretty(&value).map_err(|source| {
            SchemaError::Serialize {
                name: filename.to_string(),
                source,
            }
        })?;
        text.push('\n');
        fs::write(&path, text.as_bytes()).map_err(|source| SchemaError::Io {
            path: path.clone(),
            source,
        })?;
        written.push(path);
    }

    written.sort();
    Ok(written)
}

fn to_value<T: serde::Serialize>(name: &str, schema: &T) -> Result<serde_json::Value, SchemaError> {
    serde_json::to_value(schema).map_err(|source| SchemaError::Serialize {
        name: name.to_string(),
        source,
    })
}
