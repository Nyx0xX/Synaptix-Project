use serde::de::DeserializeOwned;
use serde::Serialize;
use std::collections::{BTreeMap, BTreeSet};
use std::fs;
use std::io;
use std::path::{Path, PathBuf};
use synaptix_data_schema::{
    CanonicalRow, IdLedgerEntry, RecordId, StringEntry, TableMeta, TombstoneEntry,
};

/// Default maximum shard size for canonical JSONL tables (just under 10 MiB).
pub const DEFAULT_MAX_SHARD_BYTES: usize = 9 * 1024 * 1024;

/// A canonical table discovered in `SynaptixData/tables/` (either flat or under `<domain>/`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct DiscoveredTable {
    pub table_name: String,
    pub domain: Option<String>,
    pub dir: PathBuf,
    pub shards: Vec<PathBuf>,
    pub meta_path: PathBuf,
}

/// A localized string table discovered in `SynaptixData/strings/<locale>/<TableName>.jsonl`.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct DiscoveredStringTable {
    pub locale: String,
    pub table_name: String,
    pub path: PathBuf,
}

/// Atomically writes bytes to `target` via a sibling `.synaptix-tmp` file and rename.
pub fn write_atomic_bytes(target: &Path, bytes: &[u8]) -> io::Result<()> {
    if let Some(parent) = target.parent() {
        fs::create_dir_all(parent)?;
    }
    let tmp_name = format!(
        "{}.synaptix-tmp",
        target
            .file_name()
            .and_then(|n| n.to_str())
            .unwrap_or("output")
    );
    let tmp_path = target.with_file_name(tmp_name);
    fs::write(&tmp_path, bytes)?;
    // On Windows, fs::rename fails if target exists; remove or overwrite safely.
    if target.exists() {
        fs::remove_file(target)?;
    }
    fs::rename(&tmp_path, target)
}

/// Atomically writes UTF-8 text normalized to LF (`\n`) line endings.
pub fn write_atomic_lf(target: &Path, text: &str) -> io::Result<()> {
    let normalized = text.replace("\r\n", "\n");
    write_atomic_bytes(target, normalized.as_bytes())
}

/// Reads an LF-terminated JSONL file into a `Vec<T>`. Missing or empty files return `Ok(Vec::new())`.
pub fn read_jsonl<T: DeserializeOwned>(path: &Path) -> Result<Vec<T>, String> {
    if !path.is_file() {
        return Ok(Vec::new());
    }
    let raw = fs::read_to_string(path)
        .map_err(|e| format!("failed to read {}: {e}", path.display()))?;
    let mut out = Vec::new();
    for (line_idx, line) in raw.lines().enumerate() {
        let trimmed = line.trim();
        if trimmed.is_empty() {
            continue;
        }
        let item: T = serde_json::from_str(trimmed).map_err(|e| {
            format!(
                "invalid JSONL at {}:{}: {e}",
                path.display(),
                line_idx + 1
            )
        })?;
        out.push(item);
    }
    Ok(out)
}

/// Writes a slice of serializable items as LF-terminated JSONL atomically.
pub fn write_jsonl_atomic<T: Serialize>(path: &Path, items: &[T]) -> Result<usize, String> {
    let mut buf = String::new();
    for item in items {
        let line = serde_json::to_string(item)
            .map_err(|e| format!("failed to serialize JSONL row: {e}"))?;
        buf.push_str(&line);
        buf.push('\n');
    }
    let len = buf.len();
    write_atomic_lf(path, &buf)
        .map_err(|e| format!("failed to write {}: {e}", path.display()))?;
    Ok(len)
}

/// Extracts the logical table name from a `.jsonl` filename.
/// Examples:
/// - `WeaponItem.jsonl` -> `WeaponItem`
/// - `CombineTable.000.jsonl` -> `CombineTable`
pub fn logical_table_name(filename: &str) -> Option<String> {
    let stem = filename.strip_suffix(".jsonl")?;
    if let Some((base, shard)) = stem.rsplit_once('.') {
        if shard.len() == 3 && shard.bytes().all(|b| b.is_ascii_digit()) {
            return Some(base.to_string());
        }
    }
    Some(stem.to_string())
}

