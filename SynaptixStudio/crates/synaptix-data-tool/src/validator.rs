use crate::io_util::{
    discover_string_tables, discover_tables_recursive, load_string_table, load_table_meta_from_path,
    read_jsonl,
};
use serde::{Deserialize, Serialize};
use std::collections::{BTreeMap, BTreeSet};
use std::path::Path;
use synaptix_data_schema::{
    is_sensitive_server_only_table, CanonicalRow, RecordId, TombstoneEntry, Visibility,
};

/// Forbidden legacy publisher brand strings that must never leak into modern Synaptix / RFO data.
const FORBIDDEN_BRAND_STRINGS: &[&str] = &[
    "ccr inc",
    "ccr_inc",
    "codemasters",
    "playpark",
    "lyto",
    "gamescampus",
    "redfox games",
    "4game",
    "innovagroup",
];

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum IssueSeverity {
    Error,
    Warning,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct ValidationIssue {
    pub severity: IssueSeverity,
    pub table: String,
    pub message: String,
}

#[derive(Debug, Clone, PartialEq, Eq, Default, Serialize, Deserialize)]
pub struct ValidationReport {
    pub tables_checked: usize,
    pub rows_checked: usize,
    #[serde(default)]
    pub string_files_checked: usize,
    #[serde(default)]
    pub strings_checked: usize,
    pub errors: Vec<ValidationIssue>,
    pub warnings: Vec<ValidationIssue>,
}

impl ValidationReport {
    pub fn is_ok(&self) -> bool {
        self.errors.is_empty()
    }
}

/// Validates a `SynaptixData` workspace (flat or domain-subfolder `tables/` + `strings/<locale>/`):
/// - Zero duplicate `RecordId`s within or across tables
/// - Zero reused tombstone `RecordId`s (`registry/tombstones.jsonl`)
/// - Valid JSONL syntax and monotonic `id` ordering per shard
/// - Valid `TableMeta` visibility tags (untagged fields warned/defaulted to `Server`)
/// - Valid `strings/<locale>/<TableName>.jsonl` entries and cross-table `RecordId` integrity
/// - Zero forbidden legacy publisher brand strings in table metadata
pub fn validate_workspace(data_dir: &Path) -> Result<ValidationReport, String> {
    let tables_dir = data_dir.join("tables");
    let strings_dir = data_dir.join("strings");
    let registry_dir = data_dir.join("registry");
    let tombstones_path = registry_dir.join("tombstones.jsonl");

    let tombstones: Vec<TombstoneEntry> = read_jsonl(&tombstones_path)?;
    let tombstone_ids: BTreeSet<RecordId> = tombstones.iter().map(|t| t.id).collect();

    let discovered = discover_tables_recursive(&tables_dir)?;
    let mut report = ValidationReport::default();
    let mut global_ids: BTreeMap<RecordId, String> = BTreeMap::new();

    for (table_name, tbl) in &discovered {
        report.tables_checked += 1;

        let meta = match load_table_meta_from_path(&tbl.meta_path, table_name, tbl.domain.as_deref())
        {
            Ok(m) => m,
            Err(err) => {
                report.errors.push(ValidationIssue {
                    severity: IssueSeverity::Error,
                    table: table_name.clone(),
                    message: err,
                });
                continue;
            }
        };

        // Check metadata for forbidden legacy publisher strings.
        if let Ok(meta_json) = serde_json::to_string(&meta) {
            let lower = meta_json.to_ascii_lowercase();
            for brand in FORBIDDEN_BRAND_STRINGS {
                if lower.contains(brand) {
                    report.errors.push(ValidationIssue {
                        severity: IssueSeverity::Error,
                        table: table_name.clone(),
                        message: format!(
                            "forbidden legacy publisher brand string '{brand}' found in table metadata"
                        ),
                    });
                }
            }
        }

        let mut prev_id: Option<RecordId> = None;
        for shard in &tbl.shards {
            let rows: Vec<CanonicalRow> = match read_jsonl(shard) {
                Ok(r) => r,
                Err(err) => {
                    report.errors.push(ValidationIssue {
                        severity: IssueSeverity::Error,
                        table: table_name.clone(),
                        message: err,
                    });
                    continue;
                }
            };

            for row in rows {
                report.rows_checked += 1;

                if tombstone_ids.contains(&row.id) {
                    report.errors.push(ValidationIssue {
                        severity: IssueSeverity::Error,
                        table: table_name.clone(),
                        message: format!(
                            "reused tombstoned RecordId {} (tombstoned IDs may never be reused)",
                            row.id
                        ),
                    });
                }

                if let Some(existing_table) = global_ids.insert(row.id, table_name.clone()) {
                    report.errors.push(ValidationIssue {
                        severity: IssueSeverity::Error,
                        table: table_name.clone(),
                        message: format!(
                            "duplicate RecordId {} (already defined in table '{}')",
                            row.id, existing_table
                        ),
                    });
                }

                if let Some(prev) = prev_id {
                    if row.id <= prev {
                        report.warnings.push(ValidationIssue {
                            severity: IssueSeverity::Warning,
                            table: table_name.clone(),
                            message: format!(
                                "rows not strictly sorted by RecordId ({} after {})",
                                row.id, prev
                            ),
                        });
                    }
                }
                prev_id = Some(row.id);

                // Warn if a row has fields not explicitly declared in TableMeta (they default to Server).
                for field_name in row.fields.keys() {
                    if !meta.fields.contains_key(field_name) {
                        report.warnings.push(ValidationIssue {
                            severity: IssueSeverity::Warning,
                            table: table_name.clone(),
                            message: format!(
                                "field '{field_name}' has no explicit TableMeta entry; defaulting to Visibility::Server"
                            ),
                        });
                    }
                }
            }
        }
    }

    // Validate localized string tables under `strings/<locale>/<TableName>.jsonl`.
    let string_tables = discover_string_tables(&strings_dir)?;
    for st in &string_tables {
        report.string_files_checked += 1;
        let label = format!("strings/{}/{}", st.locale, st.table_name);
        let entries = match load_string_table(&st.path) {
            Ok(e) => e,
            Err(err) => {
                report.errors.push(ValidationIssue {
                    severity: IssueSeverity::Error,
                    table: label,
                    message: err,
                });
                continue;
            }
        };

        let mut seen_keys: BTreeSet<(RecordId, String)> = BTreeSet::new();
        for entry in entries {
            report.strings_checked += 1;

            if entry.locale != st.locale {
                report.errors.push(ValidationIssue {
                    severity: IssueSeverity::Error,
                    table: label.clone(),
                    message: format!(
                        "string entry RecordId {} has locale '{}' inside folder '{}'",
                        entry.id, entry.locale, st.locale
                    ),
                });
            }

            if entry.field_path.trim().is_empty() {
                report.errors.push(ValidationIssue {
                    severity: IssueSeverity::Error,
                    table: label.clone(),
                    message: format!("string entry RecordId {} has empty field_path", entry.id),
                });
            }

            if !seen_keys.insert((entry.id, entry.field_path.clone())) {
                report.errors.push(ValidationIssue {
                    severity: IssueSeverity::Error,
                    table: label.clone(),
                    message: format!(
                        "duplicate string entry for RecordId {} field '{}'",
                        entry.id, entry.field_path
                    ),
                });
            }

            if tombstone_ids.contains(&entry.id) {
                report.errors.push(ValidationIssue {
                    severity: IssueSeverity::Error,
                    table: label.clone(),
                    message: format!(
                        "string entry references tombstoned RecordId {}",
                        entry.id
                    ),
                });
            } else if !global_ids.contains_key(&entry.id) {
                report.warnings.push(ValidationIssue {
                    severity: IssueSeverity::Warning,
                    table: label.clone(),
                    message: format!(
                        "string entry references unknown RecordId {} (no matching canonical row)",
                        entry.id
                    ),
                });
            }
        }
    }

    Ok(report)
}

/// Checks arbitrary manifest/text payloads for forbidden legacy publisher brand strings.
pub fn check_brand_hygiene(text: &str) -> Result<(), String> {
    let lower = text.to_ascii_lowercase();
    for brand in FORBIDDEN_BRAND_STRINGS {
        if lower.contains(brand) {
            return Err(format!(
                "forbidden legacy publisher brand string '{brand}' detected; use only 'Reforged Faith Online' or 'Synaptix'"
            ));
        }
    }
    Ok(())
}

// ---------------------------------------------------------------------------
// ADR-0001 Phase 2.5: Visibility Audit (`synaptix-data audit-visibility`)
// ---------------------------------------------------------------------------

#[derive(Debug, Clone, Copy, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct VisibilityCounts {
    pub client: usize,
    pub web: usize,
    pub server: usize,
    pub staff: usize,
    pub embargo: usize,
}

