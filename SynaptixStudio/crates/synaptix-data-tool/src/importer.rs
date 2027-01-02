use crate::gaps::{default_known_gaps, is_placeholder_column};
use crate::io_util::{
    read_jsonl, remove_flat_table_files, save_string_table, save_table_meta,
    save_table_rows_sharded, save_table_rows_sharded_in_domain, write_atomic_lf,
    write_jsonl_atomic, DEFAULT_MAX_SHARD_BYTES,
};
use serde::{Deserialize, Serialize};
use serde_json::Value;
use std::collections::{BTreeMap, BTreeSet};
use std::fs;
use std::io;
use std::path::{Path, PathBuf};
use std::time::Instant;
use synaptix_data_schema::{
    canonical_table_name, classify_legacy_string_table, classify_table_domain, collapse_row_fields,
    default_field_visibility, detect_array_rules, CanonicalRow, FieldMeta, GapReport,
    IdLedgerEntry, LegacyIndex, LegacyStringKind, RecordId, StringEntry, TableMeta, TombstoneEntry,
    Visibility,
};
use synaptix_parser::codec::Kind;
use synaptix_parser::doc::Document;
use synaptix_parser::schema::Registry;
use thiserror::Error;

#[derive(Debug, Error)]
pub enum ImportError {
    #[error("I/O error: {0}")]
    Io(#[from] std::io::Error),
    #[error("import error: {0}")]
    Message(String),
}

struct IdAllocator {
    used: BTreeSet<u64>,
    next: u64,
}

impl IdAllocator {
    fn new(ledger: &[IdLedgerEntry], tombstones: &[TombstoneEntry]) -> Self {
        let mut used = BTreeSet::new();
        let mut max_id = 0u64;
        for entry in ledger {
            let id = entry.id.get();
            used.insert(id);
            max_id = max_id.max(id);
        }
        for tomb in tombstones {
            let id = tomb.id.get();
            used.insert(id);
            max_id = max_id.max(id);
        }
        Self {
            used,
            next: max_id.saturating_add(1).max(1),
        }
    }

