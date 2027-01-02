use crate::io_util::{
    discover_string_tables, discover_tables_recursive, load_string_table, load_table_meta_from_path,
    load_table_rows, write_atomic_bytes, write_atomic_lf,
};
use crate::validator::{check_brand_hygiene, validate_workspace};
use serde::{Deserialize, Serialize};
use std::collections::BTreeMap;
use std::fs;
use std::path::PathBuf;
use synaptix_data_schema::{
    encode_compiled_table, ClientRow, ClientTablePayload, CompileManifest, CompileTarget,
    CompiledArtifactEntry, ServerRow, ServerTablePayload, StringTablePayload, Visibility, WebRow,
    WebTablePayload,
};
use thiserror::Error;

#[derive(Debug, Error)]
pub enum CompileError {
    #[error("validation failed with {0} error(s): {1}")]
    ValidationFailed(usize, String),
    #[error("codec error: {0}")]
    Codec(#[from] synaptix_data_schema::CodecError),
    #[error("I/O error: {0}")]
    Io(#[from] std::io::Error),
    #[error("compile error: {0}")]
    Message(String),
}

#[derive(Debug, Clone)]
pub struct CompileOptions {
    pub data_dir: PathBuf,
    pub out_dir: PathBuf,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct CompileSummary {
    pub manifest: CompileManifest,
    pub client_files: usize,
    pub server_files: usize,
    pub web_files: usize,
    #[serde(default)]
    pub string_files: usize,
    pub total_bytes: usize,
}

/// Deterministically compiles `SynaptixData/tables/` (flat or `<domain>/` subfolders) and
/// `SynaptixData/strings/<locale>/` into separate `client/`, `server/`, and `web/` `SYXD`
/// (`MessagePack + zstd`) artifacts plus a timestamp-free `manifest.json`.
///
/// Strict physical projection guarantees:
/// - `ClientTablePayload` contains ONLY fields tagged `Visibility::Client`.
/// - `WebTablePayload` contains ONLY fields tagged `Visibility::Web`.
/// - `ServerTablePayload` contains all fields (`Client`, `Web`, `Server`, `Staff`, `Embargo`).
/// - Untagged fields default to `Visibility::Server` (deny-by-default).
pub fn compile_workspace(opts: &CompileOptions) -> Result<CompileSummary, CompileError> {
    let validation = validate_workspace(&opts.data_dir).map_err(CompileError::Message)?;
    if !validation.is_ok() {
        let preview = validation
            .errors
            .iter()
            .take(5)
            .map(|e| format!("[{}] {}", e.table, e.message))
            .collect::<Vec<_>>()
            .join("; ");
        return Err(CompileError::ValidationFailed(
            validation.errors.len(),
            preview,
        ));
    }

    let tables_dir = opts.data_dir.join("tables");
    let strings_dir = opts.data_dir.join("strings");
    let discovered = discover_tables_recursive(&tables_dir).map_err(CompileError::Message)?;
    let string_tables = discover_string_tables(&strings_dir).map_err(CompileError::Message)?;

    fs::create_dir_all(opts.out_dir.join("client"))?;
    fs::create_dir_all(opts.out_dir.join("server"))?;
    fs::create_dir_all(opts.out_dir.join("web"))?;

    let mut artifacts: Vec<CompiledArtifactEntry> = Vec::new();
    let mut client_files = 0usize;
    let mut server_files = 0usize;
    let mut web_files = 0usize;
    let mut string_files = 0usize;
    let mut total_bytes = 0usize;

    // `discovered` is a BTreeMap -> deterministic table iteration order.
    for (table_name, tbl) in &discovered {
        let meta = load_table_meta_from_path(&tbl.meta_path, table_name, tbl.domain.as_deref())
            .map_err(CompileError::Message)?;
        let rows = load_table_rows(&tbl.shards).map_err(CompileError::Message)?;

        let mut client_rows = Vec::with_capacity(rows.len());
        let mut web_rows = Vec::with_capacity(rows.len());
        let mut server_rows = Vec::with_capacity(rows.len());

        for row in &rows {
            let mut client_fields = BTreeMap::new();
            let mut web_fields = BTreeMap::new();
            let mut server_fields = BTreeMap::new();
            let mut visibility_map = BTreeMap::new();

            for (field_name, value) in &row.fields {
                let vis = meta.field_visibility(field_name);
                visibility_map.insert(field_name.clone(), vis);

                if vis.is_client_visible() {
                    client_fields.insert(field_name.clone(), value.clone());
                }
                if vis.is_web_visible() {
                    web_fields.insert(field_name.clone(), value.clone());
                }
                if vis.is_server_visible() {
                    server_fields.insert(field_name.clone(), value.clone());
                }
            }

            // Ensure any visibility-declared metadata is also recorded for server consumers.
            for (fname, fmeta) in &meta.fields {
                visibility_map
                    .entry(fname.clone())
                    .or_insert(fmeta.visibility);
            }

            client_rows.push(ClientRow {
                id: row.id,
                legacy_index: row.legacy_index,
                fields: client_fields,
            });
            web_rows.push(WebRow {
                id: row.id,
                fields: web_fields,
            });
            server_rows.push(ServerRow {
                id: row.id,
                legacy_index: row.legacy_index,
                fields: server_fields,
                extra_strings: row.extra_strings.clone(),
                visibility_map,
            });
        }

        // 1. Client target
        let client_payload = ClientTablePayload {
            table_name: table_name.clone(),
            schema_version: meta.schema_version,
            rows: client_rows,
        };
        let (client_bytes, client_uncomp, client_sha) =
            encode_compiled_table(CompileTarget::Client, &client_payload)?;
        let client_rel = format!("client/{table_name}.msgpack.zst");
        write_atomic_bytes(&opts.out_dir.join(&client_rel), &client_bytes)?;
        client_files += 1;
        total_bytes += client_bytes.len();
        artifacts.push(CompiledArtifactEntry {
            relative_path: client_rel,
            table: table_name.clone(),
            target: "client".to_string(),
            compressed_bytes: client_bytes.len(),
            uncompressed_bytes: client_uncomp,
            record_count: client_payload.rows.len(),
            sha256: client_sha,
        });

        // 2. Server target
        let server_payload = ServerTablePayload {
            table_name: table_name.clone(),
            schema_version: meta.schema_version,
            rows: server_rows,
        };
        let (server_bytes, server_uncomp, server_sha) =
            encode_compiled_table(CompileTarget::Server, &server_payload)?;
        let server_rel = format!("server/{table_name}.msgpack.zst");
        write_atomic_bytes(&opts.out_dir.join(&server_rel), &server_bytes)?;
        server_files += 1;
        total_bytes += server_bytes.len();
        artifacts.push(CompiledArtifactEntry {
            relative_path: server_rel,
            table: table_name.clone(),
            target: "server".to_string(),
            compressed_bytes: server_bytes.len(),
            uncompressed_bytes: server_uncomp,
            record_count: server_payload.rows.len(),
            sha256: server_sha,
        });

        // 3. Web target
        let web_payload = WebTablePayload {
            table_name: table_name.clone(),
            schema_version: meta.schema_version,
            rows: web_rows,
        };
        let (web_bytes, web_uncomp, web_sha) =
            encode_compiled_table(CompileTarget::Web, &web_payload)?;
        let web_rel = format!("web/{table_name}.msgpack.zst");
        write_atomic_bytes(&opts.out_dir.join(&web_rel), &web_bytes)?;
        web_files += 1;
        total_bytes += web_bytes.len();
        artifacts.push(CompiledArtifactEntry {
            relative_path: web_rel,
            table: table_name.clone(),
            target: "web".to_string(),
            compressed_bytes: web_bytes.len(),
            uncompressed_bytes: web_uncomp,
            record_count: web_payload.rows.len(),
            sha256: web_sha,
        });
    }

    // 4. Localized string tables (`strings/<locale>/<TableName>.jsonl` -> client + web)
    for st in &string_tables {
        let entries = load_string_table(&st.path).map_err(CompileError::Message)?;
        let payload = StringTablePayload {
            locale: st.locale.clone(),
            table_name: st.table_name.clone(),
            schema_version: 1,
            entries,
        };

        let (c_bytes, c_uncomp, c_sha) = encode_compiled_table(CompileTarget::Client, &payload)?;
        let c_rel = format!("client/strings/{}/{}.msgpack.zst", st.locale, st.table_name);
        write_atomic_bytes(&opts.out_dir.join(&c_rel), &c_bytes)?;
        string_files += 1;
        total_bytes += c_bytes.len();
        artifacts.push(CompiledArtifactEntry {
            relative_path: c_rel,
            table: format!("strings/{}/{}", st.locale, st.table_name),
            target: "client".to_string(),
            compressed_bytes: c_bytes.len(),
            uncompressed_bytes: c_uncomp,
            record_count: payload.entries.len(),
            sha256: c_sha,
        });

        let (w_bytes, w_uncomp, w_sha) = encode_compiled_table(CompileTarget::Web, &payload)?;
        let w_rel = format!("web/strings/{}/{}.msgpack.zst", st.locale, st.table_name);
        write_atomic_bytes(&opts.out_dir.join(&w_rel), &w_bytes)?;
        string_files += 1;
        total_bytes += w_bytes.len();
        artifacts.push(CompiledArtifactEntry {
            relative_path: w_rel,
            table: format!("strings/{}/{}", st.locale, st.table_name),
            target: "web".to_string(),
            compressed_bytes: w_bytes.len(),
            uncompressed_bytes: w_uncomp,
            record_count: payload.entries.len(),
            sha256: w_sha,
        });
    }

    artifacts.sort_by(|a, b| a.relative_path.cmp(&b.relative_path));

    let manifest = CompileManifest {
        schema_version: 1,
        format: "syxd-msgpack-zstd-v1".to_string(),
        product: "Reforged Faith Online".to_string(),
        engine: "Synaptix".to_string(),
        artifacts,
    };

    let mut manifest_json =
        serde_json::to_string_pretty(&manifest).map_err(|e| CompileError::Message(e.to_string()))?;
    manifest_json.push('\n');
    check_brand_hygiene(&manifest_json).map_err(CompileError::Message)?;
    write_atomic_lf(&opts.out_dir.join("manifest.json"), &manifest_json)?;

    Ok(CompileSummary {
        manifest,
        client_files,
        server_files,
        web_files,
        string_files,
        total_bytes,
    })
}

/// Helper for tests and GUI to verify whether any visibility tag in a table is non-default.
pub fn count_visible_fields(fields: &BTreeMap<String, Visibility>, target: CompileTarget) -> usize {
    fields
        .values()
        .filter(|v| match target {
            CompileTarget::Client => v.is_client_visible(),
            CompileTarget::Web => v.is_web_visible(),
            CompileTarget::Server => v.is_server_visible(),
        })
        .count()
}