impl VisibilityCounts {
    pub fn record(&mut self, visibility: Visibility) {
        match visibility {
            Visibility::Client => self.client = self.client.saturating_add(1),
            Visibility::Web => self.web = self.web.saturating_add(1),
            Visibility::Server => self.server = self.server.saturating_add(1),
            Visibility::Staff => self.staff = self.staff.saturating_add(1),
            Visibility::Embargo => self.embargo = self.embargo.saturating_add(1),
        }
    }

    pub fn merge(&mut self, other: Self) {
        self.client = self.client.saturating_add(other.client);
        self.web = self.web.saturating_add(other.web);
        self.server = self.server.saturating_add(other.server);
        self.staff = self.staff.saturating_add(other.staff);
        self.embargo = self.embargo.saturating_add(other.embargo);
    }
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct SuspiciousExposure {
    pub table: String,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub domain: Option<String>,
    pub field: String,
    pub visibility: Visibility,
    pub reason: String,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct TableVisibilityAudit {
    pub table: String,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub domain: Option<String>,
    pub total_fields: usize,
    pub counts: VisibilityCounts,
}

#[derive(Debug, Clone, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct VisibilityAuditReport {
    pub tables_audited: usize,
    pub total_fields: usize,
    pub totals: VisibilityCounts,
    pub tables: Vec<TableVisibilityAudit>,
    pub suspicious_exposures: Vec<SuspiciousExposure>,
}

const AUDIT_SUSPICIOUS_KEYWORDS: &[&str] = &[
    "drop",
    "loot",
    "rate",
    "rng",
    "chance",
    "prob",
    "formula",
    "aggro",
    "gm",
    "admin",
    "cheat",
    "anticheat",
    "anti_cheat",
    "staff",
    "secret",
];

const AUDIT_PLACEHOLDER_PREFIXES: &[&str] = &[
    "_",
    "unk",
    "col_",
    "field_",
    "pad",
    "reserved",
    "dummy",
    "unused",
];

/// Returns a human-readable reason if a field name is suspicious when exposed to `Client` or `Web`.
pub fn suspicious_field_reason(field_name: &str) -> Option<String> {
    let lower = field_name.trim().to_ascii_lowercase();

    for prefix in AUDIT_PLACEHOLDER_PREFIXES {
        if lower.starts_with(prefix) {
            return Some(format!("placeholder field pattern '{prefix}*'"));
        }
    }

    for keyword in AUDIT_SUSPICIOUS_KEYWORDS {
        if keyword.contains('_') && lower.contains(keyword) {
            return Some(format!("suspicious keyword '{keyword}'"));
        }
    }

    for token in lower.split(|c: char| !c.is_ascii_alphanumeric()) {
        if token.is_empty() {
            continue;
        }
        for keyword in AUDIT_SUSPICIOUS_KEYWORDS {
            if !keyword.contains('_') && token == *keyword {
                return Some(format!("suspicious keyword '{keyword}'"));
            }
        }
    }

    for keyword in AUDIT_SUSPICIOUS_KEYWORDS {
        if keyword.len() >= 3 && !keyword.contains('_') && lower.contains(keyword) {
            return Some(format!("suspicious keyword '{keyword}'"));
        }
    }

    None
}

/// Audits field visibility counts and flags any suspicious `Client` or `Web` field exposures
/// across an iterator of `(table_name, domain, fields)` tuples.
pub fn audit_visibility_tables<'a, I>(tables: I) -> VisibilityAuditReport
where
    I: IntoIterator<Item = (&'a str, Option<&'a str>, &'a [(String, Visibility)])>,
{
    let mut by_table: BTreeMap<String, TableVisibilityAudit> = BTreeMap::new();
    let mut totals = VisibilityCounts::default();
    let mut suspicious_exposures = Vec::new();
    let mut total_fields = 0usize;

    for (table_name, domain, fields) in tables {
        let sensitive_table = is_sensitive_server_only_table(table_name);
        let mut counts = VisibilityCounts::default();

        for (field_name, visibility) in fields {
            counts.record(*visibility);

            if !matches!(visibility, Visibility::Client | Visibility::Web) {
                continue;
            }

            if sensitive_table {
                suspicious_exposures.push(SuspiciousExposure {
                    table: table_name.to_string(),
                    domain: domain.map(str::to_string),
                    field: field_name.clone(),
                    visibility: *visibility,
                    reason: format!("field exposed in server-only sensitive table '{table_name}'"),
                });
            } else if let Some(reason) = suspicious_field_reason(field_name) {
                suspicious_exposures.push(SuspiciousExposure {
                    table: table_name.to_string(),
                    domain: domain.map(str::to_string),
                    field: field_name.clone(),
                    visibility: *visibility,
                    reason,
                });
            }
        }

        let field_count = fields.len();
        total_fields = total_fields.saturating_add(field_count);
        totals.merge(counts);

        by_table.insert(
            table_name.to_string(),
            TableVisibilityAudit {
                table: table_name.to_string(),
                domain: domain.map(str::to_string),
                total_fields: field_count,
                counts,
            },
        );
    }

    VisibilityAuditReport {
        tables_audited: by_table.len(),
        total_fields,
        totals,
        tables: by_table.into_values().collect(),
        suspicious_exposures,
    }
}

/// Audits all canonical tables in `data_dir/tables/` (flat or `<domain>/` subfolders) and
/// produces a JSON-serializable [`VisibilityAuditReport`].
pub fn audit_visibility(data_dir: &Path) -> Result<VisibilityAuditReport, String> {
    let tables_dir = data_dir.join("tables");
    let discovered = discover_tables_recursive(&tables_dir)?;

    type TableAuditRow = (String, Option<String>, Vec<(String, Visibility)>);
    let mut loaded: Vec<TableAuditRow> =
        Vec::with_capacity(discovered.len());
    for (table_name, tbl) in &discovered {
        let meta = load_table_meta_from_path(&tbl.meta_path, table_name, tbl.domain.as_deref())?;
        let fields: Vec<(String, Visibility)> = meta
            .fields
            .iter()
            .map(|(fname, fmeta)| (fname.clone(), fmeta.visibility))
            .collect();
        loaded.push((
            table_name.clone(),
            meta.domain.or_else(|| tbl.domain.clone()),
            fields,
        ));
    }

    let iter = loaded
        .iter()
        .map(|(name, dom, fields)| (name.as_str(), dom.as_deref(), fields.as_slice()));
    Ok(audit_visibility_tables(iter))
}

#[cfg(test)]
mod visibility_audit_tests {
    use super::*;

    #[test]
    fn clean_table_reports_counts_with_zero_suspicious_exposures() {
        let fields = vec![
            ("Code".to_string(), Visibility::Client),
            ("LvLim".to_string(), Visibility::Web),
            ("ServerTickMs".to_string(), Visibility::Server),
            ("QaNote".to_string(), Visibility::Staff),
            ("LaunchDate".to_string(), Visibility::Embargo),
        ];

        let report = audit_visibility_tables([("AmuletItem", Some("items"), fields.as_slice())]);
        assert_eq!(report.tables_audited, 1);
        assert_eq!(report.total_fields, 5);
        assert_eq!(
            report.totals,
            VisibilityCounts {
                client: 1,
                web: 1,
                server: 1,
                staff: 1,
                embargo: 1,
            }
        );
        assert!(report.suspicious_exposures.is_empty());
    }

    #[test]
    fn flags_drop_rate_client_and_unk1_web_exposures() {
        let fields = vec![
            ("Code".to_string(), Visibility::Client),
            ("drop_rate".to_string(), Visibility::Client),
            ("_unk1".to_string(), Visibility::Web),
            ("loot_table_id".to_string(), Visibility::Server),
        ];

        let report =
            audit_visibility_tables([("MonsterCharacter", Some("characters"), fields.as_slice())]);
        assert_eq!(report.tables_audited, 1);
        assert_eq!(report.total_fields, 4);
        assert_eq!(report.suspicious_exposures.len(), 2);
        assert_eq!(report.suspicious_exposures[0].field, "drop_rate");
        assert_eq!(report.suspicious_exposures[0].visibility, Visibility::Client);
        assert_eq!(report.suspicious_exposures[1].field, "_unk1");
        assert_eq!(report.suspicious_exposures[1].visibility, Visibility::Web);
    }
}
