use crate::visibility::Visibility;
use schemars::JsonSchema;
use serde::{Deserialize, Serialize};
use std::collections::BTreeMap;
use std::fmt;

/// Permanent, immutable canonical record identifier.
///
/// Identity is NEVER derived from legacy `code` strings (which repeat across 46 rows
/// in legacy item tables). Deleted IDs are recorded in `registry/tombstones.jsonl`
/// and may never be reallocated.
#[derive(
    Debug, Clone, Copy, PartialEq, Eq, PartialOrd, Ord, Hash, Serialize, Deserialize, JsonSchema,
)]
#[serde(transparent)]
pub struct RecordId(pub u64);

impl RecordId {
    pub fn get(self) -> u64 {
        self.0
    }
}

impl fmt::Display for RecordId {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(f, "{}", self.0)
    }
}

/// Frozen legacy wire row index (e.g. from AoP 4.15 or RF 4.55 tables).
#[derive(
    Debug, Clone, Copy, PartialEq, Eq, PartialOrd, Ord, Hash, Default, Serialize, Deserialize,
    JsonSchema,
)]
#[serde(transparent)]
pub struct LegacyIndex(pub Option<u32>);

impl LegacyIndex {
    pub fn some(idx: u32) -> Self {
        Self(Some(idx))
    }

    pub fn none() -> Self {
        Self(None)
    }

    pub fn get(self) -> Option<u32> {
        self.0
    }
}

/// Reversible mapping between a collapsed JSON array field and the original numbered
/// legacy columns (e.g., `Material1..Material5` -> `Material`).
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize, JsonSchema)]
pub struct ArrayCollapseRule {
    pub array_field: String,
    pub legacy_columns: Vec<String>,
}

/// Per-field metadata stored alongside a canonical table.
#[derive(Debug, Clone, PartialEq, Serialize, Deserialize, JsonSchema)]
pub struct FieldMeta {
    pub name: String,
    #[serde(default)]
    pub visibility: Visibility,
    #[serde(default)]
    pub field_type: String,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub default_value: Option<serde_json::Value>,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub array_collapse: Option<ArrayCollapseRule>,
}

impl FieldMeta {
    pub fn new(name: impl Into<String>, field_type: impl Into<String>) -> Self {
        Self {
            name: name.into(),
            visibility: Visibility::Server,
            field_type: field_type.into(),
            default_value: None,
            array_collapse: None,
        }
    }
}

/// Per-table schema & projection metadata (`<table>.meta.json`).
#[derive(Debug, Clone, PartialEq, Serialize, Deserialize, JsonSchema)]
pub struct TableMeta {
    pub table_name: String,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub domain: Option<String>,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub source_legacy_table: Option<String>,
    #[serde(default, skip_serializing_if = "Vec::is_empty")]
    pub source_legacy_tables: Vec<String>,
    pub schema_version: u32,
    #[serde(default)]
    pub fields: BTreeMap<String, FieldMeta>,
    #[serde(default, skip_serializing_if = "Vec::is_empty")]
    pub array_rules: Vec<ArrayCollapseRule>,
}

impl TableMeta {
    /// Strict deny-by-default visibility lookup: untagged fields always resolve to `Server`.
    pub fn field_visibility(&self, field_name: &str) -> Visibility {
        self.fields
            .get(field_name)
            .map(|m| m.visibility)
            .unwrap_or(Visibility::Server)
    }
}

/// Canonical authoring row stored as one line of LF-terminated JSONL in `SynaptixData/tables/`.
#[derive(Debug, Clone, PartialEq, Serialize, Deserialize, JsonSchema)]
pub struct CanonicalRow {
    pub id: RecordId,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub legacy_index: Option<u32>,
    #[serde(default, skip_serializing_if = "BTreeMap::is_empty")]
    pub fields: BTreeMap<String, serde_json::Value>,
    #[serde(default, skip_serializing_if = "BTreeMap::is_empty")]
    pub extra_strings: BTreeMap<String, String>,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub is_canary_test: Option<bool>,
}