/// Recursively discovers all canonical `.jsonl` tables in `tables_dir`, supporting both
/// ADR-0001 Phase 2 domain subfolders (`tables/<domain>/<table>.jsonl`) and Phase 1 flat files
/// (`tables/<table>.jsonl`).
pub fn discover_tables_recursive(
    tables_dir: &Path,
) -> Result<BTreeMap<String, DiscoveredTable>, String> {
    let mut found: BTreeMap<String, DiscoveredTable> = BTreeMap::new();
    if !tables_dir.is_dir() {
        return Ok(found);
    }

    collect_tables_in_dir(tables_dir, None, &mut found)?;

    let mut subdirs: Vec<(String, PathBuf)> = Vec::new();
    let entries = fs::read_dir(tables_dir)
        .map_err(|e| format!("failed to read {}: {e}", tables_dir.display()))?;
    for entry in entries.flatten() {
        let path = entry.path();
        if path.is_dir() {
            if let Some(name) = path.file_name().and_then(|n| n.to_str()) {
                subdirs.push((name.to_string(), path));
            }
        }
    }
    subdirs.sort_by(|a, b| a.0.cmp(&b.0));

    for (domain, subdir) in subdirs {
        collect_tables_in_dir(&subdir, Some(&domain), &mut found)?;
    }

    for table in found.values_mut() {
        table.shards.sort();
    }
    Ok(found)
}

fn collect_tables_in_dir(
    dir: &Path,
    domain: Option<&str>,
    out: &mut BTreeMap<String, DiscoveredTable>,
) -> Result<(), String> {
    let entries = fs::read_dir(dir)
        .map_err(|e| format!("failed to read {}: {e}", dir.display()))?;
    for entry in entries.flatten() {
        let path = entry.path();
        if !path.is_file() {
            continue;
        }
        let Some(fname) = path.file_name().and_then(|n| n.to_str()) else {
            continue;
        };
        if let Some(table_name) = logical_table_name(fname) {
            let entry_ref = out
                .entry(table_name.clone())
                .or_insert_with(|| DiscoveredTable {
                    table_name: table_name.clone(),
                    domain: domain.map(str::to_string),
                    dir: dir.to_path_buf(),
                    shards: Vec::new(),
                    meta_path: dir.join(format!("{table_name}.meta.json")),
                });
            // Prefer domain-organized table if both flat and domain copies somehow exist.
            if entry_ref.domain.is_none() && domain.is_some() {
                entry_ref.domain = domain.map(str::to_string);
                entry_ref.dir = dir.to_path_buf();
                entry_ref.meta_path = dir.join(format!("{table_name}.meta.json"));
                entry_ref.shards.clear();
            }
            if entry_ref.dir == dir {
                entry_ref.shards.push(path);
            }
        }
    }
    Ok(())
}

/// Groups all `.jsonl` files in `tables_dir` (flat or in domain subfolders) by logical table name,
/// with sorted shard paths.
pub fn discover_table_groups(tables_dir: &Path) -> Result<BTreeMap<String, Vec<PathBuf>>, String> {
    let discovered = discover_tables_recursive(tables_dir)?;
    Ok(discovered
        .into_iter()
        .map(|(name, t)| (name, t.shards))
        .collect())
}

/// Loads all rows across all shards for a logical table, sorted by `RecordId`.
pub fn load_table_rows(shards: &[PathBuf]) -> Result<Vec<CanonicalRow>, String> {
    let mut rows = Vec::new();
    for shard in shards {
        let mut part: Vec<CanonicalRow> = read_jsonl(shard)?;
        rows.append(&mut part);
    }
    rows.sort_by_key(|r| r.id);
    Ok(rows)
}

/// Loads `<table>.meta.json` directly from a known path, or returns a deny-by-default `TableMeta`.
pub fn load_table_meta_from_path(
    meta_path: &Path,
    table_name: &str,
    domain: Option<&str>,
) -> Result<TableMeta, String> {
    if !meta_path.is_file() {
        return Ok(TableMeta {
            table_name: table_name.to_string(),
            domain: domain.map(str::to_string),
            source_legacy_table: None,
            source_legacy_tables: Vec::new(),
            schema_version: 1,
            fields: BTreeMap::new(),
            array_rules: Vec::new(),
        });
    }
    let raw = fs::read_to_string(meta_path)
        .map_err(|e| format!("failed to read {}: {e}", meta_path.display()))?;
    let mut meta: TableMeta = serde_json::from_str(&raw)
        .map_err(|e| format!("invalid metadata JSON {}: {e}", meta_path.display()))?;
    if meta.domain.is_none() {
        meta.domain = domain.map(str::to_string);
    }
    Ok(meta)
}

