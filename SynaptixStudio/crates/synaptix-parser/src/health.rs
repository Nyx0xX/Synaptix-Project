//! Workspace-wide search (`find_everywhere`) and health check
//! (Client <-> ND <-> Server alignment, relation rule drift, Resource.edf assets).

use std::collections::{BTreeMap, HashMap, HashSet};
use std::path::{Path, PathBuf};

use crate::assets;
use crate::codec::Kind;
use crate::layout::Layout;
use crate::links::{self, Sample};
use crate::workspace::{
    code_column, is_client_item_doc, is_nd_item_doc, name_column, ParserWorkspace,
};

#[derive(Debug, Clone)]
pub struct FindHit {
    pub doc_path: PathBuf,
    pub file_label: String,
    pub table_idx: usize,
    pub table_name: String,
    pub file_row: usize,
    pub col: usize,
    pub col_name: String,
    pub row_label: String,
    pub value: String,
    pub is_extra: bool,
}

pub fn find_everywhere(
    ws: &ParserWorkspace,
    query: &str,
    exact: bool,
    include_numbers: bool,
    max_results: usize,
) -> Vec<FindHit> {
    let needle = query.trim().to_ascii_lowercase();
    if needle.is_empty() {
        return Vec::new();
    }
    let mut hits = Vec::new();
    let mut buf = String::with_capacity(128);

    let mut paths: Vec<&PathBuf> = ws.docs.keys().collect();
    paths.sort();

    for dp in paths {
        let doc = &ws.docs[dp];
        let file_label = ws
            .files
            .iter()
            .find(|f| f.path == *dp)
            .map(|f| f.label.clone())
            .unwrap_or_else(|| {
                dp.file_name()
                    .and_then(|n| n.to_str())
                    .unwrap_or("")
                    .to_string()
            });

        for (ti, tb) in doc.tables.iter().enumerate() {
            let name_col = name_column(tb);
            let code_col = code_column(tb);
            let row_lbl = |r: usize| -> String {
                let mut s = String::new();
                if let Some(nc) = name_col {
                    tb.cell_text(r, nc, &mut s);
                    if !s.trim().is_empty() {
                        return s.trim().chars().take(80).collect();
                    }
                }
                if let Some(cc) = code_col {
                    s.clear();
                    tb.cell_text(r, cc, &mut s);
                    if !s.trim().is_empty() {
                        return s.trim().chars().take(80).collect();
                    }
                }
                format!("row {r}")
            };

            // Real columns
            for (ci, col) in tb.cols.iter().enumerate() {
                let searchable =
                    matches!(col.ty.kind, Kind::Str | Kind::Text | Kind::Code) || include_numbers;
                if !searchable {
                    continue;
                }
                for r in 0..tb.count() {
                    buf.clear();
                    tb.cell_text(r, ci, &mut buf);
                    let lower = buf.to_ascii_lowercase();
                    let matched = if exact {
                        lower == needle
                    } else {
                        lower.contains(&needle)
                    };
                    if matched {
                        hits.push(FindHit {
                            doc_path: dp.clone(),
                            file_label: file_label.clone(),
                            table_idx: ti,
                            table_name: tb.name.clone(),
                            file_row: r,
                            col: ci,
                            col_name: col.name.clone(),
                            row_label: row_lbl(r),
                            value: buf.clone(),
                            is_extra: false,
                        });
                        if hits.len() >= max_results {
                            return hits;
                        }
                    }
                }
            }

            // Joined ND / lookup columns in Table::extra
            for (ei, ex) in tb.extra.iter().enumerate() {
                for (r, val) in ex.values.iter().enumerate() {
                    let lower = val.to_ascii_lowercase();
                    let matched = if exact {
                        lower == needle
                    } else {
                        lower.contains(&needle)
                    };
                    if matched {
                        hits.push(FindHit {
                            doc_path: dp.clone(),
                            file_label: file_label.clone(),
                            table_idx: ti,
                            table_name: tb.name.clone(),
                            file_row: r,
                            col: tb.cols.len() + ei,
                            col_name: ex.name.clone(),
                            row_label: row_lbl(r),
                            value: val.clone(),
                            is_extra: true,
                        });
                        if hits.len() >= max_results {
                            return hits;
                        }
                    }
                }
            }
        }
    }
    hits
}

#[derive(Debug, Clone)]
pub struct ItemHealthEntry {
    pub table_name: String,
    pub detail: String,
    pub issues: Vec<String>,
    pub in_sync: bool,
}

#[derive(Debug, Clone)]
pub struct DriftField {
    pub field: String,
    pub col: u32,
    pub differ: u32,
    pub formula: String,
    pub samples: Vec<Sample>,
}

#[derive(Debug, Clone)]
pub struct RelationHealthEntry {
    pub file_key: String,
    pub table_name: String,
    pub verified_rules: usize,
    pub unverified_rules: usize,
    pub drift_cells: u32,
    pub drifting_fields: Vec<DriftField>,
    pub sync_target_client: bool,
}

#[derive(Debug, Clone)]
pub struct AssetHealthEntry {
    pub table_idx: usize,
    pub table_name: String,
    pub checked: usize,
    pub missing: Vec<(usize, String)>,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum StringBugKind {
    SuspiciousSymbols,
    Mojibake,
    EmptyName,
    DuplicateCode,
    Formatting,
}

impl StringBugKind {
    pub fn label(self) -> &'static str {
        match self {
            Self::SuspiciousSymbols => "Symbols",
            Self::Mojibake => "Mojibake",
            Self::EmptyName => "Empty Name",
            Self::DuplicateCode => "Dup Code",
            Self::Formatting => "Format",
        }
    }
}

#[derive(Debug, Clone)]
pub struct StringBugEntry {
    pub doc_path: PathBuf,
    pub file_label: String,
    pub table_idx: usize,
    pub table_name: String,
    pub file_row: usize,
    pub col: usize,
    pub col_name: String,
    pub kind: StringBugKind,
    pub value: String,
    pub reason: String,
}

#[derive(Debug, Clone)]
pub struct MissingDbEntry {
    pub category: String,
    pub expected_file: String,
    pub detail: String,
    pub table_name: Option<String>,
    pub is_critical: bool,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum ItemAssetIssueKind {
    MissingResourceModel,
    UnmappedIconSlot,
    OutOfBoundsIconSlot,
}

impl ItemAssetIssueKind {
    pub fn label(self) -> &'static str {
        match self {
            Self::MissingResourceModel => "Missing Model",
            Self::UnmappedIconSlot => "Unmapped Icon",
            Self::OutOfBoundsIconSlot => "Bad Icon Slot",
        }
    }
}