impl CanonicalRow {
    pub fn new(id: RecordId, legacy_index: LegacyIndex) -> Self {
        Self {
            id,
            legacy_index: legacy_index.get(),
            fields: BTreeMap::new(),
            extra_strings: BTreeMap::new(),
            is_canary_test: None,
        }
    }
}

/// Client-target row projection: contains ONLY `Visibility::Client` fields.
/// Server, Staff, Embargo, and Web-only fields physically do not exist on this struct.
#[derive(Debug, Clone, PartialEq, Serialize, Deserialize, JsonSchema)]
pub struct ClientRow {
    pub id: RecordId,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub legacy_index: Option<u32>,
    #[serde(default)]
    pub fields: BTreeMap<String, serde_json::Value>,
}

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize, JsonSchema)]
pub struct ClientTablePayload {
    pub table_name: String,
    pub schema_version: u32,
    pub rows: Vec<ClientRow>,
}

/// Web-target row projection: contains ONLY `Visibility::Web` fields (public catalog stats).
/// Drop rates, RNG weights, combat formulas, AI ranges, anti-cheat bounds, and staff fields
/// physically do not exist on this struct.
#[derive(Debug, Clone, PartialEq, Serialize, Deserialize, JsonSchema)]
pub struct WebRow {
    pub id: RecordId,
    #[serde(default)]
    pub fields: BTreeMap<String, serde_json::Value>,
}

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize, JsonSchema)]
pub struct WebTablePayload {
    pub table_name: String,
    pub schema_version: u32,
    pub rows: Vec<WebRow>,
}

/// Server-target row projection: contains all authoritative fields including Server/Staff/Embargo.
#[derive(Debug, Clone, PartialEq, Serialize, Deserialize, JsonSchema)]
pub struct ServerRow {
    pub id: RecordId,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub legacy_index: Option<u32>,
    #[serde(default)]
    pub fields: BTreeMap<String, serde_json::Value>,
    #[serde(default)]
    pub extra_strings: BTreeMap<String, String>,
    #[serde(default)]
    pub visibility_map: BTreeMap<String, Visibility>,
}

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize, JsonSchema)]
pub struct ServerTablePayload {
    pub table_name: String,
    pub schema_version: u32,
    pub rows: Vec<ServerRow>,
}

/// Public item statistics safe for `Client` and `Web` targets.
#[derive(Debug, Clone, PartialEq, Serialize, Deserialize, JsonSchema)]
pub struct ItemPublicStats {
    pub display_name: String,
    pub category: String,
    pub level_req: u16,
    pub attack_min: i32,
    pub attack_max: i32,
    pub defense: i32,
    pub icon_atlas: Option<String>,
    pub icon_frame: Option<u32>,
}

/// Server-authoritative item parameters strictly excluded from `Client` and `Web` targets.
#[derive(Debug, Clone, PartialEq, Serialize, Deserialize, JsonSchema)]
pub struct ItemServerSecrets {
    pub drop_rate: f64,
    pub rng_weight: u32,
    pub server_flags: u32,
    pub ai_aggro_range: f32,
}

/// Concrete flagship typed record for canonical items.
#[derive(Debug, Clone, PartialEq, Serialize, Deserialize, JsonSchema)]
pub struct ItemRecord {
    pub id: RecordId,
    pub legacy_index: LegacyIndex,
    /// Legacy item code (non-unique; preserved for compatibility, never used as primary key).
    pub code: String,
    pub public_stats: ItemPublicStats,
    /// Strictly `Visibility::Server` — omitted from Client and Web projections.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub server_secrets: Option<ItemServerSecrets>,
}

/// Material entry inside a collapsed [`CombineRecipe`].
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize, JsonSchema)]
pub struct CombineMaterial {
    pub item_id: RecordId,
    pub quantity: u32,
}

