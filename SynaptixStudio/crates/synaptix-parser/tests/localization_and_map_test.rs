use std::fs;
use std::path::{Path, PathBuf};

use synaptix_parser::doc::Document;
use synaptix_parser::encoding::{encoding_for_locale, TextEncoding};
use synaptix_parser::localize::{
    apply_localization_preview, clone_locale, export_translation_pack, harvest_from_dirs,
    preview_auto_translate, preview_import_translation_pack, validate_candidate, OfflineTranslator,
};
use synaptix_parser::schema::Registry;
use synaptix_parser::workspace::ParserWorkspace;

const AOP_CLIENT_DIR: &str = r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Client\DataTable";
const AOP_SERVER_DIR: &str = r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Server\Zoneserver\RF_Bin\script";

fn collect_files_with_ext(dir: &Path, ext: &str, out: &mut Vec<PathBuf>) {
    if let Ok(rd) = fs::read_dir(dir) {
        for entry in rd.flatten() {
            let p = entry.path();
            if p.is_dir() {
                if p.file_name()
                    .and_then(|n| n.to_str())
                    .is_some_and(|n| n.starts_with('.'))
                {
                    continue;
                }
                collect_files_with_ext(&p, ext, out);
            } else if p
                .extension()
                .is_some_and(|e| e.eq_ignore_ascii_case(ext))
            {
                out.push(p);
            }
        }
    }
}

fn copy_dir_recursive(src: &Path, dst: &Path) {
    fs::create_dir_all(dst).unwrap();
    for entry in fs::read_dir(src).unwrap().flatten() {
        let p = entry.path();
        let target = dst.join(entry.file_name());
        if p.is_dir() {
            copy_dir_recursive(&p, &target);
        } else {
            fs::copy(&p, &target).unwrap();
        }
    }
}

#[test]
fn aop_client_49_edfs_open_typed_and_byte_exact() {
    let client_dir = Path::new(AOP_CLIENT_DIR);
    if !client_dir.is_dir() {
        return;
    }
    let (reg, errs) = Registry::load_default();
    assert!(errs.is_empty(), "schema errors: {errs:?}");

    let mut edfs = Vec::new();
    collect_files_with_ext(client_dir, "edf", &mut edfs);
    edfs.sort();
    assert!(edfs.len() >= 49, "expected >= 49 .edf files, found {}", edfs.len());

    for path in &edfs {
        let orig = fs::read(path).unwrap();
        let doc = Document::open(path, &reg)
            .unwrap_or_else(|e| panic!("failed to open {}: {e}", path.display()));
        assert!(
            !doc.schema.is_empty(),
            "{} opened untyped (no schema matched)",
            path.display()
        );
        assert!(
            doc.tables.iter().any(|t| !t.generic),
            "{} had only generic tables",
            path.display()
        );
        let round = doc.to_bytes();
        let is_map_edf = path
            .file_name()
            .and_then(|n| n.to_str())
            .is_some_and(|n| n.eq_ignore_ascii_case("map.edf"));
        if is_map_edf {
            // `write_minimap` normalizes `PointCountByte` (`row[17]`) to `g.len()`; verify idempotence.
            let doc2 = Document::open_bytes(path, round.clone(), &reg)
                .unwrap_or_else(|e| panic!("failed to re-open {}: {e}", path.display()));
            assert_eq!(
                doc2.to_bytes(),
                round,
                "idempotent roundtrip mismatch for {}",
                path.display()
            );
        } else {
            assert_eq!(
                round,
                orig,
                "byte-exact mismatch for {}",
                path.display()
            );
        }
    }
}

