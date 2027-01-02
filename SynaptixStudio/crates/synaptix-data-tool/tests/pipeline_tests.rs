use serde_json::{json, Value};
use std::collections::{BTreeMap, BTreeSet};
use std::fs;
use std::path::PathBuf;
use synaptix_data_schema::{
    expand_row_fields, load_compiled_table, sha256_hex, CanonicalRow, ClientTablePayload,
    CompileTarget, RecordId, ServerTablePayload, StringTablePayload, TombstoneEntry, Visibility,
    WebTablePayload,
};
use synaptix_data_tool::{
    compile_workspace, discover_string_tables, discover_table_groups, discover_tables_recursive,
    import_synthetic_table, load_string_table, load_table_meta, load_table_rows,
    next_available_id, read_jsonl, save_table_rows_sharded, save_table_rows_sharded_in_domain,
    unify_synthetic_pair, validate_workspace, write_jsonl_atomic, CompileOptions, SyntheticColumn,
    SyntheticStringRow, SyntheticTable, SyntheticUnifyInput, DEFAULT_MAX_SHARD_BYTES,
};

fn temp_workspace(tag: &str) -> PathBuf {
    let dir = std::env::temp_dir().join(format!(
        "synaptix_data_tool_test_{tag}_{}",
        std::process::id()
    ));
    let _ = fs::remove_dir_all(&dir);
    fs::create_dir_all(&dir).expect("create temp workspace");
    dir
}

/// 1. Field-level round-trip test (integers, floats, bools, empty/default values,
///    collapsed numbered arrays, and variable-length text).
#[test]
fn field_level_round_trip_is_lossless() {
    let ws = temp_workspace("roundtrip");
    let long_description = "A".repeat(1500) + " — Reforged Faith Online variable-length lore text!";

    let cols = vec![
        SyntheticColumn {
            name: "code".into(),
            field_type: "clcode".into(),
            visibility: Visibility::Client,
            default_value: Some(json!("")),
        },
        SyntheticColumn {
            name: "attack".into(),
            field_type: "dword".into(),
            visibility: Visibility::Client,
            default_value: Some(json!(0)),
        },
        SyntheticColumn {
            name: "crit_rate".into(),
            field_type: "float".into(),
            visibility: Visibility::Server,
            default_value: Some(json!(0.0)),
        },
        SyntheticColumn {
            name: "is_tradeable".into(),
            field_type: "bool".into(),
            visibility: Visibility::Client,
            default_value: Some(json!(false)),
        },
        SyntheticColumn {
            name: "description".into(),
            field_type: "text".into(),
            visibility: Visibility::Client,
            default_value: Some(json!("")),
        },
        SyntheticColumn {
            name: "Material1".into(),
            field_type: "clcode".into(),
            visibility: Visibility::Client,
            default_value: Some(json!("")),
        },
        SyntheticColumn {
            name: "Material2".into(),
            field_type: "clcode".into(),
            visibility: Visibility::Client,
            default_value: Some(json!("")),
        },
        SyntheticColumn {
            name: "Material3".into(),
            field_type: "clcode".into(),
            visibility: Visibility::Client,
            default_value: Some(json!("")),
        },
    ];

    let mut row0 = BTreeMap::new();
    row0.insert("code".into(), json!("iwkna01"));
    row0.insert("attack".into(), json!(512));
    row0.insert("crit_rate".into(), json!(0.125));
    row0.insert("is_tradeable".into(), json!(true));
    row0.insert("description".into(), json!(long_description.clone()));
    row0.insert("Material1".into(), json!("mat_a"));
    row0.insert("Material2".into(), json!("")); // default omitted
    row0.insert("Material3".into(), json!("mat_c"));

    let mut row1 = BTreeMap::new();
    row1.insert("code".into(), json!("iwkna02"));
    row1.insert("attack".into(), json!(0)); // default omitted
    row1.insert("crit_rate".into(), json!(0.0)); // default omitted
    row1.insert("is_tradeable".into(), json!(false)); // default omitted
    row1.insert("description".into(), json!("")); // default omitted
    row1.insert("Material1".into(), json!(""));
    row1.insert("Material2".into(), json!(""));
    row1.insert("Material3".into(), json!(""));

    let table = SyntheticTable {
        table_name: "WeaponItem".into(),
        source_version: "4.15".into(),
        columns: cols.clone(),
        rows: vec![row0.clone(), row1.clone()],
    };

    let summary = import_synthetic_table(&table, &ws, false, DEFAULT_MAX_SHARD_BYTES)
        .expect("synthetic import");
    assert_eq!(summary.rows_imported, 2);

    // Reload JSONL and TableMeta, expand collapsed arrays, restore defaults, and compare.
    let tables_dir = ws.join("tables");
    let groups = discover_table_groups(&tables_dir).expect("discover groups");
    let shards = groups.get("WeaponItem").expect("WeaponItem shards");
    let reloaded_rows = load_table_rows(shards).expect("reload rows");
    let meta = load_table_meta(&tables_dir, "WeaponItem").expect("reload meta");
    assert_eq!(reloaded_rows.len(), 2);

    // Verify LF endings on disk.
    let raw_bytes = fs::read(&shards[0]).expect("read jsonl bytes");
    assert!(!raw_bytes.contains(&b'\r'), "JSONL must use LF line endings");

    // Verify row 0 variable-length text was NOT truncated.
    assert_eq!(
        reloaded_rows[0].fields.get("description"),
        Some(&json!(long_description))
    );
    // Verify Material array collapse.
    assert_eq!(
        reloaded_rows[0].fields.get("Material"),
        Some(&json!(["mat_a", null, "mat_c"]))
    );
    // Verify default omission on row 1.
    assert!(!reloaded_rows[1].fields.contains_key("attack"));
    assert!(!reloaded_rows[1].fields.contains_key("is_tradeable"));

    // Full lossless reconstruction using array_rules + defaults.
    for (orig, reloaded) in [row0, row1].iter().zip(reloaded_rows.iter()) {
        let mut reconstructed = expand_row_fields(&reloaded.fields, &meta.array_rules);
        for col in &cols {
            if let Some(ref def) = col.default_value {
                reconstructed
                    .entry(col.name.clone())
                    .or_insert_with(|| def.clone());
            }
        }
        assert_eq!(&reconstructed, orig);
    }

    let _ = fs::remove_dir_all(&ws);
}

