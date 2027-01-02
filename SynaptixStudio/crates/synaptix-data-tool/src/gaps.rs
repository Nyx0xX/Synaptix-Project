use synaptix_data_schema::{GapReport, KnownGapEntry};

/// Returns the verified baseline corpus gaps for ADR-0001 Phase 1.
/// Every entry reflects an audited legacy limitation — never fabricate missing names or values.
pub fn default_known_gaps() -> GapReport {
    GapReport {
        schema_version: 1,
        product: "Reforged Faith Online".to_string(),
        engine: "Synaptix".to_string(),
        gaps: vec![
            KnownGapEntry {
                id: "GAP-001".to_string(),
                file: "NDItem.edf".to_string(),
                severity: "warning".to_string(),
                affected_count: 12,
                summary: "12 empty or corrupt name cells in legacy NDItem.edf corpus.".to_string(),
                policy: "Preserve raw empty/null cells honestly; never fabricate item names."
                    .to_string(),
            },
            KnownGapEntry {
                id: "GAP-002".to_string(),
                file: "Map.edf".to_string(),
                severity: "info".to_string(),
                affected_count: 0,
                summary: "CTR-013 resolved in synaptix-parser: blob32 DWORD-RLE round-trip, Height/Width order, Portal _44 label, and append_map_bundle restored.".to_string(),
                policy: "Byte-exact Map.edf round-trip verified on live corpus; read-only import into SynaptixData remains safe.".to_string(),
            },
            KnownGapEntry {
                id: "GAP-003".to_string(),
                file: "MobMessage_str.dat".to_string(),
                severity: "warning".to_string(),
                affected_count: 1,
                summary: "schemas/server/MobMessage_str.json (1 table) has a known schema/decode gap."
                    .to_string(),
                policy: "Report decode errors honestly without fabricating strings.".to_string(),
            },
            KnownGapEntry {
                id: "GAP-004".to_string(),
                file: "SkillForce.edf".to_string(),
                severity: "info".to_string(),
                affected_count: 261,
                summary: "Both skillforce.json (5 tables, 941 cols) and rf455/skillforce.json (5 tables, 946 cols) contain 261 placeholder-named columns (_*, unk*, field*, col*, pad*, reserved*).".to_string(),
                policy: "Retain placeholder column names verbatim and default visibility to Server; never invent domain labels.".to_string(),
            },
            KnownGapEntry {
                id: "GAP-005".to_string(),
                file: "MountItem.dat".to_string(),
                severity: "warning".to_string(),
                affected_count: 1,
                summary: "No server schema exists in schemas/server/ for MountItem.dat (client Table 46 MountItem exists in schemas/rf455/item.json, 48 tables total).".to_string(),
                policy: "Skip server MountItem.dat import with explicit warning until server schema is verified.".to_string(),
            },
        ],
    }
}

/// Returns true if a legacy column name is a placeholder (e.g. `_44`, `unk1`, `field_0`, `col2`, `pad0`, `reserved1`).
pub fn is_placeholder_column(name: &str) -> bool {
    let lower = name.to_ascii_lowercase();
    name.starts_with('_')
        || lower.starts_with("unk")
        || lower.starts_with("field")
        || lower.starts_with("col")
        || lower.starts_with("pad")
        || lower.starts_with("reserved")
}