#[derive(Debug, Clone)]
pub struct ItemAssetIssue {
    pub doc_path: PathBuf,
    pub table_idx: usize,
    pub table_name: String,
    pub file_row: usize,
    pub code: String,
    pub model_hex: String,
    pub icon_id: String,
    pub kind: ItemAssetIssueKind,
    pub detail: String,
}

#[derive(Debug, Clone, Default)]
pub struct AutoFixReport {
    pub cells_fixed: usize,
    pub files_touched: usize,
    pub skipped: usize,
}

#[derive(Debug, Clone, Default)]
pub struct HealthReport {
    pub item_entries: Vec<ItemHealthEntry>,
    pub item_summary: Option<String>,
    pub relation_entries: Vec<RelationHealthEntry>,
    pub relation_summary: Option<String>,
    pub asset_entries: Vec<AssetHealthEntry>,
    pub asset_loose: usize,
    pub asset_archives: usize,
    pub asset_damaged: Vec<String>,
    pub asset_summary: Option<String>,
    pub string_bug_entries: Vec<StringBugEntry>,
    pub string_bug_summary: Option<String>,
    pub missing_db_entries: Vec<MissingDbEntry>,
    pub missing_db_summary: Option<String>,
    pub item_asset_issues: Vec<ItemAssetIssue>,
    pub item_asset_summary: Option<String>,
    pub good_count: usize,
    pub problem_count: usize,
}

const STRING_BUG_CAP: usize = 2_000;
const EMPTY_NAME_CAP_PER_TABLE: usize = 50;

fn strip_rich_tags(text: &str) -> String {
    let mut out = String::with_capacity(text.len());
    let mut chars = text.char_indices().peekable();
    while let Some((idx, ch)) = chars.next() {
        if ch == '{' {
            if let Some(&(_, '{')) = chars.peek() {
                chars.next();
                continue;
            }
            let rest = &text[idx + 1..];
            if let Some(end_rel) = rest.find('}') {
                let inner = &rest[..end_rel];
                if !inner.is_empty() && !inner.contains('{') && !inner.contains('\n') {
                    let stop = idx + 1 + end_rel;
                    while let Some(&(next_i, _)) = chars.peek() {
                        if next_i <= stop {
                            chars.next();
                        } else {
                            break;
                        }
                    }
                    continue;
                }
            }
            out.push(ch);
        } else if ch == '}' {
            if let Some(&(_, '}')) = chars.peek() {
                chars.next();
                continue;
            }
            out.push(ch);
        } else {
            out.push(ch);
        }
    }
    out
}

fn is_text_display_col(col_name: &str) -> bool {
    let lower = col_name.to_ascii_lowercase();
    lower.contains("name")
        || lower.contains("title")
        || lower.contains("desc")
        || lower.contains("text")
        || lower.contains("hint")
        || lower.contains("help")
        || lower.contains("msg")
        || lower.contains("tooltip")
}

fn is_name_or_code_col(col_name: &str) -> bool {
    let lower = col_name.to_ascii_lowercase();
    lower == "name"
        || lower == "npcname"
        || lower == "code"
        || lower == "title"
        || lower.ends_with("name")
        || lower.ends_with("code")
}

fn is_valid_latin_char(ch: char) -> bool {
    matches!(
        ch,
        '\u{00C0}'..='\u{00D6}'
            | '\u{00D8}'..='\u{00F6}'
            | '\u{00F8}'..='\u{024F}'
            | '\u{2013}'
            | '\u{2014}'
            | '\u{2018}'
            | '\u{2019}'
            | '\u{201C}'
            | '\u{201D}'
            | '\u{2022}'
            | '\u{2026}'
            | '\u{2122}'
            | '\u{00B0}'
            | '\u{00B7}'
    )
}

fn has_utf8_latin1_mojibake(s: &str) -> bool {
    let mut chars = s.chars().peekable();
    while let Some(ch) = chars.next() {
        if ('\u{0080}'..='\u{009F}').contains(&ch) {
            return true;
        }
        if ch == 'Ã' {
            if let Some(&next) = chars.peek() {
                if ('\u{0080}'..='\u{00BF}').contains(&next) {
                    return true;
                }
            }
        } else if ch == 'Â' {
            if let Some(&next) = chars.peek() {
                if ('\u{00A0}'..='\u{00BF}').contains(&next) {
                    return true;
                }
            }
        } else if ch == 'â' {
            if let Some(&next) = chars.peek() {
                if next == '€' {
                    return true;
                }
            }
        }
    }
    false
}

/// Inspects a single cell string for symbol corruption, mojibake, or bracket/whitespace formatting bugs.
pub fn inspect_string_bug(
    text: &str,
    col_name: &str,
    is_rich: bool,
    is_latin_locale: bool,
) -> Option<(StringBugKind, String)> {
    if text.trim().is_empty() {
        return None;
    }

    for ch in text.chars() {
        if ch == '\u{FFFD}' {
            return Some((
                StringBugKind::SuspiciousSymbols,
                "Contains replacement character U+FFFD".to_string(),
            ));
        }
        if (ch as u32) < 0x20 && ch != '\t' && ch != '\r' && ch != '\n' {
            return Some((
                StringBugKind::SuspiciousSymbols,
                format!("Contains control character 0x{:02X}", ch as u32),
            ));
        }
    }

    let cleaned_owned;
    let cleaned: &str = if is_rich {
        cleaned_owned = strip_rich_tags(text);
        &cleaned_owned
    } else {
        text
    };

    for pat in ["?!", "#$", "%^", "^&", "???"] {
        if cleaned.contains(pat) {
            return Some((
                StringBugKind::SuspiciousSymbols,
                format!("Garbled symbol run '{pat}'"),
            ));
        }
    }

    if is_text_display_col(col_name) {
        const ABNORMAL_SYMBOLS: &[char] = &['@', '#', '$', '^', '{', '}', '|', '\\', '`'];
        if let Some(ch) = cleaned.chars().find(|c| ABNORMAL_SYMBOLS.contains(c)) {
            return Some((
                StringBugKind::SuspiciousSymbols,
                format!("Stray symbol '{ch}' in {col_name}"),
            ));
        }
    }

    if has_utf8_latin1_mojibake(cleaned) {
        return Some((
            StringBugKind::Mojibake,
            "UTF-8/Latin-1 mojibake sequence detected".to_string(),
        ));
    }

    if is_latin_locale && !cleaned.is_ascii() {
        let mut high_latin_run = 0usize;
        for ch in cleaned.chars() {
            if !ch.is_ascii() {
                if !is_valid_latin_char(ch) {
                    return Some((
                        StringBugKind::Mojibake,
                        format!(
                            "Unexpected non-ASCII character '{ch}' (U+{:04X}) in Latin locale",
                            ch as u32
                        ),
                    ));
                }
                if ('\u{00C0}'..='\u{00FF}').contains(&ch) {
                    high_latin_run += 1;
                    if high_latin_run >= 3 {
                        return Some((
                            StringBugKind::Mojibake,
                            "Suspected CP949/Latin-1 mojibake sequence".to_string(),
                        ));
                    }
                } else {
                    high_latin_run = 0;
                }
            } else {
                high_latin_run = 0;
            }
        }
    }

    if is_name_or_code_col(col_name) && text != text.trim() {
        return Some((
            StringBugKind::Formatting,
            format!("Leading or trailing whitespace in {col_name}"),
        ));
    }

    let mut sq_depth = 0i32;
    let mut paren_depth = 0i32;
    for ch in cleaned.chars() {
        match ch {
            '[' => sq_depth += 1,
            ']' => {
                sq_depth -= 1;
                if sq_depth < 0 {
                    return Some((
                        StringBugKind::Formatting,
                        "Unmatched ']' bracket".to_string(),
                    ));
                }
            }
            '(' => paren_depth += 1,
            ')' => {
                paren_depth -= 1;
                if paren_depth < 0 {
                    return Some((
                        StringBugKind::Formatting,
                        "Unmatched ')' parenthesis".to_string(),
                    ));
                }
            }
            _ => {}
        }
    }
    if sq_depth > 0 {
        return Some((
            StringBugKind::Formatting,
            "Unclosed '[' bracket".to_string(),
        ));
    }
    if paren_depth > 0 {
        return Some((
            StringBugKind::Formatting,
            "Unclosed '(' parenthesis".to_string(),
        ));
    }

    None
}