/// 2. Duplicate-`code` safety test (mirroring the 46 duplicate codes in legacy item tables).
#[test]
fn duplicate_codes_retain_unique_ids_and_legacy_indices() {
    let ws = temp_workspace("dupcodes");
    let cols = vec![
        SyntheticColumn {
            name: "code".into(),
            field_type: "clcode".into(),
            visibility: Visibility::Client,
            default_value: None,
        },
        SyntheticColumn {
            name: "variant_tag".into(),
            field_type: "string[32]".into(),
            visibility: Visibility::Client,
            default_value: None,
        },
    ];

    let mut rows = Vec::new();
    // 47 rows sharing the exact same legacy `code` -> 46 duplicates preserved!
    for i in 0..47u32 {
        let mut r = BTreeMap::new();
        r.insert("code".into(), json!("iwdup01"));
        r.insert("variant_tag".into(), json!(format!("variant_{i}")));
        rows.push(r);
    }

    let table = SyntheticTable {
        table_name: "ItemTable".into(),
        source_version: "4.15".into(),
        columns: cols,
        rows,
    };

    let summary = import_synthetic_table(&table, &ws, false, DEFAULT_MAX_SHARD_BYTES)
        .expect("import dup codes");
    assert_eq!(summary.rows_imported, 47);
    assert_eq!(summary.duplicate_codes_preserved, 46);

    let groups = discover_table_groups(&ws.join("tables")).expect("discover");
    let loaded = load_table_rows(groups.get("ItemTable").expect("shards")).expect("load");
    assert_eq!(loaded.len(), 47);

    let unique_ids: BTreeSet<RecordId> = loaded.iter().map(|r| r.id).collect();
    let unique_legacy: BTreeSet<Option<u32>> = loaded.iter().map(|r| r.legacy_index).collect();
    assert_eq!(unique_ids.len(), 47);
    assert_eq!(unique_legacy.len(), 47);

    let val = validate_workspace(&ws).expect("validate");
    assert!(val.is_ok(), "validation should succeed: {:?}", val.errors);

    let _ = fs::remove_dir_all(&ws);
}