/// Loads `<table>.meta.json` if present (checking flat `tables_dir` and domain subfolders),
/// otherwise returns a default deny-by-default `TableMeta`.
pub fn load_table_meta(tables_dir: &Path, table_name: &str) -> Result<TableMeta, String> {
    let flat_path = tables_dir.join(format!("{table_name}.meta.json"));
    if flat_path.is_file() {
        return load_table_meta_from_path(&flat_path, table_name, None);
    }
    if tables_dir.is_dir() {
        if let Ok(entries) = fs::read_dir(tables_dir) {
            let mut subdirs: Vec<(String, PathBuf)> = entries
                .flatten()
                .filter_map(|e| {
                    let p = e.path();
                    if p.is_dir() {
                        let name = p.file_name().and_then(|n| n.to_str()).map(str::to_string);
                        name.map(|s| (s, p))
                    } else {
                        None
                    }
                })
                .collect();
            subdirs.sort_by(|a, b| a.0.cmp(&b.0));
            for (domain, subdir) in subdirs {
                let candidate = subdir.join(format!("{table_name}.meta.json"));
                if candidate.is_file() {
                    return load_table_meta_from_path(&candidate, table_name, Some(&domain));
                }
            }
        }
    }
    load_table_meta_from_path(&flat_path, table_name, None)
}

/// Saves `<table>.meta.json` atomically with LF endings into `tables_dir` (or
/// `tables_dir/<domain>/` when `meta.domain` is `Some`).
pub fn save_table_meta(tables_dir: &Path, meta: &TableMeta) -> Result<PathBuf, String> {
    let target_dir = match meta.domain.as_deref() {
        Some(domain) if !domain.trim().is_empty() => tables_dir.join(domain),
        _ => tables_dir.to_path_buf(),
    };
    fs::create_dir_all(&target_dir)
        .map_err(|e| format!("failed to create {}: {e}", target_dir.display()))?;
    let meta_path = target_dir.join(format!("{}.meta.json", meta.table_name));
    let mut json = serde_json::to_string_pretty(meta)
        .map_err(|e| format!("failed to serialize TableMeta: {e}"))?;
    json.push('\n');
    write_atomic_lf(&meta_path, &json)
        .map_err(|e| format!("failed to write {}: {e}", meta_path.display()))?;
    Ok(meta_path)
}

/// Saves a table's rows sorted by `RecordId` with LF endings inside an optional domain subfolder.
pub fn save_table_rows_sharded_in_domain(
    tables_dir: &Path,
    domain: Option<&str>,
    table_name: &str,
    rows: &[CanonicalRow],
    max_shard_bytes: usize,
) -> Result<(Vec<PathBuf>, usize), String> {
    let target_dir = match domain {
        Some(d) if !d.trim().is_empty() => tables_dir.join(d),
        _ => tables_dir.to_path_buf(),
    };
    save_table_rows_sharded(&target_dir, table_name, rows, max_shard_bytes)
}

/// Saves a table's rows sorted by `RecordId` with LF endings, splitting into shards
/// (`Table.000.jsonl`, `Table.001.jsonl`, ...) whenever the serialized output exceeds
/// `max_shard_bytes`. Cleans up stale shards for the same table.
pub fn save_table_rows_sharded(
    tables_dir: &Path,
    table_name: &str,
    rows: &[CanonicalRow],
    max_shard_bytes: usize,
) -> Result<(Vec<PathBuf>, usize), String> {
    fs::create_dir_all(tables_dir)
        .map_err(|e| format!("failed to create {}: {e}", tables_dir.display()))?;

    let mut sorted = rows.to_vec();
    sorted.sort_by_key(|r| r.id);

    let cap = max_shard_bytes.max(1024);
    let mut chunks: Vec<String> = Vec::new();
    let mut current = String::new();
    let mut total_bytes = 0usize;

    for row in &sorted {
        let line = serde_json::to_string(row)
            .map_err(|e| format!("failed to serialize row {}: {e}", row.id))?;
        let line_len = line.len() + 1;
        if !current.is_empty() && current.len() + line_len > cap {
            total_bytes += current.len();
            chunks.push(std::mem::take(&mut current));
        }
        current.push_str(&line);
        current.push('\n');
    }
    if !current.is_empty() || chunks.is_empty() {
        total_bytes += current.len();
        chunks.push(current);
    }

    // Remove stale single or sharded files for this table before writing new shards.
    if let Ok(entries) = fs::read_dir(tables_dir) {
        for entry in entries.flatten() {
            let path = entry.path();
            if let Some(fname) = path.file_name().and_then(|n| n.to_str()) {
                if logical_table_name(fname).as_deref() == Some(table_name) {
                    let _ = fs::remove_file(&path);
                }
            }
        }
    }

    let mut written_paths = Vec::with_capacity(chunks.len());
    if chunks.len() == 1 {
        let p = tables_dir.join(format!("{table_name}.jsonl"));
        write_atomic_lf(&p, &chunks[0])
            .map_err(|e| format!("failed to write {}: {e}", p.display()))?;
        written_paths.push(p);
    } else {
        for (idx, chunk) in chunks.iter().enumerate() {
            let p = tables_dir.join(format!("{table_name}.{idx:03}.jsonl"));
            write_atomic_lf(&p, chunk)
                .map_err(|e| format!("failed to write {}: {e}", p.display()))?;
            written_paths.push(p);
        }
    }

    Ok((written_paths, total_bytes))
}