    fn allocate(&mut self) -> RecordId {
        while self.used.contains(&self.next) {
            self.next = self.next.saturating_add(1);
        }
        let id = self.next;
        self.used.insert(id);
        self.next = self.next.saturating_add(1);
        RecordId(id)
    }
}

#[derive(Debug, Clone)]
pub struct ImportOptions {
    pub source_dir: PathBuf,
    pub out_dir: PathBuf,
    pub source_version: String,
    pub dry_run: bool,
    pub max_shard_bytes: usize,
    /// Emit concise progress and timing lines to stderr (stdout remains pure JSON).
    pub progress: bool,
}

impl ImportOptions {
    pub fn new(source_dir: PathBuf, out_dir: PathBuf, source_version: impl Into<String>) -> Self {
        Self {
            source_dir,
            out_dir,
            source_version: source_version.into(),
            dry_run: false,
            max_shard_bytes: DEFAULT_MAX_SHARD_BYTES,
            progress: false,
        }
    }
}

#[derive(Debug, Clone, Default, Serialize, Deserialize)]
pub struct ImportSummary {
    pub tables_imported: usize,
    pub rows_imported: usize,
    pub duplicate_codes_preserved: usize,
    pub shards_written: usize,
    pub estimated_bytes: usize,
    #[serde(default)]
    pub elapsed_ms: u64,
    pub skipped_files: Vec<String>,
    pub gaps: Option<GapReport>,
    pub dry_run: bool,
}

/// Synthetic column definition for deterministic unit tests and programmatic import.
#[derive(Debug, Clone)]
pub struct SyntheticColumn {
    pub name: String,
    pub field_type: String,
    pub visibility: Visibility,
    pub default_value: Option<Value>,
}

/// Synthetic legacy-shaped table input for lossless round-trip and duplicate-code testing.
#[derive(Debug, Clone)]
pub struct SyntheticTable {
    pub table_name: String,
    pub source_version: String,
    pub columns: Vec<SyntheticColumn>,
    pub rows: Vec<BTreeMap<String, Value>>,
}

/// Strictly read-only importer for legacy `.edf` and `.dat` files.
///
/// Uses ONLY `Registry::load_embedded()` and `Document::open()` — NEVER calls any
/// legacy writer (`save*`, `migrate*`, `fix*`).
pub fn import_legacy_directory(opts: &ImportOptions) -> Result<ImportSummary, ImportError> {
    let started = Instant::now();
    if !opts.source_dir.is_dir() {
        return Err(ImportError::Message(format!(
            "source directory does not exist: {}",
            opts.source_dir.display()
        )));
    }

    let (registry, _schema_warnings) = Registry::load_embedded();
    let registry_dir = opts.out_dir.join("registry");
    let tables_dir = opts.out_dir.join("tables");

    let mut ledger: Vec<IdLedgerEntry> =
        read_jsonl(&registry_dir.join("id_ledger.jsonl")).map_err(ImportError::Message)?;
    let tombstones: Vec<TombstoneEntry> =
        read_jsonl(&registry_dir.join("tombstones.jsonl")).map_err(ImportError::Message)?;

    // Map (table_name, legacy_index) -> existing permanent RecordId for stable re-imports.
    let mut existing_map: BTreeMap<(String, u32), RecordId> = BTreeMap::new();
    for entry in &ledger {
        if let Some(li) = entry.legacy_index {
            existing_map.insert((entry.table.clone(), li), entry.id);
        }
    }
    let mut id_alloc = IdAllocator::new(&ledger, &tombstones);

    let mut legacy_files = Vec::new();
    collect_legacy_files(&opts.source_dir, &mut legacy_files)?;
    legacy_files.sort();

    let total_files = legacy_files.len();
    if opts.progress {
        let mode = if opts.dry_run { "dry-run" } else { "import" };
        eprintln!(
            "[synaptix-data] Starting {mode} from {} ({total_files} legacy files, v{})...",
            opts.source_dir.display(),
            opts.source_version,
        );
    }

    let mut summary = ImportSummary {
        dry_run: opts.dry_run,
        ..ImportSummary::default()
    };
    let mut gaps = default_known_gaps();
    let mut observed_nditem_empty_names = 0usize;
    let mut observed_skillforce_placeholders = 0usize;
    let mut last_log = started;

    for (file_idx, file_path) in legacy_files.iter().enumerate() {
        let fname = file_path
            .file_name()
            .and_then(|n| n.to_str())
            .unwrap_or_default();
        let fname_lower = fname.to_ascii_lowercase();

        // Known Gap GAP-005: MountItem.dat has no server schema.
        if fname_lower == "mountitem.dat" {
            summary.skipped_files.push(format!(
                "{fname} (GAP-005: no server schema in schemas/server/)"
            ));
            continue;
        }

        let doc = match Document::open(file_path, &registry) {
            Ok(d) => d,
            Err(err) => {
                summary.skipped_files.push(format!("{fname}: {err}"));
                continue;
            }
        };

        let file_stem = file_path
            .file_stem()
            .and_then(|s| s.to_str())
            .unwrap_or("Unknown");

        for (tbl_idx, table) in doc.tables.iter().enumerate() {
            let clean_tbl_name = sanitize_table_name(file_stem, &table.name, tbl_idx, doc.tables.len());

            // Count placeholder columns for SkillForce gap honesty.
            if fname_lower.contains("skillforce") {
                for col in &table.cols {
                    if is_placeholder_column(&col.name) {
                        observed_skillforce_placeholders += 1;
                    }
                }
            }

            let col_names: Vec<String> = table.cols.iter().map(|c| c.name.clone()).collect();
            let array_rules = detect_array_rules(&col_names);

            let mut fields_meta: BTreeMap<String, FieldMeta> = BTreeMap::new();
            let collapsed_col_set: BTreeSet<&str> = array_rules
                .iter()
                .flat_map(|r| r.legacy_columns.iter().map(String::as_str))
                .collect();

            for col in &table.cols {
                if collapsed_col_set.contains(col.name.as_str()) {
                    continue;
                }
                let default_val = default_value_for_kind(col.ty.kind);
                fields_meta.insert(
                    col.name.clone(),
                    FieldMeta {
                        name: col.name.clone(),
                        visibility: Visibility::Server, // Strict deny-by-default!
                        field_type: col.ty.label.clone(),
                        default_value: Some(default_val),
                        array_collapse: None,
                    },
                );
            }
            for rule in &array_rules {
                fields_meta.insert(
                    rule.array_field.clone(),
                    FieldMeta {
                        name: rule.array_field.clone(),
                        visibility: Visibility::Server,
                        field_type: "array".to_string(),
                        default_value: None,
                        array_collapse: Some(rule.clone()),
                    },
                );
            }

            let table_meta = TableMeta {
                table_name: clean_tbl_name.clone(),
                domain: None,
                source_legacy_table: Some(format!("{fname}::{}", table.name)),
                source_legacy_tables: Vec::new(),
                schema_version: 1,
                fields: fields_meta,
                array_rules: array_rules.clone(),
            };

            let row_count = table.count();
            let mut canonical_rows = Vec::with_capacity(row_count);
            let mut seen_codes: BTreeSet<String> = BTreeSet::new();
            let mut cell_buf = String::new();

            for r in 0..row_count {
                let legacy_idx = r as u32;
                let mut raw_fields: BTreeMap<String, Value> = BTreeMap::new();
                let mut row_code: Option<String> = None;

                for (c, col) in table.cols.iter().enumerate() {
                    cell_buf.clear();
                    table.cell_text(r, c, &mut cell_buf);

                    if fname_lower.contains("nditem")
                        && col.name.eq_ignore_ascii_case("name")
                        && cell_buf.trim().is_empty()
                    {
                        observed_nditem_empty_names += 1;
                    }

                    if col.name.eq_ignore_ascii_case("code") && !cell_buf.is_empty() {
                        row_code = Some(cell_buf.clone());
                    }

                    let val = parse_typed_cell(&cell_buf, col.ty.kind);
                    let default_val = default_value_for_kind(col.ty.kind);
                    // Omit default values to keep JSONL compact while TableMeta records defaults.
                    if val != default_val {
                        raw_fields.insert(col.name.clone(), val);
                    }
                }

                if let Some(ref code) = row_code {
                    if !seen_codes.insert(code.clone()) {
                        summary.duplicate_codes_preserved += 1;
                    }
                }

                let collapsed_fields = collapse_row_fields(&raw_fields, &array_rules);

                let id = if let Some(&existing_id) =
                    existing_map.get(&(clean_tbl_name.clone(), legacy_idx))
                {
                    existing_id
                } else {
                    let allocated = id_alloc.allocate();
                    existing_map.insert((clean_tbl_name.clone(), legacy_idx), allocated);
                    ledger.push(IdLedgerEntry {
                        id: allocated,
                        table: clean_tbl_name.clone(),
                        legacy_index: Some(legacy_idx),
                        source_version: opts.source_version.clone(),
                        legacy_code: row_code.clone(),
                    });
                    allocated
                };

                let mut extra_strings = BTreeMap::new();
                for (ei, extra_col) in table.extra.iter().enumerate() {
                    let text = table.extra_text(ei, r);
                    if !text.is_empty() {
                        extra_strings.insert(extra_col.name.clone(), text.to_string());
                    }
                }

                let mut row = CanonicalRow::new(id, LegacyIndex::some(legacy_idx));
                row.fields = collapsed_fields;
                row.extra_strings = extra_strings;
                canonical_rows.push(row);
            }

            canonical_rows.sort_by_key(|r| r.id);

            let (shard_count, byte_count) = if opts.dry_run {
                estimate_sharded_size(&canonical_rows, opts.max_shard_bytes)
                    .map_err(ImportError::Message)?
            } else {
                save_table_meta(&tables_dir, &table_meta).map_err(ImportError::Message)?;
                let (paths, bytes) = save_table_rows_sharded(
                    &tables_dir,
                    &clean_tbl_name,
                    &canonical_rows,
                    opts.max_shard_bytes,
                )
                .map_err(ImportError::Message)?;
                (paths.len(), bytes)
            };

            summary.tables_imported += 1;
            summary.rows_imported += canonical_rows.len();
            summary.shards_written += shard_count;
            summary.estimated_bytes += byte_count;
        }

        if opts.progress
            && ((file_idx + 1).is_multiple_of(10)
                || file_idx + 1 == total_files
                || last_log.elapsed().as_millis() >= 500)
        {
            last_log = Instant::now();
            eprintln!(
                "[synaptix-data] [{}/{}] {} | tables={} rows={} skipped={} elapsed={}ms",
                file_idx + 1,
                total_files,
                fname,
                summary.tables_imported,
                summary.rows_imported,
                summary.skipped_files.len(),
                started.elapsed().as_millis(),
            );
        }
    }

    // Update gap counts honestly if observed during import.
    if observed_nditem_empty_names > 0 {
        if let Some(g) = gaps.gaps.iter_mut().find(|g| g.id == "GAP-001") {
            g.affected_count = observed_nditem_empty_names;
        }
    }
    if observed_skillforce_placeholders > 0 {
        if let Some(g) = gaps.gaps.iter_mut().find(|g| g.id == "GAP-004") {
            g.affected_count = observed_skillforce_placeholders;
        }
    }

    if !opts.dry_run {
        ledger.sort_by_key(|e| e.id);
        write_jsonl_atomic(&registry_dir.join("id_ledger.jsonl"), &ledger)
            .map_err(ImportError::Message)?;
        let mut gaps_json =
            serde_json::to_string_pretty(&gaps).map_err(|e| ImportError::Message(e.to_string()))?;
        gaps_json.push('\n');
        write_atomic_lf(&registry_dir.join("gaps_report.json"), &gaps_json)?;
    }

    summary.elapsed_ms = u64::try_from(started.elapsed().as_millis()).unwrap_or(u64::MAX);
    if opts.progress {
        let mode = if opts.dry_run { "Dry-run" } else { "Import" };
        eprintln!(
            "[synaptix-data] {mode} finished in {}ms: {} tables, {} rows, {} duplicate codes, {} shards, {} bytes ({} skipped).",
            summary.elapsed_ms,
            summary.tables_imported,
            summary.rows_imported,
            summary.duplicate_codes_preserved,
            summary.shards_written,
            summary.estimated_bytes,
            summary.skipped_files.len(),
        );
    }
    summary.gaps = Some(gaps);
    Ok(summary)
}

/// Imports a synthetic legacy-shaped table into `out_dir` using the exact same ID ledger,
/// tombstone protection, default omission, array collapsing, and sharded JSONL writer
/// as the legacy binary importer.
pub fn import_synthetic_table(
    table: &SyntheticTable,
    out_dir: &Path,
    dry_run: bool,
    max_shard_bytes: usize,
) -> Result<ImportSummary, ImportError> {
    let started = Instant::now();
    let registry_dir = out_dir.join("registry");
    let tables_dir = out_dir.join("tables");

    let mut ledger: Vec<IdLedgerEntry> =
        read_jsonl(&registry_dir.join("id_ledger.jsonl")).map_err(ImportError::Message)?;
    let tombstones: Vec<TombstoneEntry> =
        read_jsonl(&registry_dir.join("tombstones.jsonl")).map_err(ImportError::Message)?;

    let mut existing_map: BTreeMap<(String, u32), RecordId> = BTreeMap::new();
    for entry in &ledger {
        if let Some(li) = entry.legacy_index {
            existing_map.insert((entry.table.clone(), li), entry.id);
        }
    }
    let mut id_alloc = IdAllocator::new(&ledger, &tombstones);

    let col_names: Vec<String> = table.columns.iter().map(|c| c.name.clone()).collect();
    let array_rules = detect_array_rules(&col_names);
    let collapsed_col_set: BTreeSet<&str> = array_rules
        .iter()
        .flat_map(|r| r.legacy_columns.iter().map(String::as_str))
        .collect();

    let mut defaults_by_col: BTreeMap<&str, Value> = BTreeMap::new();
    let mut fields_meta: BTreeMap<String, FieldMeta> = BTreeMap::new();
    for col in &table.columns {
        if let Some(ref def) = col.default_value {
            defaults_by_col.insert(col.name.as_str(), def.clone());
        }
        if collapsed_col_set.contains(col.name.as_str()) {
            continue;
        }
        fields_meta.insert(
            col.name.clone(),
            FieldMeta {
                name: col.name.clone(),
                visibility: col.visibility,
                field_type: col.field_type.clone(),
                default_value: col.default_value.clone(),
                array_collapse: None,
            },
        );
    }
    for rule in &array_rules {
        // Inherit visibility if all collapsed columns share the same visibility; otherwise Server.
        let mut vis: Option<Visibility> = None;
        let mut uniform = true;
        for legacy_col in &rule.legacy_columns {
            if let Some(c) = table.columns.iter().find(|c| &c.name == legacy_col) {
                match vis {
                    None => vis = Some(c.visibility),
                    Some(v) if v != c.visibility => uniform = false,
                    _ => {}
                }
            }
        }
        fields_meta.insert(
            rule.array_field.clone(),
            FieldMeta {
                name: rule.array_field.clone(),
                visibility: if uniform {
                    vis.unwrap_or(Visibility::Server)
                } else {
                    Visibility::Server
                },
                field_type: "array".to_string(),
                default_value: None,
                array_collapse: Some(rule.clone()),
            },
        );
    }

    let table_meta = TableMeta {
        table_name: table.table_name.clone(),
        domain: None,
        source_legacy_table: Some(format!("synthetic::{}", table.table_name)),
        source_legacy_tables: Vec::new(),
        schema_version: 1,
        fields: fields_meta,
        array_rules: array_rules.clone(),
    };

    let mut canonical_rows = Vec::with_capacity(table.rows.len());
    let mut seen_codes: BTreeSet<String> = BTreeSet::new();
    let mut duplicate_codes_preserved = 0usize;

    for (idx, raw_row) in table.rows.iter().enumerate() {
        let legacy_idx = idx as u32;
        let mut filtered: BTreeMap<String, Value> = BTreeMap::new();
        let mut row_code: Option<String> = None;

        for (k, v) in raw_row {
            if k.eq_ignore_ascii_case("code") {
                if let Some(s) = v.as_str() {
                    if !s.is_empty() {
                        row_code = Some(s.to_string());
                    }
                }
            }
            if let Some(def) = defaults_by_col.get(k.as_str()) {
                if def == v {
                    continue;
                }
            }
            filtered.insert(k.clone(), v.clone());
        }

        if let Some(ref code) = row_code {
            if !seen_codes.insert(code.clone()) {
                duplicate_codes_preserved += 1;
            }
        }

        let collapsed = collapse_row_fields(&filtered, &array_rules);
        let id = if let Some(&existing_id) =
            existing_map.get(&(table.table_name.clone(), legacy_idx))
        {
            existing_id
        } else {
            let allocated = id_alloc.allocate();
            existing_map.insert((table.table_name.clone(), legacy_idx), allocated);
            ledger.push(IdLedgerEntry {
                id: allocated,
                table: table.table_name.clone(),
                legacy_index: Some(legacy_idx),
                source_version: table.source_version.clone(),
                legacy_code: row_code,
            });
            allocated
        };

        let mut row = CanonicalRow::new(id, LegacyIndex::some(legacy_idx));
        row.fields = collapsed;
        canonical_rows.push(row);
    }

    canonical_rows.sort_by_key(|r| r.id);

    let (shards_written, estimated_bytes) = if dry_run {
        estimate_sharded_size(&canonical_rows, max_shard_bytes).map_err(ImportError::Message)?
    } else {
        save_table_meta(&tables_dir, &table_meta).map_err(ImportError::Message)?;
        let (paths, bytes) = save_table_rows_sharded(
            &tables_dir,
            &table.table_name,
            &canonical_rows,
            max_shard_bytes,
        )
        .map_err(ImportError::Message)?;
        ledger.sort_by_key(|e| e.id);
        write_jsonl_atomic(&registry_dir.join("id_ledger.jsonl"), &ledger)
            .map_err(ImportError::Message)?;
        (paths.len(), bytes)
    };

    Ok(ImportSummary {
        tables_imported: 1,
        rows_imported: canonical_rows.len(),
        duplicate_codes_preserved,
        shards_written,
        estimated_bytes,
        elapsed_ms: u64::try_from(started.elapsed().as_millis()).unwrap_or(u64::MAX),
        skipped_files: Vec::new(),
        gaps: Some(default_known_gaps()),
        dry_run,
    })
}

fn collect_legacy_files(dir: &Path, out: &mut Vec<PathBuf>) -> io::Result<()> {
    for entry in fs::read_dir(dir)? {
        let entry = entry?;
        let path = entry.path();
        if path.is_dir() {
            collect_legacy_files(&path, out)?;
        } else if path.is_file() {
            let ext = path
                .extension()
                .and_then(|e| e.to_str())
                .map(str::to_ascii_lowercase);
            if matches!(ext.as_deref(), Some("edf" | "dat")) {
                out.push(path);
            }
        }
    }
    Ok(())
}

fn sanitize_table_name(file_stem: &str, table_name: &str, idx: usize, total: usize) -> String {
    let raw = if total <= 1 || table_name.is_empty() || table_name.eq_ignore_ascii_case(file_stem) {
        file_stem.to_string()
    } else {
        format!("{file_stem}_{table_name}")
    };
    let clean: String = raw
        .chars()
        .map(|c| {
            if c.is_ascii_alphanumeric() || c == '_' || c == '-' {
                c
            } else {
                '_'
            }
        })
        .collect();
    if clean.is_empty() {
        format!("Table_{idx}")
    } else {
        clean
    }
}

fn default_value_for_kind(kind: Kind) -> Value {
    match kind {
        Kind::I8 | Kind::U8 | Kind::I16 | Kind::U16 | Kind::I32 | Kind::U32 | Kind::U64 => {
            Value::from(0)
        }
        Kind::F32 | Kind::F64 => Value::from(0.0),
        Kind::Str | Kind::Text | Kind::Code | Kind::Hex | Kind::Xeh | Kind::Nibbles | Kind::Raw => {
            Value::String(String::new())
        }
    }
}

fn parse_typed_cell(text: &str, kind: Kind) -> Value {
    match kind {
        Kind::I8 | Kind::I16 | Kind::I32 => text
            .trim()
            .parse::<i64>()
            .map(Value::from)
            .unwrap_or_else(|_| Value::String(text.to_string())),
        Kind::U8 | Kind::U16 | Kind::U32 | Kind::U64 => text
            .trim()
            .parse::<u64>()
            .map(Value::from)
            .unwrap_or_else(|_| Value::String(text.to_string())),
        Kind::F32 | Kind::F64 => text
            .trim()
            .parse::<f64>()
            .ok()
            .filter(|v| v.is_finite())
            .map(Value::from)
            .unwrap_or_else(|| Value::String(text.to_string())),
        // Preserve variable-length Text and fixed Str verbatim with zero truncation.
        Kind::Str | Kind::Text | Kind::Code | Kind::Hex | Kind::Xeh | Kind::Nibbles | Kind::Raw => {
            Value::String(text.to_string())
        }
    }
}

fn estimate_sharded_size(
    rows: &[CanonicalRow],
    max_shard_bytes: usize,
) -> Result<(usize, usize), String> {
    let cap = max_shard_bytes.max(1024);
    let mut shards = 1usize;
    let mut current = 0usize;
    let mut total = 0usize;
    for row in rows {
        let line = serde_json::to_string(row).map_err(|e| e.to_string())?;
        let line_len = line.len() + 1;
        if current > 0 && current + line_len > cap {
            shards += 1;
            current = 0;
        }
        current += line_len;
        total += line_len;
    }
    Ok((shards, total))
}

// ---------------------------------------------------------------------------
// ADR-0001 Phase 2: Canonical Unification (Client + Server + Localized Strings)
// ---------------------------------------------------------------------------

#[derive(Debug, Clone)]
pub struct UnifyOptions {
    pub source_client_dir: PathBuf,
    pub source_server_dir: PathBuf,
    pub out_dir: PathBuf,
    pub source_version: String,
    pub locale: String,
    pub dry_run: bool,
    pub max_shard_bytes: usize,
    pub progress: bool,
}

impl UnifyOptions {
    pub fn new(
        source_client_dir: PathBuf,
        source_server_dir: PathBuf,
        out_dir: PathBuf,
        source_version: impl Into<String>,
    ) -> Self {
        Self {
            source_client_dir,
            source_server_dir,
            out_dir,
            source_version: source_version.into(),
            locale: "en-ph".to_string(),
            dry_run: false,
            max_shard_bytes: DEFAULT_MAX_SHARD_BYTES,
            progress: false,
        }
    }
}

#[derive(Debug, Clone, Default, Serialize, Deserialize)]
pub struct UnifySummary {
    pub canonical_tables: usize,
    pub merged_pairs: usize,
    pub unmapped_tables: usize,
    pub rows_imported: usize,
    pub duplicate_codes_preserved: usize,
    pub string_tables_written: usize,
    pub string_entries_written: usize,
    pub shards_written: usize,
    pub estimated_bytes: usize,
    #[serde(default)]
    pub elapsed_ms: u64,
    pub skipped_files: Vec<String>,
    pub gaps: Option<GapReport>,
    pub dry_run: bool,
}

/// Synthetic localized string row for testing Phase 2 string extraction and compilation.
#[derive(Debug, Clone)]
pub struct SyntheticStringRow {
    pub legacy_index: u32,
    pub field_path: String,
    pub text: String,
}

/// Synthetic Client + Server + Strings unification input for deterministic Phase 2 tests.
#[derive(Debug, Clone)]
pub struct SyntheticUnifyInput {
    pub canonical_table: String,
    pub source_version: String,
    pub locale: String,
    pub client_table: Option<SyntheticTable>,
    pub server_table: Option<SyntheticTable>,
    pub strings: Vec<SyntheticStringRow>,
}

#[derive(Debug, Clone)]
struct StagedColumn {
    name: String,
    field_type: String,
    default_value: Option<Value>,
    from_client: bool,
    from_server: bool,
    explicit_visibility: Option<Visibility>,
}

#[derive(Debug, Clone, Default)]
struct StagedTableSide {
    source_label: String,
    columns: Vec<(String, String, Option<Value>, Option<Visibility>)>,
    rows: BTreeMap<u32, BTreeMap<String, Value>>,
    extra_strings: BTreeMap<u32, BTreeMap<String, String>>,
}

#[derive(Debug, Clone, Default)]
struct StagedCanonicalTable {
    client: Option<StagedTableSide>,
    server: Option<StagedTableSide>,
}

#[derive(Debug, Clone)]
struct PendingLegacyString {
    legacy_index: u32,
    field_path: String,
    text: String,
    priority: u8,
}

/// Unifies read-only legacy Client (`.edf`) and Server (`.dat`) directories into canonical
/// ADR-0001 Phase 2 domain subfolders (`tables/<domain>/<Table>.{jsonl,meta.json}`) and
/// `RecordId`-keyed localized string tables (`strings/<locale>/<Table>.jsonl`).
///
/// Key invariants:
/// - Joins Client + Server rows strictly by `legacy_index` (NEVER by `code`, preserving 46 duplicates).
/// - Preserves 100% of unique columns from both sides with zero data loss.
/// - Applies strict deny-by-default `Visibility` (`Server` for drop rates, RNG, AI, formulas,
///   anti-cheat, GM/staff, placeholders, and server-only columns; `Client` for safe client columns).
/// - Keeps unmapped tables intact inside their assigned domain folder.
pub fn unify_legacy_directories(opts: &UnifyOptions) -> Result<UnifySummary, ImportError> {
    let started = Instant::now();
    if !opts.source_client_dir.is_dir() {
        return Err(ImportError::Message(format!(
            "client source directory does not exist: {}",
            opts.source_client_dir.display()
        )));
    }
    if !opts.source_server_dir.is_dir() {
        return Err(ImportError::Message(format!(
            "server source directory does not exist: {}",
            opts.source_server_dir.display()
        )));
    }

    let (registry, _schema_warnings) = Registry::load_embedded();
    let registry_dir = opts.out_dir.join("registry");
    let tables_dir = opts.out_dir.join("tables");
    let strings_dir = opts.out_dir.join("strings");

    let mut ledger: Vec<IdLedgerEntry> =
        read_jsonl(&registry_dir.join("id_ledger.jsonl")).map_err(ImportError::Message)?;
    let tombstones: Vec<TombstoneEntry> =
        read_jsonl(&registry_dir.join("tombstones.jsonl")).map_err(ImportError::Message)?;

    let mut existing_map: BTreeMap<(String, u32), RecordId> = BTreeMap::new();
    for entry in &ledger {
        if let Some(li) = entry.legacy_index {
            existing_map.insert((entry.table.clone(), li), entry.id);
        }
    }
    let mut id_alloc = IdAllocator::new(&ledger, &tombstones);

    let mut summary = UnifySummary {
        dry_run: opts.dry_run,
        ..UnifySummary::default()
    };
    let mut gaps = default_known_gaps();
    let mut observed_nditem_empty_names = 0usize;
    let mut observed_skillforce_placeholders = 0usize;

    let mut staged: BTreeMap<String, StagedCanonicalTable> = BTreeMap::new();
    let mut pending_strings: BTreeMap<String, Vec<PendingLegacyString>> = BTreeMap::new();
    let mut orphan_string_sides: BTreeMap<String, StagedTableSide> = BTreeMap::new();

    if opts.progress {
        let mode = if opts.dry_run { "dry-run unify" } else { "unify" };
        eprintln!(
            "[synaptix-data] Starting {mode} (client={}, server={}, locale={})...",
            opts.source_client_dir.display(),
            opts.source_server_dir.display(),
            opts.locale
        );
    }

    // 1. Read Server directory first, then Client directory (strictly read-only).
    for (is_client, dir) in [
        (false, &opts.source_server_dir),
        (true, &opts.source_client_dir),
    ] {
        let mut files = Vec::new();
        collect_legacy_files(dir, &mut files)?;
        files.sort();

        for file_path in files {
            let fname = file_path
                .file_name()
                .and_then(|n| n.to_str())
                .unwrap_or_default();
            let fname_lower = fname.to_ascii_lowercase();

            if fname_lower == "mountitem.dat" {
                summary.skipped_files.push(format!(
                    "{fname} (GAP-005: no server schema in schemas/server/)"
                ));
                continue;
            }

            let doc = match Document::open(&file_path, &registry) {
                Ok(d) => d,
                Err(err) => {
                    summary.skipped_files.push(format!("{fname}: {err}"));
                    continue;
                }
            };

            let file_stem = file_path
                .file_stem()
                .and_then(|s| s.to_str())
                .unwrap_or("Unknown");

            for (tbl_idx, table) in doc.tables.iter().enumerate() {
                let clean_name =
                    sanitize_table_name(file_stem, &table.name, tbl_idx, doc.tables.len());

                if fname_lower.contains("skillforce") {
                    for col in &table.cols {
                        if is_placeholder_column(&col.name) {
                            observed_skillforce_placeholders += 1;
                        }
                    }
                }

                // Check if this is a localized string table (ND* or *_str).
                if let Some(str_map) = classify_legacy_string_table(&clean_name) {
                    let side = extract_staged_side(
                        table,
                        &format!("{fname}::{}", table.name),
                        fname_lower.contains("nditem"),
                        &mut observed_nditem_empty_names,
                    );
                    let extracted = extract_strings_from_side(&side, str_map.kind);
                    pending_strings
                        .entry(str_map.target_table.clone())
                        .or_default()
                        .extend(extracted);
                    orphan_string_sides.entry(clean_name).or_insert(side);
                    continue;
                }

                let canon_name = canonical_table_name(&clean_name);
                let side = extract_staged_side(
                    table,
                    &format!("{fname}::{}", table.name),
                    fname_lower.contains("nditem"),
                    &mut observed_nditem_empty_names,
                );
                let entry = staged.entry(canon_name).or_default();
                if is_client {
                    entry.client = Some(side);
                } else {
                    entry.server = Some(side);
                }
            }
        }
    }

    // Preserve any string tables whose target canonical table does not exist in `staged`
    // as standalone canonical tables in `system/` so there is zero data loss.
    for (orig_name, side) in orphan_string_sides {
        if let Some(str_map) = classify_legacy_string_table(&orig_name) {
            if !staged.contains_key(&str_map.target_table) {
                staged
                    .entry(orig_name)
                    .or_default()
                    .server
                    .get_or_insert(side);
            }
        }
    }

    if !opts.dry_run {
        let _ = remove_flat_table_files(&tables_dir).map_err(ImportError::Message)?;
    }

    // 2. Materialize unified canonical tables into `tables/<domain>/` + `strings/<locale>/`.
    for (canon_name, stage) in &staged {
        let is_merged = stage.client.is_some() && stage.server.is_some();
        if is_merged {
            summary.merged_pairs += 1;
        } else {
            summary.unmapped_tables += 1;
        }

        let domain = classify_table_domain(canon_name);
        let (table_meta, canonical_rows, legacy_to_record, dup_codes) = merge_staged_table(
            canon_name,
            domain.as_str(),
            stage,
            &opts.source_version,
            &mut existing_map,
            &mut id_alloc,
            &mut ledger,
        );
        summary.duplicate_codes_preserved += dup_codes;

        let (shard_count, byte_count) = if opts.dry_run {
            estimate_sharded_size(&canonical_rows, opts.max_shard_bytes)
                .map_err(ImportError::Message)?
        } else {
            save_table_meta(&tables_dir, &table_meta).map_err(ImportError::Message)?;
            let (paths, bytes) = save_table_rows_sharded_in_domain(
                &tables_dir,
                Some(domain.as_str()),
                canon_name,
                &canonical_rows,
                opts.max_shard_bytes,
            )
            .map_err(ImportError::Message)?;
            (paths.len(), bytes)
        };

        summary.canonical_tables += 1;
        summary.rows_imported += canonical_rows.len();
        summary.shards_written += shard_count;
        summary.estimated_bytes += byte_count;

        // Materialize localized strings keyed by permanent RecordId.
        if let Some(raw_strings) = pending_strings.get(canon_name) {
            let entries = resolve_string_entries(raw_strings, &legacy_to_record, &opts.locale);
            if !entries.is_empty() {
                if !opts.dry_run {
                    let (_, s_bytes) =
                        save_string_table(&strings_dir, &opts.locale, canon_name, &entries)
                            .map_err(ImportError::Message)?;
                    summary.estimated_bytes += s_bytes;
                }
                summary.string_tables_written += 1;
                summary.string_entries_written += entries.len();
            }
        }
    }

    if observed_nditem_empty_names > 0 {
        if let Some(g) = gaps.gaps.iter_mut().find(|g| g.id == "GAP-001") {
            g.affected_count = observed_nditem_empty_names;
        }
    }
    if observed_skillforce_placeholders > 0 {
        if let Some(g) = gaps.gaps.iter_mut().find(|g| g.id == "GAP-004") {
            g.affected_count = observed_skillforce_placeholders;
        }
    }

    if !opts.dry_run {
        ledger.sort_by_key(|e| e.id);
        write_jsonl_atomic(&registry_dir.join("id_ledger.jsonl"), &ledger)
            .map_err(ImportError::Message)?;
        let mut gaps_json =
            serde_json::to_string_pretty(&gaps).map_err(|e| ImportError::Message(e.to_string()))?;
        gaps_json.push('\n');
        write_atomic_lf(&registry_dir.join("gaps_report.json"), &gaps_json)?;
    }

    summary.elapsed_ms = u64::try_from(started.elapsed().as_millis()).unwrap_or(u64::MAX);
    if opts.progress {
        eprintln!(
            "[synaptix-data] Unify finished in {}ms: {} canonical tables ({} merged, {} unmapped), {} rows, {} string tables ({} entries), {} skipped.",
            summary.elapsed_ms,
            summary.canonical_tables,
            summary.merged_pairs,
            summary.unmapped_tables,
            summary.rows_imported,
            summary.string_tables_written,
            summary.string_entries_written,
            summary.skipped_files.len(),
        );
    }
    summary.gaps = Some(gaps);
    Ok(summary)
}

/// Programmatic Phase 2 unification helper for integration tests (mirrors `unify_legacy_directories`
/// using synthetic Client + Server + Strings inputs).
pub fn unify_synthetic_pair(
    input: &SyntheticUnifyInput,
    out_dir: &Path,
    dry_run: bool,
    max_shard_bytes: usize,
) -> Result<UnifySummary, ImportError> {
    let started = Instant::now();
    let registry_dir = out_dir.join("registry");
    let tables_dir = out_dir.join("tables");
    let strings_dir = out_dir.join("strings");

    let mut ledger: Vec<IdLedgerEntry> =
        read_jsonl(&registry_dir.join("id_ledger.jsonl")).map_err(ImportError::Message)?;
    let tombstones: Vec<TombstoneEntry> =
        read_jsonl(&registry_dir.join("tombstones.jsonl")).map_err(ImportError::Message)?;

    let mut existing_map: BTreeMap<(String, u32), RecordId> = BTreeMap::new();
    for entry in &ledger {
        if let Some(li) = entry.legacy_index {
            existing_map.insert((entry.table.clone(), li), entry.id);
        }
    }
    let mut id_alloc = IdAllocator::new(&ledger, &tombstones);

    let convert_synth = |tbl: &SyntheticTable, side_tag: &str| -> StagedTableSide {
        let columns = tbl
            .columns
            .iter()
            .map(|c| {
                (
                    c.name.clone(),
                    c.field_type.clone(),
                    c.default_value.clone(),
                    Some(c.visibility),
                )
            })
            .collect();
        let mut rows = BTreeMap::new();
        for (idx, r) in tbl.rows.iter().enumerate() {
            rows.insert(idx as u32, r.clone());
        }
        StagedTableSide {
            source_label: format!("{side_tag}::{}", tbl.table_name),
            columns,
            rows,
            extra_strings: BTreeMap::new(),
        }
    };

    let stage = StagedCanonicalTable {
        client: input
            .client_table
            .as_ref()
            .map(|t| convert_synth(t, "client")),
        server: input
            .server_table
            .as_ref()
            .map(|t| convert_synth(t, "server")),
    };

    let domain = classify_table_domain(&input.canonical_table);
    let (table_meta, canonical_rows, legacy_to_record, dup_codes) = merge_staged_table(
        &input.canonical_table,
        domain.as_str(),
        &stage,
        &input.source_version,
        &mut existing_map,
        &mut id_alloc,
        &mut ledger,
    );

    let (shards_written, mut estimated_bytes) = if dry_run {
        estimate_sharded_size(&canonical_rows, max_shard_bytes).map_err(ImportError::Message)?
    } else {
        save_table_meta(&tables_dir, &table_meta).map_err(ImportError::Message)?;
        let (paths, bytes) = save_table_rows_sharded_in_domain(
            &tables_dir,
            Some(domain.as_str()),
            &input.canonical_table,
            &canonical_rows,
            max_shard_bytes,
        )
        .map_err(ImportError::Message)?;
        ledger.sort_by_key(|e| e.id);
        write_jsonl_atomic(&registry_dir.join("id_ledger.jsonl"), &ledger)
            .map_err(ImportError::Message)?;
        (paths.len(), bytes)
    };

    let pending: Vec<PendingLegacyString> = input
        .strings
        .iter()
        .map(|s| PendingLegacyString {
            legacy_index: s.legacy_index,
            field_path: s.field_path.clone(),
            text: s.text.clone(),
            priority: 10,
        })
        .collect();
    let entries = resolve_string_entries(&pending, &legacy_to_record, &input.locale);
    let mut string_tables_written = 0usize;
    let string_entries_written = entries.len();
    if !entries.is_empty() {
        if !dry_run {
            let (_, s_bytes) =
                save_string_table(&strings_dir, &input.locale, &input.canonical_table, &entries)
                    .map_err(ImportError::Message)?;
            estimated_bytes += s_bytes;
        }
        string_tables_written = 1;
    }

    let is_merged = stage.client.is_some() && stage.server.is_some();
    Ok(UnifySummary {
        canonical_tables: 1,
        merged_pairs: usize::from(is_merged),
        unmapped_tables: usize::from(!is_merged),
        rows_imported: canonical_rows.len(),
        duplicate_codes_preserved: dup_codes,
        string_tables_written,
        string_entries_written,
        shards_written,
        estimated_bytes,
        elapsed_ms: u64::try_from(started.elapsed().as_millis()).unwrap_or(u64::MAX),
        skipped_files: Vec::new(),
        gaps: Some(default_known_gaps()),
        dry_run,
    })
}

fn extract_staged_side(
    table: &synaptix_parser::doc::Table,
    source_label: &str,
    track_nditem_empty: bool,
    observed_nditem_empty_names: &mut usize,
) -> StagedTableSide {
    let columns = table
        .cols
        .iter()
        .map(|c| {
            (
                c.name.clone(),
                c.ty.label.clone(),
                Some(default_value_for_kind(c.ty.kind)),
                None,
            )
        })
        .collect();

    let row_count = table.count();
    let mut rows = BTreeMap::new();
    let mut extra_strings = BTreeMap::new();
    let mut cell_buf = String::new();

    for r in 0..row_count {
        let legacy_idx = r as u32;
        let mut row_map = BTreeMap::new();
        for (c, col) in table.cols.iter().enumerate() {
            cell_buf.clear();
            table.cell_text(r, c, &mut cell_buf);
            if track_nditem_empty
                && col.name.eq_ignore_ascii_case("name")
                && cell_buf.trim().is_empty()
            {
                *observed_nditem_empty_names += 1;
            }
            let val = parse_typed_cell(&cell_buf, col.ty.kind);
            let def = default_value_for_kind(col.ty.kind);
            if val != def {
                row_map.insert(col.name.clone(), val);
            }
        }
        rows.insert(legacy_idx, row_map);

        if !table.extra.is_empty() {
            let mut ex = BTreeMap::new();
            for (ei, extra_col) in table.extra.iter().enumerate() {
                let text = table.extra_text(ei, r);
                if !text.is_empty() {
                    ex.insert(extra_col.name.clone(), text.to_string());
                }
            }
            if !ex.is_empty() {
                extra_strings.insert(legacy_idx, ex);
            }
        }
    }

    StagedTableSide {
        source_label: source_label.to_string(),
        columns,
        rows,
        extra_strings,
    }
}

fn extract_strings_from_side(
    side: &StagedTableSide,
    kind: LegacyStringKind,
) -> Vec<PendingLegacyString> {
    let mut out = Vec::new();
    for (&legacy_idx, row) in &side.rows {
        match kind {
            LegacyStringKind::ItemNames
            | LegacyStringKind::Character
            | LegacyStringKind::Map
            | LegacyStringKind::Store => {
                if let Some(text) = find_first_string(row, &["Name", "name", "m_strName"]) {
                    out.push(PendingLegacyString {
                        legacy_index: legacy_idx,
                        field_path: "name".to_string(),
                        text,
                        priority: 10,
                    });
                }
            }
            LegacyStringKind::ItemDescription => {
                if let Some(text) = find_first_string(row, &["Description", "description", "Desc"])
                {
                    out.push(PendingLegacyString {
                        legacy_index: legacy_idx,
                        field_path: "description".to_string(),
                        text,
                        priority: 10,
                    });
                }
            }
            LegacyStringKind::SkillForce | LegacyStringKind::Quest => {
                if let Some(text) = find_first_string(row, &["Name", "name", "m_strName"]) {
                    out.push(PendingLegacyString {
                        legacy_index: legacy_idx,
                        field_path: "name".to_string(),
                        text,
                        priority: 10,
                    });
                }
                if let Some(text) = find_first_string(row, &["Description", "description", "Desc"])
                {
                    out.push(PendingLegacyString {
                        legacy_index: legacy_idx,
                        field_path: "description".to_string(),
                        text,
                        priority: 10,
                    });
                }
            }
            LegacyStringKind::LegacyStr => {
                if let Some(text) = find_first_string(row, &["Text1", "Text", "Name", "name"]) {
                    out.push(PendingLegacyString {
                        legacy_index: legacy_idx,
                        field_path: "name".to_string(),
                        text,
                        priority: 5,
                    });
                }
            }
        }
    }
    out
}

fn find_first_string(row: &BTreeMap<String, Value>, candidates: &[&str]) -> Option<String> {
    for &key in candidates {
        if let Some(val) = row.get(key) {
            if let Some(s) = val.as_str() {
                let trimmed = s.trim();
                if !trimmed.is_empty() {
                    return Some(trimmed.to_string());
                }
            } else if let Some(arr) = val.as_array() {
                for item in arr {
                    if let Some(s) = item.as_str() {
                        let trimmed = s.trim();
                        if !trimmed.is_empty() {
                            return Some(trimmed.to_string());
                        }
                    }
                }
            }
        }
    }
    None
}

fn resolve_string_entries(
    raw: &[PendingLegacyString],
    legacy_to_record: &BTreeMap<u32, RecordId>,
    locale: &str,
) -> Vec<StringEntry> {
    let mut best: BTreeMap<(RecordId, String), (u8, String)> = BTreeMap::new();
    for item in raw {
        let Some(&record_id) = legacy_to_record.get(&item.legacy_index) else {
            continue;
        };
        if item.text.trim().is_empty() {
            continue;
        }
        let key = (record_id, item.field_path.clone());
        match best.get(&key) {
            Some((prio, _)) if *prio >= item.priority => {}
            _ => {
                best.insert(key, (item.priority, item.text.clone()));
            }
        }
    }
    best.into_iter()
        .map(|((id, field_path), (_, text))| StringEntry {
            id,
            field_path,
            locale: locale.to_string(),
            text,
        })
        .collect()
}

fn merge_staged_table(
    canon_name: &str,
    domain: &str,
    stage: &StagedCanonicalTable,
    source_version: &str,
    existing_map: &mut BTreeMap<(String, u32), RecordId>,
    id_alloc: &mut IdAllocator,
    ledger: &mut Vec<IdLedgerEntry>,
) -> (TableMeta, Vec<CanonicalRow>, BTreeMap<u32, RecordId>, usize) {
    let mut source_legacy_tables = Vec::new();
    let mut col_map: BTreeMap<String, StagedColumn> = BTreeMap::new();
    let mut col_order: Vec<String> = Vec::new();

    if let Some(ref srv) = stage.server {
        source_legacy_tables.push(srv.source_label.clone());
        for (name, ftype, def, explicit_vis) in &srv.columns {
            if !col_map.contains_key(name) {
                col_order.push(name.clone());
            }
            col_map.insert(
                name.clone(),
                StagedColumn {
                    name: name.clone(),
                    field_type: ftype.clone(),
                    default_value: def.clone(),
                    from_client: false,
                    from_server: true,
                    explicit_visibility: *explicit_vis,
                },
            );
        }
    }

    if let Some(ref cli) = stage.client {
        source_legacy_tables.push(cli.source_label.clone());
        for (name, ftype, def, explicit_vis) in &cli.columns {
            if let Some(existing) = col_map.get_mut(name) {
                existing.from_client = true;
                if existing.explicit_visibility.is_none() {
                    existing.explicit_visibility = *explicit_vis;
                }
            } else {
                col_order.push(name.clone());
                col_map.insert(
                    name.clone(),
                    StagedColumn {
                        name: name.clone(),
                        field_type: ftype.clone(),
                        default_value: def.clone(),
                        from_client: true,
                        from_server: false,
                        explicit_visibility: *explicit_vis,
                    },
                );
            }
        }
    }

    let array_rules = detect_array_rules(&col_order);
    let collapsed_col_set: BTreeSet<&str> = array_rules
        .iter()
        .flat_map(|r| r.legacy_columns.iter().map(String::as_str))
        .collect();

    let mut fields_meta: BTreeMap<String, FieldMeta> = BTreeMap::new();
    let mut defaults_by_col: BTreeMap<String, Value> = BTreeMap::new();
    for col in col_map.values() {
        if let Some(ref def) = col.default_value {
            defaults_by_col.insert(col.name.clone(), def.clone());
        }
        if collapsed_col_set.contains(col.name.as_str()) {
            continue;
        }
        let vis = col.explicit_visibility.unwrap_or_else(|| {
            default_field_visibility(canon_name, &col.name, col.from_client, col.from_server)
        });
        fields_meta.insert(
            col.name.clone(),
            FieldMeta {
                name: col.name.clone(),
                visibility: vis,
                field_type: col.field_type.clone(),
                default_value: col.default_value.clone(),
                array_collapse: None,
            },
        );
    }

    for rule in &array_rules {
        let mut vis: Option<Visibility> = None;
        let mut uniform = true;
        for legacy_col in &rule.legacy_columns {
            if let Some(col) = col_map.get(legacy_col) {
                let c_vis = col.explicit_visibility.unwrap_or_else(|| {
                    default_field_visibility(
                        canon_name,
                        &col.name,
                        col.from_client,
                        col.from_server,
                    )
                });
                match vis {
                    None => vis = Some(c_vis),
                    Some(v) if v != c_vis => uniform = false,
                    _ => {}
                }
            }
        }
        fields_meta.insert(
            rule.array_field.clone(),
            FieldMeta {
                name: rule.array_field.clone(),
                visibility: if uniform {
                    vis.unwrap_or(Visibility::Server)
                } else {
                    Visibility::Server
                },
                field_type: "array".to_string(),
                default_value: None,
                array_collapse: Some(rule.clone()),
            },
        );
    }

    let table_meta = TableMeta {
        table_name: canon_name.to_string(),
        domain: Some(domain.to_string()),
        source_legacy_table: source_legacy_tables.first().cloned(),
        source_legacy_tables,
        schema_version: 1,
        fields: fields_meta,
        array_rules: array_rules.clone(),
    };

    // Union of all legacy_index keys from Server + Client (strictly by legacy_index, NEVER by code!).
    let mut all_indices: BTreeSet<u32> = BTreeSet::new();
    if let Some(ref srv) = stage.server {
        all_indices.extend(srv.rows.keys().copied());
    }
    if let Some(ref cli) = stage.client {
        all_indices.extend(cli.rows.keys().copied());
    }

    let mut canonical_rows = Vec::with_capacity(all_indices.len());
    let mut legacy_to_record: BTreeMap<u32, RecordId> = BTreeMap::new();
    let mut seen_codes: BTreeSet<String> = BTreeSet::new();
    let mut duplicate_codes_preserved = 0usize;

    for legacy_idx in all_indices {
        let mut merged_fields: BTreeMap<String, Value> = BTreeMap::new();
        let mut merged_extras: BTreeMap<String, String> = BTreeMap::new();

        // Insert Client values first, then Server authoritative values (preserving all unique cols from both).
        if let Some(ref cli) = stage.client {
            if let Some(c_row) = cli.rows.get(&legacy_idx) {
                for (k, v) in c_row {
                    if defaults_by_col.get(k) == Some(v) {
                        continue;
                    }
                    merged_fields.insert(k.clone(), v.clone());
                }
            }
            if let Some(c_ex) = cli.extra_strings.get(&legacy_idx) {
                for (k, v) in c_ex {
                    merged_extras.insert(k.clone(), v.clone());
                }
            }
        }
        if let Some(ref srv) = stage.server {
            if let Some(s_row) = srv.rows.get(&legacy_idx) {
                for (k, v) in s_row {
                    if defaults_by_col.get(k) == Some(v) {
                        continue;
                    }
                    merged_fields.insert(k.clone(), v.clone());
                }
            }
            if let Some(s_ex) = srv.extra_strings.get(&legacy_idx) {
                for (k, v) in s_ex {
                    merged_extras.insert(k.clone(), v.clone());
                }
            }
        }

        let mut row_code: Option<String> = None;
        for (k, v) in &merged_fields {
            if k.eq_ignore_ascii_case("code") {
                if let Some(s) = v.as_str() {
                    if !s.is_empty() {
                        row_code = Some(s.to_string());
                    }
                }
            }
        }
        if let Some(ref code) = row_code {
            if !seen_codes.insert(code.clone()) {
                duplicate_codes_preserved += 1;
            }
        }

        let collapsed = collapse_row_fields(&merged_fields, &array_rules);
        let id = if let Some(&existing_id) =
            existing_map.get(&(canon_name.to_string(), legacy_idx))
        {
            existing_id
        } else {
            let allocated = id_alloc.allocate();
            existing_map.insert((canon_name.to_string(), legacy_idx), allocated);
            ledger.push(IdLedgerEntry {
                id: allocated,
                table: canon_name.to_string(),
                legacy_index: Some(legacy_idx),
                source_version: source_version.to_string(),
                legacy_code: row_code,
            });
            allocated
        };

        legacy_to_record.insert(legacy_idx, id);
        let mut row = CanonicalRow::new(id, LegacyIndex::some(legacy_idx));
        row.fields = collapsed;
        row.extra_strings = merged_extras;
        canonical_rows.push(row);
    }

    canonical_rows.sort_by_key(|r| r.id);
    (
        table_meta,
        canonical_rows,
        legacy_to_record,
        duplicate_codes_preserved,
    )
}
