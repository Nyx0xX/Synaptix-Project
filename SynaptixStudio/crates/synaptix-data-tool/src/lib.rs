#![forbid(unsafe_code)]

pub mod compiler;
pub mod gaps;
pub mod importer;
pub mod io_util;
pub mod sprites;
pub mod validator;

pub use compiler::{compile_workspace, CompileError, CompileOptions, CompileSummary};
pub use gaps::default_known_gaps;
pub use importer::{
    import_legacy_directory, import_synthetic_table, unify_legacy_directories,
    unify_synthetic_pair, ImportError, ImportOptions, ImportSummary, SyntheticColumn,
    SyntheticStringRow, SyntheticTable, SyntheticUnifyInput, UnifyOptions, UnifySummary,
};
pub use io_util::{
    discover_string_tables, discover_table_groups, discover_tables_recursive, load_string_table,
    load_table_meta, load_table_meta_from_path, load_table_rows, next_available_id, read_jsonl,
    remove_flat_table_files, save_string_table, save_table_meta, save_table_rows_sharded,
    save_table_rows_sharded_in_domain, write_atomic_lf, write_jsonl_atomic,
    DiscoveredStringTable, DiscoveredTable, DEFAULT_MAX_SHARD_BYTES,
};
pub use sprites::{export_sprites, SpriteExportError, SpriteExportOptions, SpriteExportSummary};
pub use validator::{
    audit_visibility, audit_visibility_tables, suspicious_field_reason, validate_workspace,
    IssueSeverity, SuspiciousExposure, TableVisibilityAudit, ValidationIssue, ValidationReport,
    VisibilityAuditReport, VisibilityCounts,
};