/// Removes flat Phase 1 `.jsonl` and `.meta.json` files directly under `tables_dir`
/// (never touches subdirectories). Used when migrating a flat workspace to Phase 2 domain folders.
pub fn remove_flat_table_files(tables_dir: &Path) -> Result<usize, String> {
    if !tables_dir.is_dir() {
        return Ok(0);
    }
    let mut removed = 0usize;
    let entries = fs::read_dir(tables_dir)
        .map_err(|e| format!("failed to read {}: {e}", tables_dir.display()))?;
    for entry in entries.flatten() {
        let path = entry.path();
        if !path.is_file() {
            continue;
        }
        let Some(fname) = path.file_name().and_then(|n| n.to_str()) else {
            continue;
        };
        if fname.ends_with(".jsonl") || fname.ends_with(".meta.json") {
            fs::remove_file(&path)
                .map_err(|e| format!("failed to remove flat file {}: {e}", path.display()))?;
            removed += 1;
        }
    }
    Ok(removed)
}

/// Discovers all localized string tables under `strings_dir/<locale>/<TableName>.jsonl`,
/// sorted deterministically by `(locale, table_name)`.
pub fn discover_string_tables(strings_dir: &Path) -> Result<Vec<DiscoveredStringTable>, String> {
    let mut out = Vec::new();
    if !strings_dir.is_dir() {
        return Ok(out);
    }
    let locale_entries = fs::read_dir(strings_dir)
        .map_err(|e| format!("failed to read {}: {e}", strings_dir.display()))?;
    for loc_entry in locale_entries.flatten() {
        let loc_path = loc_entry.path();
        if !loc_path.is_dir() {
            continue;
        }
        let Some(locale) = loc_path.file_name().and_then(|n| n.to_str()) else {
            continue;
        };
        let file_entries = fs::read_dir(&loc_path)
            .map_err(|e| format!("failed to read {}: {e}", loc_path.display()))?;
        for file_entry in file_entries.flatten() {
            let path = file_entry.path();
            if !path.is_file() {
                continue;
            }
            let Some(fname) = path.file_name().and_then(|n| n.to_str()) else {
                continue;
            };
            if let Some(table_name) = fname.strip_suffix(".jsonl") {
                out.push(DiscoveredStringTable {
                    locale: locale.to_string(),
                    table_name: table_name.to_string(),
                    path,
                });
            }
        }
    }
    out.sort_by(|a, b| {
        a.locale
            .cmp(&b.locale)
            .then_with(|| a.table_name.cmp(&b.table_name))
    });
    Ok(out)
}

/// Loads all [`StringEntry`] rows from `path`, sorted deterministically by `(id, field_path)`.
pub fn load_string_table(path: &Path) -> Result<Vec<StringEntry>, String> {
    let mut entries: Vec<StringEntry> = read_jsonl(path)?;
    entries.sort_by(|a, b| a.id.cmp(&b.id).then_with(|| a.field_path.cmp(&b.field_path)));
    Ok(entries)
}

/// Saves localized [`StringEntry`] rows into `strings_dir/<locale>/<table_name>.jsonl`,
/// sorted deterministically by `(id, field_path)` with LF line endings and atomic write.
pub fn save_string_table(
    strings_dir: &Path,
    locale: &str,
    table_name: &str,
    entries: &[StringEntry],
) -> Result<(PathBuf, usize), String> {
    let mut sorted = entries.to_vec();
    sorted.sort_by(|a, b| a.id.cmp(&b.id).then_with(|| a.field_path.cmp(&b.field_path)));
    let path = strings_dir.join(locale).join(format!("{table_name}.jsonl"));
    let bytes = write_jsonl_atomic(&path, &sorted)?;
    Ok((path, bytes))
}

/// Computes the next unused permanent [`RecordId`], skipping all existing ledger IDs,
/// live row IDs, and tombstoned IDs (tombstones may NEVER be reused).
pub fn next_available_id(
    ledger: &[IdLedgerEntry],
    tombstones: &[TombstoneEntry],
    live_ids: &[RecordId],
) -> RecordId {
    let mut used: BTreeSet<u64> = BTreeSet::new();
    let mut max_id = 0u64;
    for entry in ledger {
        used.insert(entry.id.get());
        max_id = max_id.max(entry.id.get());
    }
    for tomb in tombstones {
        used.insert(tomb.id.get());
        max_id = max_id.max(tomb.id.get());
    }
    for id in live_ids {
        used.insert(id.get());
        max_id = max_id.max(id.get());
    }
    let mut candidate = max_id.saturating_add(1).max(1);
    while used.contains(&candidate) {
        candidate = candidate.saturating_add(1);
    }
    RecordId(candidate)
}
