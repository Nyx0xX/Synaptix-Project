use serde_json::json;
use std::collections::BTreeMap;
use synaptix_data_schema::{
    collapse_row_fields, detect_array_rules, encode_compiled_table, expand_row_fields,
    generate_json_schemas, load_compiled_table, ClientRow, ClientTablePayload, CodecError,
    CompileTarget, FieldMeta, RecordId, TableMeta, Visibility, MAX_DECOMPRESSED_BYTES,
    SYXD_FORMAT_VERSION, SYXD_HEADER_LEN, SYXD_MAGIC,
};

#[test]
fn visibility_defaults_to_server_deny_by_default() {
    assert_eq!(Visibility::default(), Visibility::Server);
    let meta = FieldMeta::new("drop_rate", "float");
    assert_eq!(meta.visibility, Visibility::Server);

    let table_meta = TableMeta {
        table_name: "Item".to_string(),
        domain: None,
        source_legacy_table: Some("WeaponItem".to_string()),
        source_legacy_tables: Vec::new(),
        schema_version: 1,
        fields: BTreeMap::new(),
        array_rules: Vec::new(),
    };
    assert_eq!(
        table_meta.field_visibility("untagged_secret_formula"),
        Visibility::Server
    );
}

#[test]
fn array_collapse_round_trip_is_lossless() {
    let cols = vec![
        "code".to_string(),
        "Material1".to_string(),
        "Material2".to_string(),
        "Material3".to_string(),
        "Eff#1".to_string(),
        "Eff#2".to_string(),
        "Param_1".to_string(),
        "Param_2".to_string(),
        "_44".to_string(),
        "_45".to_string(),
        "unk1".to_string(),
        "unk2".to_string(),
    ];
    let rules = detect_array_rules(&cols);
    assert_eq!(rules.len(), 3);

    let mut raw = BTreeMap::new();
    raw.insert("code".to_string(), json!("iwkna01"));
    raw.insert("Material1".to_string(), json!("mat_iron"));
    raw.insert("Material3".to_string(), json!("mat_gold"));
    raw.insert("Eff#1".to_string(), json!(10));
    raw.insert("Eff#2".to_string(), json!(25));
    raw.insert("Param_1".to_string(), json!(1.5));
    raw.insert("Param_2".to_string(), json!(2.75));
    raw.insert("_44".to_string(), json!(99));
    raw.insert("unk1".to_string(), json!(7));

    let collapsed = collapse_row_fields(&raw, &rules);
    assert_eq!(
        collapsed.get("Material"),
        Some(&json!(["mat_iron", null, "mat_gold"]))
    );
    assert_eq!(collapsed.get("Eff"), Some(&json!([10, 25])));
    assert_eq!(collapsed.get("Param"), Some(&json!([1.5, 2.75])));
    // Placeholders are NOT collapsed.
    assert_eq!(collapsed.get("_44"), Some(&json!(99)));
    assert_eq!(collapsed.get("unk1"), Some(&json!(7)));

    let expanded = expand_row_fields(&collapsed, &rules);
    assert_eq!(expanded, raw);
}