fn keep_two_digits(code: &str) -> String {
    let bytes = code.as_bytes();
    let mut d = 2.min(bytes.len());
    while d < bytes.len() && bytes[d].is_ascii_alphabetic() {
        d += 1;
    }
    if code.len().saturating_sub(d) <= 2 {
        return code.to_string();
    }
    format!(
        "{}{}{}",
        &code[..d],
        "0".repeat(code.len() - d - 2),
        &code[code.len() - 2..]
    )
}

pub fn run_health_check(
    ws: &mut ParserWorkspace,
    client_root_for_assets: Option<&Path>,
) -> HealthReport {
    let mut report = HealthReport::default();

    // 1. Item health: open Item.edf, NDItem.edf, and matching server scripts
    let item_paths: Vec<PathBuf> = ws
        .files
        .iter()
        .filter(|f| !f.linked || ws.folder_side == "server")
        .filter(|f| {
            f.path
                .file_stem()
                .and_then(|s| s.to_str())
                .is_some_and(|s| s.eq_ignore_ascii_case("item"))
        })
        .map(|f| f.path.clone())
        .collect();
    for p in &item_paths {
        let _ = ws.open_file(p);
    }

    let client_item_path = item_paths
        .iter()
        .find(|p| ws.doc(p).is_some_and(is_client_item_doc))
        .cloned();

    if let Some(ref cip) = client_item_path {
        let table_names: HashSet<String> = ws
            .doc(cip)
            .map(|d| {
                d.tables
                    .iter()
                    .map(|t| t.name.to_ascii_lowercase())
                    .collect()
            })
            .unwrap_or_default();

        let to_open: Vec<PathBuf> = ws
            .files
            .iter()
            .filter(|f| {
                let stem = f
                    .path
                    .file_stem()
                    .and_then(|s| s.to_str())
                    .unwrap_or("")
                    .to_ascii_lowercase();
                stem == "nditem"
                    || table_names.contains(&stem)
                    || (stem.ends_with("_str") && table_names.contains(&stem[..stem.len() - 4]))
            })
            .map(|f| f.path.clone())
            .collect();
        for p in to_open {
            let _ = ws.open_file(&p);
        }

        let client_doc = ws.doc(cip).unwrap();
        let nd_docs: Vec<(&PathBuf, &crate::doc::Document)> =
            ws.docs.iter().filter(|(_, d)| is_nd_item_doc(d)).collect();
        let servers: HashMap<String, &crate::doc::Document> = ws
            .docs
            .values()
            .filter(|d| d.layout() == Layout::Server)
            .filter_map(|d| {
                let stem = d.path.file_stem()?.to_str()?.to_ascii_lowercase();
                Some((stem, d))
            })
            .collect();

        let mut skipped = 0usize;
        let mut item_good = 0usize;
        let mut item_prob = 0usize;

        for t in &client_doc.tables {
            let Some(cc) = code_column(t) else {
                skipped += 1;
                continue;
            };
            if t.generic {
                skipped += 1;
                continue;
            }
            let n = t.count();
            let mut parts = vec![format!("client {n}")];
            let mut issues = Vec::new();

            for (ndp, nd) in &nd_docs {
                if let Some(names) = nd
                    .tables
                    .iter()
                    .find(|x| x.name == format!("{} Names", t.name))
                {
                    parts.push(format!("names {}", names.count()));
                    if names.count() != n {
                        let nd_name = ndp
                            .file_name()
                            .and_then(|s| s.to_str())
                            .unwrap_or("NDItem.edf");
                        issues.push(format!(
                            "{nd_name}: {} names for {n} items",
                            names.count()
                        ));
                    }
                }
            }

            if let Some(srv) = servers.get(&t.name.to_ascii_lowercase()) {
                if srv.tables.len() == 1 {
                    let st = &srv.tables[0];
                    parts.push(format!("server {}", st.count()));
                    let srv_name = srv
                        .path
                        .file_name()
                        .and_then(|s| s.to_str())
                        .unwrap_or("server.dat");
                    if st.count() != n {
                        issues.push(format!("{srv_name}: {} rows, client has {n}", st.count()));
                    }
                    if let Some(sc) = st.cols.iter().position(|c| c.name.eq_ignore_ascii_case("Code")) {
                        let mut mism = 0usize;
                        let mut lossy = 0usize;
                        let mut c_buf = String::new();
                        let mut s_buf = String::new();
                        for r in 0..n.min(st.count()) {
                            c_buf.clear();
                            s_buf.clear();
                            t.cell_text(r, cc, &mut c_buf);
                            st.cell_text(r, sc, &mut s_buf);
                            if c_buf.eq_ignore_ascii_case(&s_buf) {
                                continue;
                            }
                            let field = t.field(r, cc);
                            let mut enc = vec![0u8; t.cols[cc].ty.size];
                            if t.cols[cc].ty.encode(&s_buf, &mut enc).is_ok() && enc == field {
                                continue;
                            }
                            let mut trunc = vec![0u8; t.cols[cc].ty.size];
                            if t.cols[cc]
                                .ty
                                .encode(&keep_two_digits(&s_buf), &mut trunc)
                                .is_ok()
                                && trunc == field
                            {
                                lossy += 1;
                                continue;
                            }
                            mism += 1;
                            if mism <= 5 {
                                issues.push(format!("row {r}: client {c_buf} != server {s_buf}"));
                            }
                        }
                        if mism > 5 {
                            issues.push(format!("... {} more code mismatches", mism - 5));
                        }
                        if mism == 0 && st.count() == n {
                            parts.push("codes match".to_string());
                        }
                        if lossy > 0 {
                            parts.push(format!("{lossy} codes use 3 digits (client keeps 2)"));
                        }
                    }
                }
            }

            let in_sync = issues.is_empty();
            if in_sync {
                item_good += 1;
            } else {
                item_prob += 1;
            }
            report.item_entries.push(ItemHealthEntry {
                table_name: t.name.clone(),
                detail: parts.join(" · "),
                issues,
                in_sync,
            });
        }
        report.good_count += item_good;
        report.problem_count += item_prob;
        report.item_summary = Some(format!(
            "{} item tables vs {} ND files · {} server scripts{}",
            item_good + item_prob,
            nd_docs.len(),
            servers.len(),
            if skipped > 0 {
                format!(" ({skipped} without a code column)")
            } else {
                String::new()
            }
        ));
    }

    // 2. Relation health
    if let Some(ref set) = ws.links {
        let docs = ws.link_docs_view();
        let checks = links::check_all(set, &docs, 5);
        let mut grouped: BTreeMap<(String, String), Vec<links::RuleCheck>> = BTreeMap::new();
        for c in checks {
            grouped
                .entry((c.file.clone(), c.table.clone()))
                .or_default()
                .push(c);
        }
        let mut verified_total = 0usize;
        let mut drift_total = 0u32;
        for ((file_key, table_name), list) in grouped {
            let verified: Vec<_> = list.iter().filter(|c| c.verified()).collect();
            let unverified_rules = list.len() - verified.len();
            verified_total += verified.len();
            let mut drifting: Vec<DriftField> = verified
                .iter()
                .filter(|c| c.differ > 0)
                .map(|c| DriftField {
                    field: c.field.clone(),
                    col: c.col,
                    differ: c.differ,
                    formula: c.formula.clone(),
                    samples: c.samples.clone(),
                })
                .collect();
            drifting.sort_by(|a, b| b.differ.cmp(&a.differ));
            let drift_cells: u32 = drifting.iter().map(|d| d.differ).sum();
            drift_total += drift_cells;
            if verified.is_empty() && drift_cells == 0 {
                continue;
            }
            if drift_cells == 0 {
                report.good_count += 1;
            } else {
                report.problem_count += 1;
            }
            let sync_target_client = file_key.starts_with("client:");
            report.relation_entries.push(RelationHealthEntry {
                file_key,
                table_name,
                verified_rules: verified.len(),
                unverified_rules,
                drift_cells,
                drifting_fields: drifting,
                sync_target_client,
            });
        }
        report.relation_summary = Some(if verified_total == 0 {
            "relation targets aren't in this workspace".to_string()
        } else if drift_total > 0 {
            format!("{verified_total} relations verified · {drift_total} cells drift from server")
        } else {
            format!("{verified_total} relations verified · client matches server")
        });
    }

    // 3. Asset health (Resource.edf)
    let res_path = ws
        .files
        .iter()
        .find(|f| {
            !f.linked
                && f.path
                    .file_name()
                    .and_then(|n| n.to_str())
                    .is_some_and(|n| n.eq_ignore_ascii_case("Resource.edf"))
        })
        .map(|f| f.path.clone());
    if let Some(rp) = res_path {
        if ws.open_file(&rp).is_ok() {
            let root = client_root_for_assets
                .map(Path::to_path_buf)
                .or_else(|| rp.parent().and_then(|p| p.parent()).map(Path::to_path_buf));
            if let Some(asset_root) = root {
                if asset_root.is_dir() {
                    let ix = assets::index(&asset_root);
                    let doc = ws.doc(&rp).unwrap();
                    let reps = assets::check(doc, &ix);
                    let mut checked_all = 0usize;
                    let mut missing_all = 0usize;
                    for r in reps {
                        checked_all += r.checked;
                        missing_all += r.missing.len();
                        if r.missing.is_empty() {
                            report.good_count += 1;
                        } else {
                            report.problem_count += 1;
                        }
                        report.asset_entries.push(AssetHealthEntry {
                            table_idx: r.table,
                            table_name: doc.tables[r.table].name.clone(),
                            checked: r.checked,
                            missing: r.missing,
                        });
                    }
                    report.problem_count += ix.damaged.len();
                    report.asset_loose = ix.loose;
                    report.asset_archives = ix.archives;
                    report.asset_damaged = ix.damaged;
                    report.asset_summary = Some(format!(
                        "{checked_all} assets vs {} files + {} archives: {missing_all} not found",
                        report.asset_loose, report.asset_archives
                    ));
                }
            }
        }
    }

    // 4. String Bug Scan
    run_string_bug_scan(ws, client_item_path.as_deref(), &mut report);

    // 5. Missing Database Scan
    run_missing_db_scan(ws, client_item_path.as_deref(), &mut report);

    // 6. Cross-Asset Integrity Scan (Item.edf Model -> Resource.edf & Icon -> item.spr)
    run_item_asset_integrity_scan(ws, client_item_path.as_deref(), client_root_for_assets, &mut report);

    report
}