#[test]
fn aop_server_155_dats_open_typed_and_byte_exact() {
    let server_dir = Path::new(AOP_SERVER_DIR);
    if !server_dir.is_dir() {
        return;
    }
    let (reg, errs) = Registry::load_default();
    assert!(errs.is_empty(), "schema errors: {errs:?}");

    let mut dats = Vec::new();
    collect_files_with_ext(server_dir, "dat", &mut dats);
    dats.sort();
    assert!(dats.len() >= 155, "expected >= 155 .dat files, found {}", dats.len());

    for path in &dats {
        let orig = fs::read(path).unwrap();
        let doc = Document::open(path, &reg)
            .unwrap_or_else(|e| panic!("failed to open {}: {e}", path.display()));
        let is_mount_dat = path
            .file_name()
            .and_then(|n| n.to_str())
            .is_some_and(|n| {
                n.eq_ignore_ascii_case("mountitem.dat")
                    || n.eq_ignore_ascii_case("mountitem_str.dat")
            });
        if !is_mount_dat {
            assert!(
                !doc.schema.is_empty(),
                "{} opened untyped (no schema matched)",
                path.display()
            );
            assert!(
                doc.tables.iter().any(|t| !t.generic),
                "{} had only generic tables",
                path.display()
            );
        }
        let round = doc.to_bytes();
        assert_eq!(
            round,
            orig,
            "byte-exact mismatch for {}",
            path.display()
        );
    }
}

#[test]
fn ru_nditem_decodes_cyrillic_and_saves_byte_exact() {
    let path = Path::new(AOP_CLIENT_DIR).join("ru-ru").join("NDItem.edf");
    let (reg, _) = Registry::load_default();
    let orig = fs::read(&path).unwrap();
    let doc = Document::open(&path, &reg).unwrap();
    assert_eq!(doc.encoding(), TextEncoding::Windows1251);

    let mut found_cyrillic = false;
    let mut buf = String::new();
    for t in &doc.tables {
        for r in 0..t.count().min(200) {
            for c in 0..t.cols.len() {
                buf.clear();
                t.cell_text(r, c, &mut buf);
                if buf.chars().any(|ch| ('\u{0410}'..='\u{044F}').contains(&ch)) {
                    found_cyrillic = true;
                    break;
                }
            }
            if found_cyrillic {
                break;
            }
        }
        if found_cyrillic {
            break;
        }
    }
    assert!(found_cyrillic, "expected Cyrillic characters in ru-ru/NDItem.edf");
    assert_eq!(doc.to_bytes(), orig);
}

#[test]
fn harvest_tm_en_ph_to_ru_ru_exceeds_5000_pairs() {
    let client_dir = Path::new(AOP_CLIENT_DIR);
    let (reg, _) = Registry::load_default();
    let (tm, report) =
        harvest_from_dirs(&reg, &client_dir.join("en-ph"), &client_dir.join("ru-ru")).unwrap();
    assert!(
        report.files_paired >= 5,
        "expected >= 5 paired files, got {}",
        report.files_paired
    );
    assert!(
        tm.len() > 5000,
        "expected > 5,000 unique bilingual pairs, got {}",
        tm.len()
    );
}

