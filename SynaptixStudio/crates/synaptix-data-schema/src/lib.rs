#![forbid(unsafe_code)]

pub mod codec;
pub mod collapse;
pub mod domain;
pub mod schema_gen;
pub mod types;
pub mod visibility;

pub use codec::{
    encode_compiled_table, load_compiled_table, sha256_hex, CodecError, CompileTarget,
    MAX_COMPRESSED_BYTES, MAX_DECOMPRESSED_BYTES, SYXD_FORMAT_VERSION, SYXD_HEADER_LEN, SYXD_MAGIC,
    ZSTD_LEVEL,
};
pub use collapse::{collapse_row_fields, detect_array_rules, expand_row_fields};
pub use domain::{
    canonical_table_name, classify_legacy_string_table, classify_table_domain,
    default_field_visibility, is_sensitive_field_name, is_sensitive_server_only_table,
    DomainFolder, LegacyStringKind, LegacyStringMapping,
};
pub use schema_gen::{generate_json_schemas, SchemaError};
pub use types::{
    ArrayCollapseRule, AtlasFrame, AtlasRect, CanonicalRow, ClientRow, ClientTablePayload,
    CombineMaterial, CombineRecipe, CompileManifest, CompiledArtifactEntry, FieldMeta, GapReport,
    IdLedgerEntry, ItemPublicStats, ItemRecord, ItemServerSecrets, KnownGapEntry, LegacyIndex,
    RecordId, ServerRow, ServerTablePayload, SpriteAtlasMeta, StringEntry, StringTablePayload,
    TableMeta, TombstoneEntry, WebRow, WebTablePayload,
};
pub use visibility::Visibility;