fn file_label_of(ws: &ParserWorkspace, path: &Path) -> String {
    ws.files
        .iter()
        .find(|f| crate::workspace::same_path(&f.path, path))
        .map(|f| f.label.clone())
        .unwrap_or_else(|| {
            path.file_name()
                .and_then(|n| n.to_str())
                .unwrap_or("")
                .to_string()
        })
}

fn push_string_bug(report: &mut HealthReport, total: &mut usize, entry: StringBugEntry) {
    *total += 1;
    if report.string_bug_entries.len() < STRING_BUG_CAP {
        report.string_bug_entries.push(entry);
    }
}

fn is_latin_locale(locale: &str) -> bool {
    let enc = crate::encoding::encoding_for_locale(locale);
    matches!(
        enc,
        crate::encoding::TextEncoding::Latin1
            | crate::encoding::TextEncoding::Windows1252
            | crate::encoding::TextEncoding::Windows1254
    )
}

fn is_non_latin_multilang_col(col_name: &str) -> bool {
    let lower = col_name.to_ascii_lowercase();
    ["_kr_", "_ch_", "_jp_", "_ru_", "_tp_", "_th_", "_tw_", "_cn_"]
        .iter()
        .any(|tag| lower.contains(tag))
}

fn run_string_bug_scan(
    ws: &mut ParserWorkspace,
    client_item_path: Option<&Path>,
    report: &mut HealthReport,
) {
    let latin = is_latin_locale(&ws.locale);
    let mut scan_paths: Vec<PathBuf> = Vec::new();
    let mut seen_paths: HashSet<String> = HashSet::new();
    let mut push_path = |p: &Path| {
        let key = crate::workspace::norm_path(p)
            .to_string_lossy()
            .to_ascii_lowercase();
        if seen_paths.insert(key) {
            scan_paths.push(p.to_path_buf());
        }
    };

    if let Some(cip) = client_item_path {
        push_path(cip);
    }

    let file_paths: Vec<PathBuf> = ws
        .files
        .iter()
        .filter(|f| {
            let ext_edf = f
                .path
                .extension()
                .is_some_and(|e| e.eq_ignore_ascii_case("edf"));
            let ext_dat = f
                .path
                .extension()
                .is_some_and(|e| e.eq_ignore_ascii_case("dat"));
            let stem = f
                .path
                .file_stem()
                .and_then(|s| s.to_str())
                .unwrap_or("")
                .to_ascii_lowercase();
            if ext_dat && (f.linked || ws.folder_side == "server") {
                return true;
            }
            if ext_edf && !f.linked {
                if ws.in_locale(&f.path) && stem.starts_with("nd") {
                    return true;
                }
                if (stem == "hint" || stem == "uihelp" || stem == "pcroom")
                    && (ws.in_locale(&f.path) || !ws.in_any_locale(&f.path))
                {
                    return true;
                }
            }
            false
        })
        .map(|f| f.path.clone())
        .collect();

    for p in file_paths {
        push_path(&p);
    }
    scan_paths.sort();

    for p in &scan_paths {
        let _ = ws.open_file(p);
    }

    let mut total_bugs = 0usize;
    let mut scanned_files = 0usize;
    let mut buf = String::with_capacity(128);
    let mut code_buf = String::with_capacity(64);
    let mut name_buf = String::with_capacity(128);

    for p in &scan_paths {
        let Some(doc) = ws.doc(p) else {
            continue;
        };
        scanned_files += 1;
        let label = file_label_of(ws, p);
        let is_item_edf = client_item_path
            .is_some_and(|cip| crate::workspace::same_path(cip, p));
        let is_server_dat = doc.layout() == Layout::Server;
        let is_str_dat = p
            .file_stem()
            .and_then(|s| s.to_str())
            .is_some_and(|s| s.to_ascii_lowercase().ends_with("_str"));
        let is_rich_doc = matches!(doc.layout(), Layout::Hint | Layout::UiHelp);

        for (ti, tb) in doc.tables.iter().enumerate() {
            // 4a. Per-cell string bug inspection
            for (ci, col) in tb.cols.iter().enumerate() {
                if !matches!(col.ty.kind, Kind::Str | Kind::Text | Kind::Code)
                    || col.ty.label == "blob16"
                {
                    continue;
                }
                if is_item_edf
                    && !col.name.eq_ignore_ascii_case("Code")
                    && !col.name.eq_ignore_ascii_case("Name")
                {
                    continue;
                }
                let is_rich = is_rich_doc || col.ty.label == "rich";
                let check_latin = latin && !is_non_latin_multilang_col(&col.name);
                for r in 0..tb.count() {
                    buf.clear();
                    tb.cell_text(r, ci, &mut buf);
                    if let Some((kind, reason)) = inspect_string_bug(&buf, &col.name, is_rich, check_latin)
                    {
                        push_string_bug(
                            report,
                            &mut total_bugs,
                            StringBugEntry {
                                doc_path: doc.path.clone(),
                                file_label: label.clone(),
                                table_idx: ti,
                                table_name: tb.name.clone(),
                                file_row: r,
                                col: ci,
                                col_name: col.name.clone(),
                                kind,
                                value: buf.clone(),
                                reason,
                            },
                        );
                    }
                }
            }

            // 4b. EmptyName: non-empty Code with empty Name in Server table
            if is_server_dat {
                if let (Some(cc), Some(nc)) = (
                    code_column(tb),
                    tb.cols.iter().position(|c| {
                        c.name.eq_ignore_ascii_case("Name")
                            || c.name.eq_ignore_ascii_case("NPCName")
                    }),
                ) {
                    let mut empty_in_table = 0usize;
                    for r in 0..tb.count() {
                        code_buf.clear();
                        name_buf.clear();
                        tb.cell_text(r, cc, &mut code_buf);
                        tb.cell_text(r, nc, &mut name_buf);
                        if !code_buf.trim().is_empty() && name_buf.trim().is_empty() {
                            push_string_bug(
                                report,
                                &mut total_bugs,
                                StringBugEntry {
                                    doc_path: doc.path.clone(),
                                    file_label: label.clone(),
                                    table_idx: ti,
                                    table_name: tb.name.clone(),
                                    file_row: r,
                                    col: nc,
                                    col_name: tb.cols[nc].name.clone(),
                                    kind: StringBugKind::EmptyName,
                                    value: code_buf.clone(),
                                    reason: format!(
                                        "Empty {} for Code '{}'",
                                        tb.cols[nc].name,
                                        code_buf.trim()
                                    ),
                                },
                            );
                            empty_in_table += 1;
                            if empty_in_table >= EMPTY_NAME_CAP_PER_TABLE {
                                break;
                            }
                        }
                    }
                }
            }

            // 4c. EmptyName: non-empty Code in Item.edf with empty Name in NDItem.edf
            if is_nd_item_doc(doc) {
                if let Some(client_doc) = client_item_path.and_then(|cip| ws.doc(cip)) {
                    if let Some(nc) = tb
                        .cols
                        .iter()
                        .position(|c| c.name.eq_ignore_ascii_case("Name"))
                    {
                        if let Some(item_t) = client_doc.tables.iter().find(|it| {
                            tb.name.eq_ignore_ascii_case(&format!("{} Names", it.name))
                        }) {
                            if let Some(cc) = code_column(item_t) {
                                let mut empty_in_table = 0usize;
                                for r in 0..tb.count().min(item_t.count()) {
                                    code_buf.clear();
                                    name_buf.clear();
                                    item_t.cell_text(r, cc, &mut code_buf);
                                    tb.cell_text(r, nc, &mut name_buf);
                                    if !code_buf.trim().is_empty() && name_buf.trim().is_empty() {
                                        push_string_bug(
                                            report,
                                            &mut total_bugs,
                                            StringBugEntry {
                                                doc_path: doc.path.clone(),
                                                file_label: label.clone(),
                                                table_idx: ti,
                                                table_name: tb.name.clone(),
                                                file_row: r,
                                                col: nc,
                                                col_name: tb.cols[nc].name.clone(),
                                                kind: StringBugKind::EmptyName,
                                                value: code_buf.clone(),
                                                reason: format!(
                                                    "Empty Name for Item Code '{}'",
                                                    code_buf.trim()
                                                ),
                                            },
                                        );
                                        empty_in_table += 1;
                                        if empty_in_table >= EMPTY_NAME_CAP_PER_TABLE {
                                            break;
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // 4d. DuplicateCode: two non-empty rows in same server .dat with same Code (case-insensitive)
            if is_server_dat && !is_str_dat {
                if let Some(cc) = code_column(tb) {
                    let mut seen: HashMap<String, usize> = HashMap::new();
                    for r in 0..tb.count() {
                        code_buf.clear();
                        tb.cell_text(r, cc, &mut code_buf);
                        let trimmed = code_buf.trim();
                        if trimmed.is_empty() {
                            continue;
                        }
                        let lower = trimmed.to_ascii_lowercase();
                        if let Some(&first_row) = seen.get(&lower) {
                            push_string_bug(
                                report,
                                &mut total_bugs,
                                StringBugEntry {
                                    doc_path: doc.path.clone(),
                                    file_label: label.clone(),
                                    table_idx: ti,
                                    table_name: tb.name.clone(),
                                    file_row: r,
                                    col: cc,
                                    col_name: tb.cols[cc].name.clone(),
                                    kind: StringBugKind::DuplicateCode,
                                    value: trimmed.to_string(),
                                    reason: format!(
                                        "Duplicate Code '{}' (first seen at row {first_row})",
                                        trimmed
                                    ),
                                },
                            );
                        } else {
                            seen.insert(lower, r);
                        }
                    }
                }
            }
        }
    }

    if total_bugs > 0 {
        report.problem_count += total_bugs;
        let shown = report.string_bug_entries.len();
        report.string_bug_summary = Some(if total_bugs > shown {
            format!("{total_bugs} string bugs across {scanned_files} files (showing first {shown})")
        } else {
            format!("{total_bugs} string bugs across {scanned_files} files")
        });
    } else if scanned_files > 0 {
        report.string_bug_summary = Some(format!("0 string bugs across {scanned_files} files"));
    }
}

fn run_missing_db_scan(
    ws: &ParserWorkspace,
    client_item_path: Option<&Path>,
    report: &mut HealthReport,
) {
    let has_client = ws.client_dir().is_some() || ws.folder_side == "client";
    let has_server = ws.server_dir().is_some()
        || ws.linked_dir.is_some()
        || ws.files.iter().any(|f| {
            f.path
                .extension()
                .is_some_and(|e| e.eq_ignore_ascii_case("dat"))
        });

    let mut checked = 0usize;

    if has_client {
        let root_edfs: HashSet<String> = ws
            .files
            .iter()
            .filter(|f| {
                !f.linked
                    && !ws.in_any_locale(&f.path)
                    && f.path
                        .extension()
                        .is_some_and(|e| e.eq_ignore_ascii_case("edf"))
            })
            .filter_map(|f| {
                f.path
                    .file_name()
                    .and_then(|n| n.to_str())
                    .map(|n| n.to_ascii_lowercase())
            })
            .collect();

        const CORE_CLIENT_CRITICAL: &[&str] = &[
            "Item.edf",
            "Character.edf",
            "PlayerCharacter.edf",
            "SkillForce.edf",
            "Quest.edf",
            "Store.edf",
            "Map.edf",
            "Resource.edf",
        ];
        const CORE_CLIENT_OPTIONAL: &[&str] = &[
            "ItemCombine.edf",
            "ItemSetEffect.edf",
            "ItemCash.edf",
            "ItemPremium.edf",
            "ItemTimer.edf",
        ];

        for &name in CORE_CLIENT_CRITICAL {
            checked += 1;
            if !root_edfs.contains(&name.to_ascii_lowercase()) {
                report.missing_db_entries.push(MissingDbEntry {
                    category: "Client Core".to_string(),
                    expected_file: name.to_string(),
                    detail: format!("Core client database {name} not found in client folder"),
                    table_name: None,
                    is_critical: true,
                });
            }
        }
        for &name in CORE_CLIENT_OPTIONAL {
            checked += 1;
            if !root_edfs.contains(&name.to_ascii_lowercase()) {
                report.missing_db_entries.push(MissingDbEntry {
                    category: "Client Core".to_string(),
                    expected_file: name.to_string(),
                    detail: format!("Client database {name} not found in client folder"),
                    table_name: None,
                    is_critical: false,
                });
            }
        }

        let locale_edfs: HashSet<String> = ws
            .files
            .iter()
            .filter(|f| {
                !f.linked
                    && ws.in_locale(&f.path)
                    && f.path
                        .extension()
                        .is_some_and(|e| e.eq_ignore_ascii_case("edf"))
            })
            .filter_map(|f| {
                f.path
                    .file_name()
                    .and_then(|n| n.to_str())
                    .map(|n| n.to_ascii_lowercase())
            })
            .collect();

        const LOCALE_ND_CRITICAL: &[&str] = &[
            "NDItem.edf",
            "NDCharacter.edf",
            "NDPlayerCharacter.edf",
            "NDSkillForce.edf",
            "NDQuest.edf",
            "NDStore.edf",
            "NDMap.edf",
        ];
        const LOCALE_RICH_OPTIONAL: &[&str] = &["Hint.edf", "UIHelp.edf"];

        for &name in LOCALE_ND_CRITICAL {
            checked += 1;
            if !locale_edfs.contains(&name.to_ascii_lowercase()) {
                report.missing_db_entries.push(MissingDbEntry {
                    category: "Client Locale".to_string(),
                    expected_file: name.to_string(),
                    detail: format!("Locale '{}' file {name} not found", ws.locale),
                    table_name: None,
                    is_critical: true,
                });
            }
        }
        for &name in LOCALE_RICH_OPTIONAL {
            checked += 1;
            let lower = name.to_ascii_lowercase();
            if !locale_edfs.contains(&lower) && !root_edfs.contains(&lower) {
                report.missing_db_entries.push(MissingDbEntry {
                    category: "Client Locale".to_string(),
                    expected_file: name.to_string(),
                    detail: format!("Help/hint file {name} not found for locale '{}'", ws.locale),
                    table_name: None,
                    is_critical: false,
                });
            }
        }
    }

    if has_server {
        let server_dats: HashSet<String> = ws
            .files
            .iter()
            .filter(|f| {
                f.path
                    .extension()
                    .is_some_and(|e| e.eq_ignore_ascii_case("dat"))
            })
            .filter_map(|f| {
                f.path
                    .file_name()
                    .and_then(|n| n.to_str())
                    .map(|n| n.to_ascii_lowercase())
            })
            .collect();

        if let Some(client_doc) = client_item_path.and_then(|cip| ws.doc(cip)) {
            for (ti, t) in client_doc.tables.iter().take(44).enumerate() {
                if t.generic || t.name.trim().is_empty() {
                    continue;
                }
                let dat_name = format!("{}.dat", t.name);
                let str_name = format!("{}_str.dat", t.name);
                checked += 2;
                if !server_dats.contains(&dat_name.to_ascii_lowercase()) {
                    report.missing_db_entries.push(MissingDbEntry {
                        category: "Server Item".to_string(),
                        expected_file: dat_name,
                        detail: format!(
                            "Missing server counterpart for Item.edf table #{ti} ({})",
                            t.name
                        ),
                        table_name: Some(t.name.clone()),
                        is_critical: true,
                    });
                }
                if !server_dats.contains(&str_name.to_ascii_lowercase()) {
                    report.missing_db_entries.push(MissingDbEntry {
                        category: "Server Item String".to_string(),
                        expected_file: str_name,
                        detail: format!(
                            "Missing server string table for Item.edf table #{ti} ({})",
                            t.name
                        ),
                        table_name: Some(t.name.clone()),
                        is_critical: false,
                    });
                }
            }
        }

        const CORE_SERVER_FILES: &[&str] = &[
            "MonsterCharacter.dat",
            "NPCharacter.dat",
            "Skill.dat",
            "Force.dat",
            "StoreList.dat",
            "BoxItemOut.dat",
            "ItemUpgrade.dat",
            "PotionItemEffect.dat",
            "SetItemEff.dat",
        ];
        for &name in CORE_SERVER_FILES {
            checked += 1;
            if !server_dats.contains(&name.to_ascii_lowercase()) {
                report.missing_db_entries.push(MissingDbEntry {
                    category: "Server Core".to_string(),
                    expected_file: name.to_string(),
                    detail: format!("Core server script {name} not found"),
                    table_name: None,
                    is_critical: true,
                });
            }
        }
    }

    if !report.missing_db_entries.is_empty() {
        let critical = report
            .missing_db_entries
            .iter()
            .filter(|e| e.is_critical)
            .count();
        report.problem_count += report.missing_db_entries.len();
        report.missing_db_summary = Some(format!(
            "{} missing database files ({critical} critical)",
            report.missing_db_entries.len()
        ));
    } else if checked > 0 {
        report.missing_db_summary = Some(format!("0 missing files ({checked} checked)"));
    }
}

fn run_item_asset_integrity_scan(
    ws: &mut ParserWorkspace,
    client_item_path: Option<&Path>,
    client_root_for_assets: Option<&Path>,
    report: &mut HealthReport,
) {
    let Some(item_path) = client_item_path else {
        return;
    };
    if ws.open_file(item_path).is_err() {
        return;
    }

    let res_path = ws
        .files
        .iter()
        .find(|f| {
            !f.linked
                && f.path
                    .file_name()
                    .and_then(|n| n.to_str())
                    .is_some_and(|n| n.eq_ignore_ascii_case("Resource.edf"))
        })
        .map(|f| f.path.clone());
    let mut resource_ids: HashSet<String> = HashSet::new();
    let mut has_resource = false;
    if let Some(ref rp) = res_path {
        if ws.open_file(rp).is_ok() {
            if let Some(rdoc) = ws.doc(rp) {
                has_resource = true;
                let mut buf = String::new();
                for rt in &rdoc.tables {
                    if let Some(ci) = rt.cols.iter().position(|c| {
                        c.name.eq_ignore_ascii_case("ID")
                            || c.name.eq_ignore_ascii_case("Index")
                            || c.name.eq_ignore_ascii_case("Code")
                    }) {
                        for r in 0..rt.count() {
                            buf.clear();
                            rt.cell_text(r, ci, &mut buf);
                            let t = buf.trim().to_ascii_lowercase();
                            if !t.is_empty() && t != "0" && t != "00000000" {
                                resource_ids.insert(t);
                            }
                        }
                    }
                }
            }
        }
    }

    let client_root = client_root_for_assets
        .map(Path::to_path_buf)
        .or_else(|| ws.client_dir().and_then(|cd| crate::item_importer::resolve_client_root(&cd)));
    let spr_doc = crate::item_importer::detect_default_base_item_spr(client_root.as_deref())
        .and_then(|p| synaptix_sprite::open_item_spr_lazy(&p).ok());

    let Some(item_doc) = ws.doc(item_path) else {
        return;
    };

    let mut checked = 0usize;
    let mut total_issues = 0usize;
    let mut cbuf = String::new();
    let mut mbuf = String::new();
    let mut ibuf = String::new();

    for (ti, tb) in item_doc.tables.iter().enumerate().take(44) {
        let cc = code_column(tb);
        let mc = tb.cols.iter().position(|c| c.name.eq_ignore_ascii_case("Model"));
        let ic = tb
            .cols
            .iter()
            .position(|c| c.name.eq_ignore_ascii_case("Icon") || c.name.eq_ignore_ascii_case("IconID"));
        if mc.is_none() && ic.is_none() {
            continue;
        }
        for r in 0..tb.count() {
            cbuf.clear();
            mbuf.clear();
            ibuf.clear();
            if let Some(c) = cc {
                tb.cell_text(r, c, &mut cbuf);
            }
            if let Some(m) = mc {
                tb.cell_text(r, m, &mut mbuf);
            }
            if let Some(i) = ic {
                tb.cell_text(r, i, &mut ibuf);
            }
            let code = cbuf.trim().to_string();
            let model_hex = mbuf.trim().to_string();
            let icon_id = ibuf.trim().to_string();
            if code.is_empty() || model_hex.is_empty() || model_hex == "00000000" || model_hex == "0" {
                continue;
            }
            checked += 1;

            if has_resource && !resource_ids.contains(&model_hex.to_ascii_lowercase()) {
                total_issues += 1;
                if report.item_asset_issues.len() < 500 {
                    report.item_asset_issues.push(ItemAssetIssue {
                        doc_path: item_doc.path.clone(),
                        table_idx: ti,
                        table_name: tb.name.clone(),
                        file_row: r,
                        code: code.clone(),
                        model_hex: model_hex.clone(),
                        icon_id: icon_id.clone(),
                        kind: ItemAssetIssueKind::MissingResourceModel,
                        detail: format!("Model 0x{model_hex} not found in Resource.edf"),
                    });
                }
            }

            if let (Some(ref spr), Some(mid), Ok(iid)) = (
                &spr_doc,
                synaptix_sprite::parse_model_hex(&model_hex),
                icon_id.parse::<u32>(),
            ) {
                if let Some((sheet, local)) = synaptix_sprite::resolve_item_icon_sheet(mid, iid) {
                    if synaptix_sprite::resolve_slot_in_doc(spr, mid, iid, 64).is_none() {
                        total_issues += 1;
                        if report.item_asset_issues.len() < 500 {
                            report.item_asset_issues.push(ItemAssetIssue {
                                doc_path: item_doc.path.clone(),
                                table_idx: ti,
                                table_name: tb.name.clone(),
                                file_row: r,
                                code: code.clone(),
                                model_hex: model_hex.clone(),
                                icon_id: icon_id.clone(),
                                kind: ItemAssetIssueKind::OutOfBoundsIconSlot,
                                detail: format!("Sheet #{sheet} slot #{local} exceeds item.spr bounds"),
                            });
                        }
                    }
                } else {
                    total_issues += 1;
                    if report.item_asset_issues.len() < 500 {
                        report.item_asset_issues.push(ItemAssetIssue {
                            doc_path: item_doc.path.clone(),
                            table_idx: ti,
                            table_name: tb.name.clone(),
                            file_row: r,
                            code,
                            model_hex: model_hex.clone(),
                            icon_id,
                            kind: ItemAssetIssueKind::UnmappedIconSlot,
                            detail: format!("Model 0x{model_hex} has no item.spr sheet mapping"),
                        });
                    }
                }
            }
        }
    }

    if total_issues > 0 {
        report.problem_count += total_issues;
        report.item_asset_summary = Some(format!(
            "{total_issues} item asset issue(s) across {checked} items"
        ));
    } else if checked > 0 {
        report.good_count += 1;
        report.item_asset_summary = Some(format!("0 issues ({checked} items verified)"));
    }
}

/// Safely auto-fixes deterministic `Formatting`, `SuspiciousSymbols`, and `Mojibake`
/// string bugs in open workspace documents, never touching `Code` columns or `DuplicateCode`/`EmptyName`.
pub fn auto_fix_string_bugs(ws: &mut ParserWorkspace, report: &HealthReport) -> AutoFixReport {
    let mut out = AutoFixReport::default();
    let mut by_doc: HashMap<PathBuf, Vec<&StringBugEntry>> = HashMap::new();
    for b in &report.string_bug_entries {
        if !matches!(
            b.kind,
            StringBugKind::Formatting | StringBugKind::SuspiciousSymbols | StringBugKind::Mojibake
        ) {
            continue;
        }
        if b.col_name.eq_ignore_ascii_case("Code") || b.col_name.to_ascii_lowercase().ends_with("code") {
            out.skipped += 1;
            continue;
        }
        by_doc.entry(b.doc_path.clone()).or_default().push(b);
    }

    for (dp, entries) in by_doc {
        let Some(doc) = ws.docs.get_mut(&dp) else {
            out.skipped += entries.len();
            continue;
        };
        let mut updates: Vec<(usize, usize, usize, String)> = Vec::new();
        for e in entries {
            let Some(tb) = doc.tables.get(e.table_idx) else {
                out.skipped += 1;
                continue;
            };
            let Some(col) = tb.cols.get(e.col) else {
                out.skipped += 1;
                continue;
            };
            if e.file_row >= tb.count() {
                out.skipped += 1;
                continue;
            }
            let mut cur = String::new();
            tb.cell_text(e.file_row, e.col, &mut cur);
            let (mut fixed, _, _) = crate::localize::sanitize_cp949_text(&cur);
            fixed = fixed
                .replace('\u{00A9}', "")
                .replace('\u{FFFD}', "")
                .replace("???", "Unused")
                .replace("?!", "!")
                .replace("!?", "!")
                .replace('\u{2018}', "'")
                .replace('\u{2019}', "'")
                .replace('\u{201C}', "\"")
                .replace('\u{201D}', "\"")
                .replace('\u{2013}', "-")
                .replace('\u{2014}', "-");
            if e.kind == StringBugKind::SuspiciousSymbols {
                fixed = fixed
                    .chars()
                    .filter(|&c| !matches!(c, '@' | '#' | '$' | '^' | '|' | '*'))
                    .collect();
            }
            let max_p = if matches!(col.ty.kind, Kind::Str) {
                col.ty.size.saturating_sub(1)
            } else {
                2048
            };
            // Balance unmatched brackets/parens cleanly
            let open_sq = fixed.matches('[').count();
            let close_sq = fixed.matches(']').count();
            if open_sq > close_sq && fixed.len() + (open_sq - close_sq) <= max_p {
                for _ in 0..(open_sq - close_sq) {
                    fixed.push(']');
                }
            }
            let open_pa = fixed.matches('(').count();
            let close_pa = fixed.matches(')').count();
            if open_pa > close_pa && fixed.len() + (open_pa - close_pa) <= max_p {
                for _ in 0..(open_pa - close_pa) {
                    fixed.push(')');
                }
            }
            fixed = fixed.trim().to_string();
            while fixed.contains("  ") {
                fixed = fixed.replace("  ", " ");
            }
            if fixed.len() > max_p {
                let mut end = max_p;
                while end > 0 && !fixed.is_char_boundary(end) {
                    end -= 1;
                }
                fixed.truncate(end);
                fixed = fixed.trim_end().to_string();
            }
            if fixed != cur && !fixed.is_empty() {
                updates.push((e.table_idx, e.file_row, e.col, fixed));
            } else {
                out.skipped += 1;
            }
        }
        if !updates.is_empty() {
            doc.begin_batch("Auto-Fix Safe String Bugs");
            let mut applied = 0usize;
            for (ti, r, c, val) in updates {
                if doc.set_cell(ti, r, c, &val).unwrap_or(false) {
                    applied += 1;
                }
            }
            doc.end_batch();
            if applied > 0 {
                out.files_touched += 1;
                out.cells_fixed += applied;
            }
        }
    }
    out
}