#[test]
fn end_to_end_clone_autotranslate_pack_and_apply() {
    let temp = std::env::temp_dir().join(format!(
        "synaptix_loc_test_{}_{}",
        std::process::id(),
        std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)
            .unwrap()
            .as_nanos()
    ));
    let client_dir = temp.join("Client").join("DataTable");
    fs::create_dir_all(&client_dir).unwrap();

    // Copy Map.edf + en-ph into temp workspace
    let src_root = Path::new(AOP_CLIENT_DIR);
    fs::copy(src_root.join("Map.edf"), client_dir.join("Map.edf")).unwrap();
    fs::copy(src_root.join("Item.edf"), client_dir.join("Item.edf")).unwrap();
    copy_dir_recursive(&src_root.join("en-ph"), &client_dir.join("en-ph"));

    // 1. clone_locale en-ph -> en-id
    let report = clone_locale(&client_dir, "en-ph", "en-id", false).unwrap();
    assert!(report.files_copied > 0);
    // Refuses overwrite when overwrite == false
    assert!(clone_locale(&client_dir, "en-ph", "en-id", false).is_err());

    let mut ws = ParserWorkspace::new();
    ws.open_folder(&client_dir).unwrap();

    // 2. preview_auto_translate with starter_for_locale("en-id")
    let translator = OfflineTranslator::starter_for_locale("en-id");
    let preview = preview_auto_translate(
        &mut ws,
        "en-ph",
        "en-id",
        encoding_for_locale("en-id"),
        &translator,
    )
    .unwrap();
    assert!(preview.valid_count > 0, "expected > 0 auto-translate hits");

    // Verify tag/placeholder & protected term preservation on translator directly
    let hit = translator
        .translate("{00ff00}Increases Attack by 10% for Bellato MAU %d{ffffff}")
        .unwrap();
    assert!(hit.translated.contains("{00ff00}"));
    assert!(hit.translated.contains("{ffffff}"));
    assert!(hit.translated.contains("%d"));
    assert!(hit.translated.contains("Bellato"));
    assert!(hit.translated.contains("MAU"));

    // 3. Byte-limit overflow rejection on string[32] (max 31 bytes)
    let overflow = validate_candidate(
        "Short",
        "This translated string is way longer than thirty-one bytes",
        TextEncoding::Windows1252,
        31,
        false,
    );
    assert!(overflow.is_some(), "expected byte-limit overflow rejection");

    // 4. Export missing-only .xlsx & .tsv
    let pack_xlsx = temp.join("pack_id.xlsx");
    let pack_tsv = temp.join("pack_id.tsv");
    let exp_xlsx = export_translation_pack(&mut ws, "en-ph", "en-id", &pack_xlsx, true).unwrap();
    let exp_tsv = export_translation_pack(&mut ws, "en-ph", "en-id", &pack_tsv, true).unwrap();
    assert!(exp_xlsx.unique_rows > 0);
    assert_eq!(exp_xlsx.unique_rows, exp_tsv.unique_rows);
    assert!(pack_xlsx.is_file());
    assert!(pack_tsv.is_file());

    // Edit TSV pack: translate first row's Target and re-import + apply
    let tsv_content = fs::read_to_string(&pack_tsv).unwrap();
    let mut lines: Vec<String> = tsv_content.lines().map(ToString::to_string).collect();
    assert!(lines.len() > 1);
    let mut cols: Vec<String> = lines[1].split('\t').map(ToString::to_string).collect();
    let sample_file = cols[1].clone();
    let sample_source = cols[5].clone();
    let custom_target = "Item Uji Coba";
    cols[6] = custom_target.to_string();
    lines[1] = cols.join("\t");
    let edited_tsv = temp.join("pack_id_edited.tsv");
    fs::write(&edited_tsv, lines.join("\n")).unwrap();

    let import_preview = preview_import_translation_pack(
        &mut ws,
        "en-ph",
        "en-id",
        TextEncoding::Windows1252,
        &edited_tsv,
    )
    .unwrap();
    assert!(import_preview.valid_count >= 1);

    let apply_res = apply_localization_preview(
        &mut ws,
        "en-id",
        TextEncoding::Windows1252,
        &import_preview,
        false,
    )
    .unwrap();
    assert!(apply_res.cells_applied >= 1);

    // Re-open the modified .edf and verify translated text is persisted
    let reopened = Document::open(&client_dir.join("en-id").join(&sample_file), &ws.reg).unwrap();
    let mut found = false;
    let mut buf = String::new();
    for t in &reopened.tables {
        for r in 0..t.count() {
            for c in 0..t.cols.len() {
                buf.clear();
                t.cell_text(r, c, &mut buf);
                if buf == custom_target {
                    found = true;
                    break;
                }
            }
            if found {
                break;
            }
        }
        if found {
            break;
        }
    }
    assert!(
        found,
        "expected translated text '{custom_target}' (from '{sample_source}') in {}",
        sample_file
    );

    let _ = fs::remove_dir_all(&temp);
}