/// 3. Tombstone ID protection test: allocator skips tombstoned IDs and validator rejects reuse.
#[test]
fn tombstone_id_cannot_be_reallocated_or_reused() {
    let ws = temp_workspace("tombstone");
    let cols = vec![SyntheticColumn {
        name: "name".into(),
        field_type: "string[32]".into(),
        visibility: Visibility::Client,
        default_value: None,
    }];
    let mut r0 = BTreeMap::new();
    r0.insert("name".into(), json!("Alpha"));
    let mut r1 = BTreeMap::new();
    r1.insert("name".into(), json!("Beta"));

    let table = SyntheticTable {
        table_name: "Items".into(),
        source_version: "4.15".into(),
        columns: cols,
        rows: vec![r0, r1],
    };
    import_synthetic_table(&table, &ws, false, DEFAULT_MAX_SHARD_BYTES).expect("import");

    // Soft-delete RecordId(2) into tombstones.jsonl.
    let tombs = vec![TombstoneEntry {
        id: RecordId(2),
        table: "Items".into(),
        reason: "retired test item".into(),
    }];
    let tombs_path = ws.join("registry").join("tombstones.jsonl");
    write_jsonl_atomic(&tombs_path, &tombs).expect("write tombstones");

    // Allocator must skip RecordId(2) even if live rows only contain RecordId(1).
    let ledger = read_jsonl(&ws.join("registry").join("id_ledger.jsonl")).expect("read ledger");
    let next_id = next_available_id(&ledger, &tombs, &[RecordId(1)]);
    assert_ne!(next_id, RecordId(2));
    assert!(next_id.get() >= 3);

    // Validator MUST reject the table while RecordId(2) still appears in Items.jsonl.
    let bad_report = validate_workspace(&ws).expect("validate");
    assert!(!bad_report.is_ok(), "validator must reject tombstoned ID reuse");
    assert!(bad_report
        .errors
        .iter()
        .any(|e| e.message.contains("reused tombstoned RecordId 2")));

    // Remove RecordId(2) from Items.jsonl -> validation now passes cleanly.
    let tables_dir = ws.join("tables");
    let groups = discover_table_groups(&tables_dir).expect("discover");
    let mut rows: Vec<CanonicalRow> = load_table_rows(groups.get("Items").expect("shards"))
        .expect("load");
    rows.retain(|r| r.id != RecordId(2));
    save_table_rows_sharded(&tables_dir, "Items", &rows, DEFAULT_MAX_SHARD_BYTES).expect("save");

    let ok_report = validate_workspace(&ws).expect("validate clean");
    assert!(ok_report.is_ok(), "expected clean validation: {:?}", ok_report.errors);

    let _ = fs::remove_dir_all(&ws);
}