#[test]
fn syxd_codec_round_trip_and_malformed_zero_panic_fuzz() {
    let mut fields = BTreeMap::new();
    fields.insert("name".to_string(), json!("Reforged Blade"));
    fields.insert("attack".to_string(), json!(420));
    let payload = ClientTablePayload {
        table_name: "WeaponItem".to_string(),
        schema_version: 1,
        rows: vec![ClientRow {
            id: RecordId(1),
            legacy_index: Some(0),
            fields,
        }],
    };

    let (encoded, uncompressed_len, hash) =
        encode_compiled_table(CompileTarget::Client, &payload).expect("encode should succeed");
    assert!(uncompressed_len > 0);
    assert_eq!(hash.len(), 64);

    let decoded: ClientTablePayload =
        load_compiled_table(&encoded, CompileTarget::Client, Some(&hash))
            .expect("decode should succeed");
    assert_eq!(decoded, payload);

    // Target mismatch must fail cleanly.
    let err = load_compiled_table::<ClientTablePayload>(&encoded, CompileTarget::Web, Some(&hash));
    assert!(matches!(err, Err(CodecError::TargetMismatch { .. })));

    // Empty / truncated inputs.
    assert!(matches!(
        load_compiled_table::<ClientTablePayload>(&[], CompileTarget::Client, None),
        Err(CodecError::TruncatedHeader { .. })
    ));
    assert!(matches!(
        load_compiled_table::<ClientTablePayload>(&encoded[..10], CompileTarget::Client, None),
        Err(CodecError::TruncatedHeader { .. })
    ));

    // Corrupted magic.
    let mut bad_magic = encoded.clone();
    bad_magic[0] = b'X';
    assert!(matches!(
        load_compiled_table::<ClientTablePayload>(&bad_magic, CompileTarget::Client, None),
        Err(CodecError::InvalidMagic)
    ));

    // Unsupported version.
    let mut bad_ver = encoded.clone();
    bad_ver[4] = 99;
    assert!(matches!(
        load_compiled_table::<ClientTablePayload>(&bad_ver, CompileTarget::Client, None),
        Err(CodecError::UnsupportedVersion(99))
    ));

    // Oversized decompressed length header (zstd bomb guard).
    let mut bomb_header = Vec::with_capacity(SYXD_HEADER_LEN + 8);
    bomb_header.extend_from_slice(&SYXD_MAGIC);
    bomb_header.extend_from_slice(&SYXD_FORMAT_VERSION.to_le_bytes());
    bomb_header.push(CompileTarget::Client.as_byte());
    bomb_header.extend_from_slice(&((MAX_DECOMPRESSED_BYTES as u64) + 1).to_le_bytes());
    bomb_header.extend_from_slice(&8u64.to_le_bytes());
    bomb_header.extend_from_slice(&[0u8; 8]);
    assert!(matches!(
        load_compiled_table::<ClientTablePayload>(&bomb_header, CompileTarget::Client, None),
        Err(CodecError::DecompressedTooLarge { .. })
    ));

    // Bad checksum.
    let bad_hash = "0".repeat(64);
    assert!(matches!(
        load_compiled_table::<ClientTablePayload>(&encoded, CompileTarget::Client, Some(&bad_hash)),
        Err(CodecError::ChecksumMismatch { .. })
    ));

    // Deterministic pseudo-random fuzz loop (>= 10,000 mutated buffers) — zero panics.
    let mut state: u64 = 0x5EED_CAFE_BABE_1234;
    let next_u64 = |s: &mut u64| -> u64 {
        let mut x = *s;
        x ^= x << 13;
        x ^= x >> 7;
        x ^= x << 17;
        *s = x;
        x
    };

    for i in 0..10_500usize {
        let mode = i % 4;
        let buf = match mode {
            0 => {
                // Mutate 1..=4 bytes of a valid buffer.
                let mut mutated = encoded.clone();
                let flips = ((next_u64(&mut state) % 4) + 1) as usize;
                for _ in 0..flips {
                    let pos = (next_u64(&mut state) as usize) % mutated.len();
                    mutated[pos] ^= ((next_u64(&mut state) & 0xFF) as u8) | 1;
                }
                mutated
            }
            1 => {
                // Truncate valid buffer at random offset.
                let cut = (next_u64(&mut state) as usize) % encoded.len();
                encoded[..cut].to_vec()
            }
            2 => {
                // Valid SYXD header with random garbage compressed payload.
                let payload_len = (next_u64(&mut state) % 96) as usize;
                let mut v = Vec::with_capacity(SYXD_HEADER_LEN + payload_len);
                v.extend_from_slice(&SYXD_MAGIC);
                v.extend_from_slice(&SYXD_FORMAT_VERSION.to_le_bytes());
                v.push(CompileTarget::Client.as_byte());
                v.extend_from_slice(&(64u64).to_le_bytes());
                v.extend_from_slice(&(payload_len as u64).to_le_bytes());
                for _ in 0..payload_len {
                    v.push((next_u64(&mut state) & 0xFF) as u8);
                }
                v
            }
            _ => {
                // Pure random bytes (0..=128 bytes).
                let len = (next_u64(&mut state) % 129) as usize;
                let mut v = Vec::with_capacity(len);
                for _ in 0..len {
                    v.push((next_u64(&mut state) & 0xFF) as u8);
                }
                v
            }
        };
        // Must never panic regardless of Ok or Err.
        let _ = load_compiled_table::<ClientTablePayload>(&buf, CompileTarget::Client, None);
    }
}

#[test]
fn generate_json_schemas_is_deterministic() {
    let base = std::env::temp_dir().join(format!(
        "synaptix_schema_gen_test_{}",
        std::process::id()
    ));
    let dir_a = base.join("a");
    let dir_b = base.join("b");
    let _ = std::fs::remove_dir_all(&base);

    let files_a = generate_json_schemas(&dir_a).expect("schema gen A");
    let files_b = generate_json_schemas(&dir_b).expect("schema gen B");
    assert_eq!(files_a.len(), files_b.len());
    assert!(files_a.len() >= 10);

    for (pa, pb) in files_a.iter().zip(files_b.iter()) {
        assert_eq!(pa.file_name(), pb.file_name());
        let ba = std::fs::read(pa).expect("read schema A");
        let bb = std::fs::read(pb).expect("read schema B");
        assert_eq!(ba, bb, "schema output must be deterministic");
        assert!(
            !ba.contains(&b'\r'),
            "schema files must use LF line endings"
        );
    }

    let _ = std::fs::remove_dir_all(&base);
}