#[test]
fn force_utf8_nd_and_edf_encryption_round_trip() {
    let temp = std::env::temp_dir().join(format!(
        "synaptix_utf8_enc_test_{}_{}",
        std::process::id(),
        std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)
            .unwrap()
            .as_nanos()
    ));
    let client_dir = temp.join("Client").join("DataTable");
    let ru_dir = client_dir.join("ru-ru");
    fs::create_dir_all(&ru_dir).unwrap();
    let ru_nditem = ru_dir.join("NDItem.edf");
    fs::copy(
        Path::new(AOP_CLIENT_DIR).join("ru-ru").join("NDItem.edf"),
        &ru_nditem,
    )
    .unwrap();

    // 1. Test force_utf8_nd toggle on ParserWorkspace
    let mut ws = ParserWorkspace::new();
    assert!(!ws.force_utf8_nd);
    ws.open_file(&ru_nditem).unwrap();
    assert_eq!(ws.doc(&ru_nditem).unwrap().encoding(), TextEncoding::Windows1251);

    ws.set_force_utf8_nd(true);
    assert!(ws.force_utf8_nd);
    assert_eq!(ws.doc(&ru_nditem).unwrap().encoding(), TextEncoding::Utf8);

    ws.set_force_utf8_nd(false);
    assert!(!ws.force_utf8_nd);
    assert_eq!(ws.doc(&ru_nditem).unwrap().encoding(), TextEncoding::Windows1251);

    // 2. Test Document::is_edf, save_as_unencrypted, and save_as_encrypted
    let doc = Document::open(&ru_nditem, &ws.reg).unwrap();
    assert!(doc.is_edf());

    let plain_dir = temp.join("plain");
    let reenc_dir = temp.join("reenc");
    fs::create_dir_all(&plain_dir).unwrap();
    fs::create_dir_all(&reenc_dir).unwrap();

    let plain_path = plain_dir.join("NDItem.edf");
    doc.save_as_unencrypted(&plain_path).unwrap();
    let plain_bytes = fs::read(&plain_path).unwrap();
    assert!(!synaptix_parser::edf::is_edf(&plain_bytes));

    let mut plain_doc = Document::open(&plain_path, &ws.reg).unwrap();
    assert!(!plain_doc.is_edf());
    assert_eq!(plain_doc.tables[0].count(), doc.tables[0].count());

    let reenc_path = reenc_dir.join("NDItem.edf");
    plain_doc.save_as_encrypted(&reenc_path).unwrap();
    assert!(plain_doc.is_edf());
    let reenc_bytes = fs::read(&reenc_path).unwrap();
    assert!(synaptix_parser::edf::is_edf(&reenc_bytes));

    let reenc_doc = Document::open(&reenc_path, &ws.reg).unwrap();
    assert!(reenc_doc.is_edf());
    assert_eq!(reenc_doc.payload_bytes(), doc.payload_bytes());

    let _ = fs::remove_dir_all(&temp);
}

#[test]
fn sanitize_cp949_text_unit() {
    let (s, qf, cf) = synaptix_parser::localize::sanitize_cp949_text(
        "Press ¡®A¡¯ or ¡°Ctrl+A¡±, talic£¬precious stone£¬ jade.",
    );
    assert_eq!(s, "Press 'A' or \"Ctrl+A\", talic, precious stone, jade.");
    assert_eq!(qf, 4);
    assert_eq!(cf, 2);
}

#[test]
fn tw455_zh_tw_hint_and_uihelp_mbcs_brace_roundtrip() {
    let dir = Path::new(r"D:\Games\RF Online TW 455\CCRPLAY\RFOnline\DataTable\zh-tw");
    if !dir.is_dir() {
        return;
    }
    let (reg, errs) = Registry::load_embedded();
    assert!(errs.is_empty());

    let mut saw_big5_brace_char = false;
    for name in ["Hint.edf", "UIHelp.edf"] {
        let p = dir.join(name);
        let original = fs::read(&p).unwrap();
        let doc = Document::open_bytes(&p, original.clone(), &reg).unwrap();
        assert_eq!(doc.encoding(), TextEncoding::Big5);
        assert_eq!(doc.to_bytes(), original, "byte-exact mismatch on {name}");

        let t = &doc.tables[0];
        let text_col = t
            .cols
            .iter()
            .position(|c| c.name.eq_ignore_ascii_case("Text"))
            .unwrap();
        let mut buf = String::new();
        for r in 0..t.count() {
            buf.clear();
            t.cell_text(r, text_col, &mut buf);
            if buf.contains('現') || buf.contains('開') || buf.contains('認') {
                saw_big5_brace_char = true;
            }
            assert!(
                !buf.contains("現{") && !buf.contains("開{") && !buf.contains("認{"),
                "leaked MBCS brace in {name} row {r}: {buf:?}"
            );
            t.validate_cell(text_col, &buf)
                .unwrap_or_else(|e| panic!("{name} row {r} failed validate_cell: {e}"));
        }
    }
    assert!(saw_big5_brace_char, "expected Big5 0x7B/0x7D trail-byte chars");
}