/// 4. CI Canary Leak Test: Server/Staff/Embargo/untagged fields must NEVER appear
///    in compressed OR decompressed bytes of dist/client/ or dist/web/, while
///    remaining present in dist/server/.
#[test]
fn canary_secrets_never_leak_to_client_or_web() {
    let ws = temp_workspace("canary");
    let canary_server = "CANARY_SERVER_DROP_RATE_9981";
    let canary_staff = "CANARY_STAFF_NOTE_7742";
    let canary_embargo = "CANARY_EMBARGO_4410";
    let canary_untagged = "CANARY_UNTAGGED_DEFAULT_5512";

    let cols = vec![
        SyntheticColumn {
            name: "client_name".into(),
            field_type: "string[64]".into(),
            visibility: Visibility::Client,
            default_value: None,
        },
        SyntheticColumn {
            name: "web_catalog_title".into(),
            field_type: "string[64]".into(),
            visibility: Visibility::Web,
            default_value: None,
        },
        SyntheticColumn {
            name: "drop_formula".into(),
            field_type: "string[64]".into(),
            visibility: Visibility::Server,
            default_value: None,
        },
        SyntheticColumn {
            name: "gm_notes".into(),
            field_type: "string[64]".into(),
            visibility: Visibility::Staff,
            default_value: None,
        },
        SyntheticColumn {
            name: "unreleased_boss".into(),
            field_type: "string[64]".into(),
            visibility: Visibility::Embargo,
            default_value: None,
        },
    ];

    let mut row = BTreeMap::new();
    row.insert("client_name".into(), json!("Novus Blade"));
    row.insert("web_catalog_title".into(), json!("Novus Blade (Public)"));
    row.insert("drop_formula".into(), json!(canary_server));
    row.insert("gm_notes".into(), json!(canary_staff));
    row.insert("unreleased_boss".into(), json!(canary_embargo));
    // Deliberately inject an undeclared/untagged field to verify deny-by-default!
    row.insert("undeclared_secret".into(), json!(canary_untagged));

    let table = SyntheticTable {
        table_name: "CanaryItems".into(),
        source_version: "4.15".into(),
        columns: cols,
        rows: vec![row],
    };
    import_synthetic_table(&table, &ws, false, DEFAULT_MAX_SHARD_BYTES).expect("import canary");

    let dist_dir = ws.join("dist");
    compile_workspace(&CompileOptions {
        data_dir: ws.clone(),
        out_dir: dist_dir.clone(),
    })
    .expect("compile canary");

    let canaries = [canary_server, canary_staff, canary_embargo, canary_untagged];

    // Scan Client compressed + decompressed bytes.
    let client_raw = fs::read(dist_dir.join("client").join("CanaryItems.msgpack.zst"))
        .expect("read client artifact");
    let client_payload: ClientTablePayload =
        load_compiled_table(&client_raw, CompileTarget::Client, None).expect("decode client");
    let client_json = serde_json::to_string(&client_payload).expect("serialize client");
    for c in canaries {
        assert!(
            !contains_subslice(&client_raw, c.as_bytes()),
            "canary {c} leaked into compressed client bytes!"
        );
        assert!(
            !client_json.contains(c),
            "canary {c} leaked into decompressed client payload!"
        );
    }
    assert_eq!(
        client_payload.rows[0].fields.get("client_name"),
        Some(&json!("Novus Blade"))
    );

    // Scan Web compressed + decompressed bytes.
    let web_raw = fs::read(dist_dir.join("web").join("CanaryItems.msgpack.zst"))
        .expect("read web artifact");
    let web_payload: WebTablePayload =
        load_compiled_table(&web_raw, CompileTarget::Web, None).expect("decode web");
    let web_json = serde_json::to_string(&web_payload).expect("serialize web");
    for c in canaries {
        assert!(
            !contains_subslice(&web_raw, c.as_bytes()),
            "canary {c} leaked into compressed web bytes!"
        );
        assert!(
            !web_json.contains(c),
            "canary {c} leaked into decompressed web payload!"
        );
    }
    assert_eq!(
        web_payload.rows[0].fields.get("web_catalog_title"),
        Some(&json!("Novus Blade (Public)"))
    );

    // Confirm all 4 canaries ARE present in Server payload.
    let server_raw = fs::read(dist_dir.join("server").join("CanaryItems.msgpack.zst"))
        .expect("read server artifact");
    let server_payload: ServerTablePayload =
        load_compiled_table(&server_raw, CompileTarget::Server, None).expect("decode server");
    let server_json = serde_json::to_string(&server_payload).expect("serialize server");
    for c in canaries {
        assert!(
            server_json.contains(c),
            "expected canary {c} to be present in server payload"
        );
    }

    let _ = fs::remove_dir_all(&ws);
}

/// 5. Double-build determinism test: two clean compiles yield byte-identical
///    manifest.json and identical SHA-256 across every client/, server/, and web/ file.
#[test]
fn double_build_is_byte_for_byte_deterministic() {
    let ws = temp_workspace("determinism");
    let cols = vec![
        SyntheticColumn {
            name: "name".into(),
            field_type: "string[64]".into(),
            visibility: Visibility::Client,
            default_value: None,
        },
        SyntheticColumn {
            name: "web_desc".into(),
            field_type: "string[64]".into(),
            visibility: Visibility::Web,
            default_value: None,
        },
        SyntheticColumn {
            name: "drop_weight".into(),
            field_type: "dword".into(),
            visibility: Visibility::Server,
            default_value: None,
        },
    ];

    let mut rows = Vec::new();
    for i in 0..25u32 {
        let mut r: BTreeMap<String, Value> = BTreeMap::new();
        r.insert("name".into(), json!(format!("Item_{i:02}")));
        r.insert("web_desc".into(), json!(format!("Public description {i}")));
        r.insert("drop_weight".into(), json!(100 + i));
        rows.push(r);
    }

    let table = SyntheticTable {
        table_name: "DeterministicTable".into(),
        source_version: "4.15".into(),
        columns: cols,
        rows,
    };
    import_synthetic_table(&table, &ws, false, DEFAULT_MAX_SHARD_BYTES).expect("import");

    let dist_a = ws.join("dist_a");
    let dist_b = ws.join("dist_b");
    let sum_a = compile_workspace(&CompileOptions {
        data_dir: ws.clone(),
        out_dir: dist_a.clone(),
    })
    .expect("compile A");
    let sum_b = compile_workspace(&CompileOptions {
        data_dir: ws.clone(),
        out_dir: dist_b.clone(),
    })
    .expect("compile B");

    assert_eq!(sum_a.manifest, sum_b.manifest);

    let man_a = fs::read(dist_a.join("manifest.json")).expect("read manifest A");
    let man_b = fs::read(dist_b.join("manifest.json")).expect("read manifest B");
    assert_eq!(man_a, man_b, "manifest.json must be byte-for-byte identical");

    for art in &sum_a.manifest.artifacts {
        let ba = fs::read(dist_a.join(&art.relative_path)).expect("read artifact A");
        let bb = fs::read(dist_b.join(&art.relative_path)).expect("read artifact B");
        assert_eq!(ba, bb, "artifact {} must be byte-identical", art.relative_path);
        assert_eq!(sha256_hex(&ba), art.sha256);
    }

    let _ = fs::remove_dir_all(&ws);
}

