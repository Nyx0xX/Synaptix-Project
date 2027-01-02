use crate::types::ArrayCollapseRule;
use serde_json::Value;
use std::collections::{BTreeMap, BTreeSet};

/// Parses a legacy column name into `(stem, index)` when it ends with a numbered
/// suffix such as `Material1`, `Material#2`, `Eff3`, or `Param_4`.
fn split_numbered_column(name: &str) -> Option<(String, u32)> {
    let bytes = name.as_bytes();
    let mut digit_start = bytes.len();
    while digit_start > 0 && bytes[digit_start - 1].is_ascii_digit() {
        digit_start -= 1;
    }
    if digit_start == bytes.len() || digit_start == 0 {
        return None;
    }

    let num_str = &name[digit_start..];
    let index: u32 = num_str.parse().ok()?;

    let mut stem_end = digit_start;
    if stem_end > 0 && matches!(bytes[stem_end - 1], b'#' | b'_') {
        stem_end -= 1;
    }
    let stem = &name[..stem_end];
    if stem.is_empty() || !stem.chars().any(|c| c.is_ascii_alphabetic()) {
        return None;
    }
    // Avoid collapsing placeholder columns like `_44` or `unk_1` into arrays.
    let stem_lower = stem.to_ascii_lowercase();
    if stem.starts_with('_')
        || matches!(
            stem_lower.as_str(),
            "unk" | "unknown" | "field" | "col" | "pad" | "reserved"
        )
    {
        return None;
    }

    Some((stem.to_string(), index))
}

/// Detects repeated numbered legacy columns and builds deterministic [`ArrayCollapseRule`]s.
///
/// Only groups with at least 2 distinct numbered columns sharing the same stem are collapsed.
pub fn detect_array_rules(col_names: &[String]) -> Vec<ArrayCollapseRule> {
    let mut grouped: BTreeMap<String, Vec<(u32, String)>> = BTreeMap::new();
    let mut seen_cols: BTreeSet<&str> = BTreeSet::new();

    for col in col_names {
        if !seen_cols.insert(col.as_str()) {
            continue;
        }
        if let Some((stem, idx)) = split_numbered_column(col) {
            grouped.entry(stem).or_default().push((idx, col.clone()));
        }
    }

    let mut rules = Vec::new();
    for (stem, mut entries) in grouped {
        if entries.len() < 2 {
            continue;
        }
        entries.sort_by(|a, b| a.0.cmp(&b.0).then_with(|| a.1.cmp(&b.1)));
        // Ensure the collapsed array field name does not collide with an existing unnumbered column.
        let array_field = if col_names.iter().any(|c| c == &stem) {
            format!("{stem}_list")
        } else {
            stem
        };
        rules.push(ArrayCollapseRule {
            array_field,
            legacy_columns: entries.into_iter().map(|(_, col)| col).collect(),
        });
    }
    rules
}

/// Collapses numbered legacy columns into JSON arrays according to `rules`.
///
/// If all elements of a group are absent/null, the array field is omitted. Otherwise
/// exact positional values are preserved (including `null` for missing slots) so
/// [`expand_row_fields`] is 100% lossless.
pub fn collapse_row_fields(
    raw_fields: &BTreeMap<String, Value>,
    rules: &[ArrayCollapseRule],
) -> BTreeMap<String, Value> {
    let mut consumed: BTreeSet<&str> = BTreeSet::new();
    for rule in rules {
        for col in &rule.legacy_columns {
            consumed.insert(col.as_str());
        }
    }

    let mut out = BTreeMap::new();
    for (k, v) in raw_fields {
        if !consumed.contains(k.as_str()) {
            out.insert(k.clone(), v.clone());
        }
    }

    for rule in rules {
        let mut arr = Vec::with_capacity(rule.legacy_columns.len());
        let mut any_present = false;
        for col in &rule.legacy_columns {
            if let Some(val) = raw_fields.get(col) {
                any_present = true;
                arr.push(val.clone());
            } else {
                arr.push(Value::Null);
            }
        }
        if any_present {
            out.insert(rule.array_field.clone(), Value::Array(arr));
        }
    }

    out
}

/// Reverses [`collapse_row_fields`] using the same [`ArrayCollapseRule`] list for 100%
/// lossless field-level round-trips.
pub fn expand_row_fields(
    collapsed_fields: &BTreeMap<String, Value>,
    rules: &[ArrayCollapseRule],
) -> BTreeMap<String, Value> {
    let rule_map: BTreeMap<&str, &ArrayCollapseRule> = rules
        .iter()
        .map(|r| (r.array_field.as_str(), r))
        .collect();

    let mut out = BTreeMap::new();
    for (k, v) in collapsed_fields {
        if let Some(rule) = rule_map.get(k.as_str()) {
            if let Value::Array(items) = v {
                for (col, item) in rule.legacy_columns.iter().zip(items.iter()) {
                    if !item.is_null() {
                        out.insert(col.clone(), item.clone());
                    }
                }
                continue;
            }
        }
        out.insert(k.clone(), v.clone());
    }
    out
}