#[test]
fn aop_en_ph_hint_and_uihelp_are_clean_ascii_english() {
    let dir = Path::new(AOP_CLIENT_DIR).join("en-ph");
    if !dir.is_dir() {
        return;
    }
    let (reg, errs) = Registry::load_embedded();
    assert!(errs.is_empty());

    for name in ["Hint.edf", "UIHelp.edf"] {
        let p = dir.join(name);
        let original = fs::read(&p).unwrap();
        let doc = Document::open_bytes(&p, original.clone(), &reg).unwrap();
        assert_eq!(doc.to_bytes(), original, "byte-exact mismatch on {name}");

        let t = &doc.tables[0];
        let text_col = t
            .cols
            .iter()
            .position(|c| c.name.eq_ignore_ascii_case("Text"))
            .unwrap();
        let mut buf = String::new();
        for r in 0..t.count() {
            buf.clear();
            t.cell_text(r, text_col, &mut buf);
            assert!(
                !buf.bytes().any(|b| b >= 0x80),
                "{name} row {r} still contains non-ASCII bytes: {buf:?}"
            );
            t.validate_cell(text_col, &buf)
                .unwrap_or_else(|e| panic!("{name} row {r} failed validate_cell: {e}"));
        }
    }
}

#[test]
fn starter_presets_preserve_protected_terms_and_tags() {
    for loc in OfflineTranslator::supported_preset_locales() {
        let tr = OfflineTranslator::starter_for_locale(loc);
        assert!(!tr.patterns.is_empty(), "empty patterns for {loc}");
        assert!(!tr.glossary.is_empty(), "empty glossary for {loc}");
        let hit = tr
            .translate("{ffff00}Increases Attack by 15%")
            .unwrap_or_else(|| panic!("expected pattern hit for {loc}"));
        assert!(hit.translated.starts_with("{ffff00}"), "{loc}: {hit:?}");
        assert!(hit.translated.contains("15"), "{loc}: {hit:?}");
        let ghit = tr
            .translate("Bellato Weapon")
            .unwrap_or_else(|| panic!("expected glossary hit for {loc}"));
        assert!(ghit.translated.contains("Bellato"), "{loc}: {ghit:?}");
    }
}

#[test]
fn batch_sync_clones_and_syncs_missing_rows_from_master() {
    let temp = std::env::temp_dir().join(format!(
        "synaptix_batch_sync_{}_{}",
        std::process::id(),
        std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)
            .unwrap()
            .as_nanos()
    ));
    let client_dir = temp.join("Client").join("DataTable");
    fs::create_dir_all(&client_dir).unwrap();

    let src_root = Path::new(AOP_CLIENT_DIR);
    fs::copy(src_root.join("Map.edf"), client_dir.join("Map.edf")).unwrap();
    fs::copy(src_root.join("Item.edf"), client_dir.join("Item.edf")).unwrap();
    copy_dir_recursive(&src_root.join("en-ph"), &client_dir.join("en-ph"));

    let (reg, errs) = Registry::load_embedded();
    assert!(errs.is_empty());

    // First sync creates en-id from en-ph and translates matching entries
    let rep1 = synaptix_parser::localize::batch_sync_locales_from_master(
        &reg,
        &client_dir,
        "en-ph",
        &["en-id".to_string()],
        true,
    )
    .unwrap();
    assert!(rep1.files_cloned > 0);
    assert!(rep1.cells_translated > 0);
    assert!(client_dir.join("en-id").join("NDItem.edf").is_file());

    // Append 1 row to master en-ph/NDItem.edf table 0 and verify second sync adds it
    let master_nd_path = client_dir.join("en-ph").join("NDItem.edf");
    let mut master_nd = Document::open(&master_nd_path, &reg).unwrap();
    let old_cnt = master_nd.tables[0].count();
    master_nd.insert_rows(0, old_cnt, 1, None).unwrap();
    master_nd.set_cell(0, old_cnt, 0, "Test Sword").unwrap();
    master_nd.save(None, false).unwrap();

    let rep2 = synaptix_parser::localize::batch_sync_locales_from_master(
        &reg,
        &client_dir,
        "en-ph",
        &["en-id".to_string()],
        true,
    )
    .unwrap();
    assert!(rep2.rows_synced >= 1);
    let dst_nd = Document::open(&client_dir.join("en-id").join("NDItem.edf"), &reg).unwrap();
    assert_eq!(dst_nd.tables[0].count(), old_cnt + 1);

    let _ = fs::remove_dir_all(&temp);
}