fn contains_subslice(haystack: &[u8], needle: &[u8]) -> bool {
    if needle.is_empty() {
        return true;
    }
    haystack.windows(needle.len()).any(|w| w == needle)
}

// ---------------------------------------------------------------------------
// ADR-0001 Phase 2 Integration Tests
// ---------------------------------------------------------------------------

/// 6. Unified Client + Server merge: zero lost columns from either side,
///    duplicate-code rows joined strictly by `legacy_index` (never collapsed by `code`).
#[test]
fn phase2_unify_merges_client_and_server_with_zero_lost_columns_and_dup_code_safety() {
    let ws = temp_workspace("phase2_unify_merge");

    let client_cols = vec![
        SyntheticColumn {
            name: "Code".into(),
            field_type: "clcode".into(),
            visibility: Visibility::Client,
            default_value: Some(json!("")),
        },
        SyntheticColumn {
            name: "IconID".into(),
            field_type: "dword".into(),
            visibility: Visibility::Client,
            default_value: Some(json!(0)),
        },
        SyntheticColumn {
            name: "ClientTooltipTag".into(),
            field_type: "string[32]".into(),
            visibility: Visibility::Client,
            default_value: Some(json!("")),
        },
    ];
    let server_cols = vec![
        SyntheticColumn {
            name: "Code".into(),
            field_type: "clcode".into(),
            visibility: Visibility::Client,
            default_value: Some(json!("")),
        },
        SyntheticColumn {
            name: "LvLim".into(),
            field_type: "dword".into(),
            visibility: Visibility::Client,
            default_value: Some(json!(0)),
        },
        SyntheticColumn {
            name: "DropRate".into(),
            field_type: "float".into(),
            visibility: Visibility::Server,
            default_value: Some(json!(0.0)),
        },
    ];

    let mut c_rows = Vec::new();
    let mut s_rows = Vec::new();
    for i in 0..3u32 {
        let mut cr = BTreeMap::new();
        cr.insert("Code".into(), json!("iamdup01")); // duplicate code across all 3 rows!
        cr.insert("IconID".into(), json!(100 + i));
        cr.insert("ClientTooltipTag".into(), json!(format!("tag_{i}")));
        c_rows.push(cr);

        let mut sr = BTreeMap::new();
        sr.insert("Code".into(), json!("iamdup01"));
        sr.insert("LvLim".into(), json!(50 + i));
        sr.insert("DropRate".into(), json!(0.05 * f64::from(i + 1)));
        s_rows.push(sr);
    }

    let input = SyntheticUnifyInput {
        canonical_table: "AmuletItem".into(),
        source_version: "4.15".into(),
        locale: "en-ph".into(),
        client_table: Some(SyntheticTable {
            table_name: "Item_AmuletItem".into(),
            source_version: "4.15".into(),
            columns: client_cols,
            rows: c_rows,
        }),
        server_table: Some(SyntheticTable {
            table_name: "AmuletItem".into(),
            source_version: "4.15".into(),
            columns: server_cols,
            rows: s_rows,
        }),
        strings: Vec::new(),
    };

    let sum = unify_synthetic_pair(&input, &ws, false, DEFAULT_MAX_SHARD_BYTES)
        .expect("unify pair");
    assert_eq!(sum.canonical_tables, 1);
    assert_eq!(sum.merged_pairs, 1);
    assert_eq!(sum.rows_imported, 3);
    assert_eq!(sum.duplicate_codes_preserved, 2);

    let discovered = discover_tables_recursive(&ws.join("tables")).expect("discover");
    let tbl = discovered.get("AmuletItem").expect("AmuletItem present");
    assert_eq!(tbl.domain.as_deref(), Some("items"));

    let meta = load_table_meta(&ws.join("tables"), "AmuletItem").expect("meta");
    assert_eq!(meta.domain.as_deref(), Some("items"));
    assert_eq!(meta.source_legacy_tables.len(), 2);
    for expected_col in ["Code", "IconID", "ClientTooltipTag", "LvLim", "DropRate"] {
        assert!(
            meta.fields.contains_key(expected_col),
            "missing unified column {expected_col}"
        );
    }

    let rows = load_table_rows(&tbl.shards).expect("rows");
    assert_eq!(rows.len(), 3);
    assert_eq!(rows[1].legacy_index, Some(1));
    assert_eq!(rows[1].fields.get("IconID"), Some(&json!(101)));
    assert_eq!(rows[1].fields.get("ClientTooltipTag"), Some(&json!("tag_1")));
    assert_eq!(rows[1].fields.get("LvLim"), Some(&json!(51)));
    assert_eq!(rows[1].fields.get("DropRate"), Some(&json!(0.10)));

    let _ = fs::remove_dir_all(&ws);
}