/// Concrete flagship typed record for canonical crafting/combine recipes.
#[derive(Debug, Clone, PartialEq, Serialize, Deserialize, JsonSchema)]
pub struct CombineRecipe {
    pub id: RecordId,
    pub legacy_index: LegacyIndex,
    pub materials: Vec<CombineMaterial>,
    pub output_item_id: RecordId,
    pub output_quantity: u32,
    pub fee_currency: u64,
    /// Server-only success probability (0.0..=1.0).
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub server_success_rate: Option<f64>,
}

/// Localized string entry stored in `SynaptixData/strings/<locale>/*.jsonl`.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize, JsonSchema)]
pub struct StringEntry {
    pub id: RecordId,
    pub field_path: String,
    pub locale: String,
    pub text: String,
}

/// Compiled localized string table payload emitted under `dist/client/strings/<locale>/`
/// and `dist/web/strings/<locale>/`.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize, JsonSchema)]
pub struct StringTablePayload {
    pub locale: String,
    pub table_name: String,
    pub schema_version: u32,
    pub entries: Vec<StringEntry>,
}

/// Pixel rectangle inside a lossless PNG/WebP sprite atlas.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize, JsonSchema)]
pub struct AtlasRect {
    pub x: u32,
    pub y: u32,
    pub w: u32,
    pub h: u32,
}

/// Single frame entry in a sprite atlas JSON metadata file.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize, JsonSchema)]
pub struct AtlasFrame {
    pub frame_id: u32,
    pub rect: AtlasRect,
    pub section: u32,
    pub legacy_index: u32,
}

/// Canonical JSON atlas metadata emitted alongside lossless PNG/WebP sprite sheets.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize, JsonSchema)]
pub struct SpriteAtlasMeta {
    pub schema_version: u32,
    pub source_name: String,
    pub png_file: String,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub webp_lossless_file: Option<String>,
    pub sheet_width: u32,
    pub sheet_height: u32,
    pub section: u32,
    pub legacy_index: u32,
    pub frames: Vec<AtlasFrame>,
}

/// Immutable ID allocation ledger row (`SynaptixData/registry/id_ledger.jsonl`).
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize, JsonSchema)]
pub struct IdLedgerEntry {
    pub id: RecordId,
    pub table: String,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub legacy_index: Option<u32>,
    pub source_version: String,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub legacy_code: Option<String>,
}

/// Tombstone row (`SynaptixData/registry/tombstones.jsonl`) preventing permanent ID reuse.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize, JsonSchema)]
pub struct TombstoneEntry {
    pub id: RecordId,
    pub table: String,
    pub reason: String,
}

/// Single compiled artifact record inside `SynaptixData/dist/manifest.json`.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize, JsonSchema)]
pub struct CompiledArtifactEntry {
    pub relative_path: String,
    pub table: String,
    pub target: String,
    pub compressed_bytes: usize,
    pub uncompressed_bytes: usize,
    pub record_count: usize,
    pub sha256: String,
}

/// Deterministic build manifest (`SynaptixData/dist/manifest.json`).
/// Contains zero wall-clock timestamps so clean rebuilds are byte-for-byte identical.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize, JsonSchema)]
pub struct CompileManifest {
    pub schema_version: u32,
    pub format: String,
    pub product: String,
    pub engine: String,
    pub artifacts: Vec<CompiledArtifactEntry>,
}

/// Single documented corpus gap inside `SynaptixData/registry/gaps_report.json`.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize, JsonSchema)]
pub struct KnownGapEntry {
    pub id: String,
    pub file: String,
    pub severity: String,
    pub affected_count: usize,
    pub summary: String,
    pub policy: String,
}

/// Machine-readable report of verified corpus gaps (`SynaptixData/registry/gaps_report.json`).
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize, JsonSchema)]
pub struct GapReport {
    pub schema_version: u32,
    pub product: String,
    pub engine: String,
    pub gaps: Vec<KnownGapEntry>,
}