/// 7. Localized strings extraction (`strings/en-ph/`) keyed by permanent `RecordId`
///    and compiled into `dist/client/strings/en-ph/` + `dist/web/strings/en-ph/`.
#[test]
fn phase2_strings_extracted_by_record_id_and_compiled() {
    let ws = temp_workspace("phase2_strings");
    let cols = vec![SyntheticColumn {
        name: "Code".into(),
        field_type: "clcode".into(),
        visibility: Visibility::Client,
        default_value: None,
    }];
    let mut r0 = BTreeMap::new();
    r0.insert("Code".into(), json!("iam001"));
    let mut r1 = BTreeMap::new();
    r1.insert("Code".into(), json!("iam002"));

    let input = SyntheticUnifyInput {
        canonical_table: "AmuletItem".into(),
        source_version: "4.15".into(),
        locale: "en-ph".into(),
        client_table: Some(SyntheticTable {
            table_name: "Item_AmuletItem".into(),
            source_version: "4.15".into(),
            columns: cols,
            rows: vec![r0, r1],
        }),
        server_table: None,
        strings: vec![
            SyntheticStringRow {
                legacy_index: 0,
                field_path: "name".into(),
                text: "Novus Amulet".into(),
            },
            SyntheticStringRow {
                legacy_index: 0,
                field_path: "description".into(),
                text: "Forged in Reforged Faith Online.".into(),
            },
            SyntheticStringRow {
                legacy_index: 1,
                field_path: "name".into(),
                text: "Ether Amulet".into(),
            },
        ],
    };

    let sum = unify_synthetic_pair(&input, &ws, false, DEFAULT_MAX_SHARD_BYTES).expect("unify");
    assert_eq!(sum.string_tables_written, 1);
    assert_eq!(sum.string_entries_written, 3);

    let st_list = discover_string_tables(&ws.join("strings")).expect("discover strings");
    assert_eq!(st_list.len(), 1);
    assert_eq!(st_list[0].locale, "en-ph");
    assert_eq!(st_list[0].table_name, "AmuletItem");
    let entries = load_string_table(&st_list[0].path).expect("load strings");
    assert_eq!(entries.len(), 3);
    assert_eq!(entries[0].id, RecordId(1));

    let report = validate_workspace(&ws).expect("validate");
    assert!(report.is_ok(), "validation errors: {:?}", report.errors);
    assert_eq!(report.string_files_checked, 1);
    assert_eq!(report.strings_checked, 3);

    let dist = ws.join("dist");
    let comp = compile_workspace(&CompileOptions {
        data_dir: ws.clone(),
        out_dir: dist.clone(),
    })
    .expect("compile");
    assert_eq!(comp.string_files, 2); // client + web

    let c_bytes = fs::read(dist.join("client/strings/en-ph/AmuletItem.msgpack.zst"))
        .expect("read compiled client strings");
    let c_payload: StringTablePayload =
        load_compiled_table(&c_bytes, CompileTarget::Client, None).expect("decode client strings");
    assert_eq!(c_payload.locale, "en-ph");
    assert_eq!(c_payload.entries.len(), 3);
    assert_eq!(c_payload.entries[0].text, "Forged in Reforged Faith Online.");

    let _ = fs::remove_dir_all(&ws);
}

/// 8. Recursive domain folder I/O + `< max_shard_bytes` sharding across multiple domains.
#[test]
fn phase2_recursive_domain_folder_io_and_sharding() {
    let ws = temp_workspace("phase2_domain_sharding");
    let tables_dir = ws.join("tables");

    let mut rows = Vec::new();
    for i in 1..=60u64 {
        let mut r = CanonicalRow::new(RecordId(i), synaptix_data_schema::LegacyIndex::some(i as u32));
        r.fields
            .insert("Code".into(), json!(format!("rec_{i:04}_payload_{}", "X".repeat(60))));
        rows.push(r);
    }

    let (paths, _bytes) =
        save_table_rows_sharded_in_domain(&tables_dir, Some("economy"), "CombineTable", &rows, 1500)
            .expect("save sharded in domain");
    assert!(paths.len() > 1, "expected multiple shards");
    assert!(paths[0].to_string_lossy().contains("economy"));

    let discovered = discover_tables_recursive(&tables_dir).expect("discover recursive");
    let tbl = discovered.get("CombineTable").expect("CombineTable found");
    assert_eq!(tbl.domain.as_deref(), Some("economy"));
    assert_eq!(tbl.shards.len(), paths.len());

    let reloaded = load_table_rows(&tbl.shards).expect("reload sharded rows");
    assert_eq!(reloaded.len(), 60);
    assert_eq!(reloaded[0].id, RecordId(1));
    assert_eq!(reloaded[59].id, RecordId(60));

    let _ = fs::remove_dir_all(&ws);
}

/// 9. Post-unification canary leak scan: server-only secrets merged alongside client columns
///    NEVER leak into compressed or decompressed `dist/client/` or `dist/web/` artifacts.
#[test]
fn phase2_unified_canary_secrets_never_leak() {
    let ws = temp_workspace("phase2_canary");
    let canary_drop = "PHASE2_CANARY_DROP_RNG_8831";
    let canary_ai = "PHASE2_CANARY_AI_AGGRO_4429";

    let client_table = SyntheticTable {
        table_name: "Item_WeaponItem".into(),
        source_version: "4.15".into(),
        columns: vec![SyntheticColumn {
            name: "Code".into(),
            field_type: "clcode".into(),
            visibility: Visibility::Client,
            default_value: None,
        }],
        rows: vec![BTreeMap::from([("Code".into(), json!("iwswd01"))])],
    };
    let server_table = SyntheticTable {
        table_name: "WeaponItem".into(),
        source_version: "4.15".into(),
        columns: vec![
            SyntheticColumn {
                name: "Code".into(),
                field_type: "clcode".into(),
                visibility: Visibility::Client,
                default_value: None,
            },
            SyntheticColumn {
                name: "drop_rng_secret".into(),
                field_type: "string[64]".into(),
                visibility: Visibility::Server,
                default_value: None,
            },
            SyntheticColumn {
                name: "ai_aggro_formula".into(),
                field_type: "string[64]".into(),
                visibility: Visibility::Server,
                default_value: None,
            },
        ],
        rows: vec![BTreeMap::from([
            ("Code".into(), json!("iwswd01")),
            ("drop_rng_secret".into(), json!(canary_drop)),
            ("ai_aggro_formula".into(), json!(canary_ai)),
        ])],
    };

    let input = SyntheticUnifyInput {
        canonical_table: "WeaponItem".into(),
        source_version: "4.15".into(),
        locale: "en-ph".into(),
        client_table: Some(client_table),
        server_table: Some(server_table),
        strings: vec![SyntheticStringRow {
            legacy_index: 0,
            field_path: "name".into(),
            text: "Synaptix Blade".into(),
        }],
    };
    unify_synthetic_pair(&input, &ws, false, DEFAULT_MAX_SHARD_BYTES).expect("unify canary");

    let dist = ws.join("dist");
    compile_workspace(&CompileOptions {
        data_dir: ws.clone(),
        out_dir: dist.clone(),
    })
    .expect("compile canary");

    let client_raw = fs::read(dist.join("client/WeaponItem.msgpack.zst")).expect("client raw");
    let web_raw = fs::read(dist.join("web/WeaponItem.msgpack.zst")).expect("web raw");
    let client_payload: ClientTablePayload =
        load_compiled_table(&client_raw, CompileTarget::Client, None).expect("client decode");
    let web_payload: WebTablePayload =
        load_compiled_table(&web_raw, CompileTarget::Web, None).expect("web decode");
    let client_json = serde_json::to_string(&client_payload).expect("client json");
    let web_json = serde_json::to_string(&web_payload).expect("web json");

    for c in [canary_drop, canary_ai] {
        assert!(!contains_subslice(&client_raw, c.as_bytes()));
        assert!(!contains_subslice(&web_raw, c.as_bytes()));
        assert!(!client_json.contains(c));
        assert!(!web_json.contains(c));
    }

    let server_raw = fs::read(dist.join("server/WeaponItem.msgpack.zst")).expect("server raw");
    let server_payload: ServerTablePayload =
        load_compiled_table(&server_raw, CompileTarget::Server, None).expect("server decode");
    let server_json = serde_json::to_string(&server_payload).expect("server json");
    assert!(server_json.contains(canary_drop));
    assert!(server_json.contains(canary_ai));

    let _ = fs::remove_dir_all(&ws);
}

/// 10. Double-build byte-identical determinism across unified domain folders AND localized strings.
#[test]
fn phase2_double_build_determinism_across_domains_and_strings() {
    let ws = temp_workspace("phase2_determinism");

    let input = SyntheticUnifyInput {
        canonical_table: "RingItem".into(),
        source_version: "4.15".into(),
        locale: "en-ph".into(),
        client_table: Some(SyntheticTable {
            table_name: "Item_RingItem".into(),
            source_version: "4.15".into(),
            columns: vec![SyntheticColumn {
                name: "Code".into(),
                field_type: "clcode".into(),
                visibility: Visibility::Client,
                default_value: None,
            }],
            rows: vec![
                BTreeMap::from([("Code".into(), json!("irng01"))]),
                BTreeMap::from([("Code".into(), json!("irng02"))]),
            ],
        }),
        server_table: Some(SyntheticTable {
            table_name: "RingItem".into(),
            source_version: "4.15".into(),
            columns: vec![SyntheticColumn {
                name: "DropRate".into(),
                field_type: "float".into(),
                visibility: Visibility::Server,
                default_value: None,
            }],
            rows: vec![
                BTreeMap::from([("DropRate".into(), json!(0.25))]),
                BTreeMap::from([("DropRate".into(), json!(0.10))]),
            ],
        }),
        strings: vec![
            SyntheticStringRow {
                legacy_index: 0,
                field_path: "name".into(),
                text: "Ring of Faith".into(),
            },
            SyntheticStringRow {
                legacy_index: 1,
                field_path: "name".into(),
                text: "Ring of Dawn".into(),
            },
        ],
    };
    unify_synthetic_pair(&input, &ws, false, DEFAULT_MAX_SHARD_BYTES).expect("unify");

    let dist_a = ws.join("dist_a");
    let dist_b = ws.join("dist_b");
    let sum_a = compile_workspace(&CompileOptions {
        data_dir: ws.clone(),
        out_dir: dist_a.clone(),
    })
    .expect("compile A");
    let sum_b = compile_workspace(&CompileOptions {
        data_dir: ws.clone(),
        out_dir: dist_b.clone(),
    })
    .expect("compile B");

    assert_eq!(sum_a.manifest, sum_b.manifest);
    assert_eq!(
        fs::read(dist_a.join("manifest.json")).expect("man A"),
        fs::read(dist_b.join("manifest.json")).expect("man B")
    );
    for art in &sum_a.manifest.artifacts {
        let ba = fs::read(dist_a.join(&art.relative_path)).expect("art A");
        let bb = fs::read(dist_b.join(&art.relative_path)).expect("art B");
        assert_eq!(ba, bb);
        assert_eq!(sha256_hex(&ba), art.sha256);
    }

    let _ = fs::remove_dir_all(&ws);
}
