use std::path::PathBuf;

use synaptix_parser::doc::Document;
use synaptix_parser::health::{find_everywhere, run_health_check};
use synaptix_parser::inspector::inspect_row;
use synaptix_parser::joins::{apply_joins, desc_ref_column, edit_joined_cell, read_joined_cell};
use synaptix_parser::links::LinkSet;
use synaptix_parser::schema::Registry;
use synaptix_parser::workbook_api::{
    all_workbook_targets, export_workbook, preview_import_workbook,
};
use synaptix_parser::workspace::{detect_roles, ParserWorkspace};

fn studio_415_input_dir() -> PathBuf {
    PathBuf::from(env!("CARGO_MANIFEST_DIR"))
        .join("..")
        .join("..")
        .join("dist")
        .join("Synaptix Studio")
        .join("4.15")
        .join("Parser")
        .join("input")
}

fn game_data_dir() -> PathBuf {
    studio_415_input_dir()
}

#[test]
fn embedded_schemas_and_links_load_cleanly() {
    let (reg, errors) = Registry::load_embedded();
    assert!(errors.is_empty(), "embedded schema errors: {errors:?}");
    assert!(reg.schemas.len() >= 140, "expected >=140 schemas, got {}", reg.schemas.len());

    let links = LinkSet::load_embedded().expect("embedded links should load");
    assert!(
        links.rules.len() > 2000,
        "expected >2000 rules, got {}",
        links.rules.len()
    );
}

#[test]
fn gamedata_roundtrips_byte_exact() {
    let gd = game_data_dir();
    if !gd.is_dir() {
        return;
    }
    let (reg, errors) = Registry::load_embedded();
    assert!(errors.is_empty());

    let mut dirs = vec![(gd.join("Client"), "edf"), (gd.join("Server").join("Script"), "dat")];
    let mut checked = 0usize;
    while let Some((dir, want_ext)) = dirs.pop() {
        for entry in std::fs::read_dir(&dir).unwrap().flatten() {
            let p = entry.path();
            if p.is_dir() {
                if p.file_name()
                    .and_then(|n| n.to_str())
                    .is_some_and(|n| !n.eq_ignore_ascii_case(".synaptix-backup"))
                {
                    dirs.push((p, want_ext));
                }
                continue;
            }
            let is_data = p
                .extension()
                .and_then(|x| x.to_str())
                .is_some_and(|x| x.eq_ignore_ascii_case(want_ext));
            if !is_data {
                continue;
            }
            let original = std::fs::read(&p).unwrap();
            let doc = Document::open_bytes(&p, original.clone(), &reg)
                .unwrap_or_else(|e| panic!("failed to open {}: {e}", p.display()));
            let again = doc.to_bytes();
            assert_eq!(
                original.len(),
                again.len(),
                "size mismatch on {}",
                p.display()
            );
            assert_eq!(
                original,
                again,
                "byte mismatch on {}",
                p.display()
            );
            checked += 1;
        }
    }
    assert!(checked > 50, "expected >50 data files in GameData, checked {checked}");
}

#[test]
fn workspace_roles_catalog_joins_and_filter_sort() {
    let gd = game_data_dir();
    if !gd.is_dir() {
        return;
    }
    let roles = detect_roles(&gd);
    assert!(roles.client.is_some(), "expected client role");
    assert!(roles.server.is_some(), "expected server role");
    assert!(roles.map.is_some(), "expected map role");

    let mut ws = ParserWorkspace::new();
    ws.open_folder(&gd).expect("open_folder");
    assert_eq!(ws.locale, "en-ph");
    assert!(ws.locales().iter().any(|l| l.eq_ignore_ascii_case("en-ph")));

    let catalog = ws.catalog();
    assert!(!catalog.is_empty(), "catalog should discover subjects");

    let item_path = ws
        .files
        .iter()
        .find(|f| {
            !ws.in_any_locale(&f.path)
                && f.path
                    .file_name()
                    .and_then(|n| n.to_str())
                    .is_some_and(|n| n.eq_ignore_ascii_case("Item.edf"))
        })
        .map(|f| f.path.clone())
        .expect("Item.edf in workspace");

    let weapon_idx = ws
        .doc(&item_path)
        .unwrap()
        .tables
        .iter()
        .position(|t| t.name.eq_ignore_ascii_case("WeaponItem"))
        .expect("WeaponItem table");

    let metas = apply_joins(&mut ws, &item_path, weapon_idx).expect("apply_joins");
    assert!(
        metas.iter().any(|m| m.name.eq_ignore_ascii_case("Name")),
        "expected joined Name column"
    );
    assert!(
        metas
            .iter()
            .any(|m| m.name.eq_ignore_ascii_case("Description")
                || m.name.eq_ignore_ascii_case("Description (en-ph)")),
        "expected joined Description column, got: {:?}",
        metas.iter().map(|m| &m.name).collect::<Vec<_>>()
    );

    let doc = ws.docs.get_mut(&item_path).unwrap();
    let table = &mut doc.tables[weapon_idx];
    let name_extra = table
        .extra
        .iter()
        .position(|e| e.name.eq_ignore_ascii_case("Name"))
        .unwrap();
    assert!(
        table.extra[name_extra].values.iter().any(|v| !v.trim().is_empty()),
        "joined WeaponItem names should be non-empty"
    );
    let name_col = table.cols.len() + name_extra;
    let filtered = table
        .set_view("name:sword", Some((name_col, false)))
        .expect("filter and sort on joined Name");
    assert!(filtered > 0, "expected non-empty filtered WeaponItem rows");

    let hits = find_everywhere(&ws, "Sword", false, false, 50);
    assert!(!hits.is_empty(), "expected find_everywhere to find Sword");

    let insp = inspect_row(&mut ws, &item_path, weapon_idx, 0, 0).expect("inspect_row");
    assert!(!insp.fields.is_empty());
    assert!(!insp.raw_bytes.is_empty());
}

#[test]
fn workbook_export_and_dry_run_import_zero_diff() {
    let gd = game_data_dir();
    if !gd.is_dir() {
        return;
    }
    let mut ws = ParserWorkspace::new();
    ws.open_folder(&gd).unwrap();
    ws.catalog();

    let targets = all_workbook_targets(&ws);
    assert!(!targets.is_empty(), "expected workbook targets");

    let tmp_dir = std::env::temp_dir().join(format!("synaptix-wb-test-{}", std::process::id()));
    let _ = std::fs::remove_dir_all(&tmp_dir);
    std::fs::create_dir_all(&tmp_dir).unwrap();

    for name in ["WeaponItem", "PlayerStat", "Skill"] {
        if let Some(t) = targets.iter().find(|t| t.table.eq_ignore_ascii_case(name)) {
            let xlsx = tmp_dir.join(format!("{name}.xlsx"));
            let exp = export_workbook(&ws, t, &xlsx)
                .unwrap_or_else(|e| panic!("export {name}: {e}"));
            assert!(exp.rows > 0, "{name} exported 0 rows");

            let prev = preview_import_workbook(&ws, t, &xlsx)
                .unwrap_or_else(|e| panic!("preview {name}: {e}"));
            assert!(prev.valid, "{name} preview errors: {:?}", prev.errors);
            assert_eq!(
                prev.total_changes(),
                0,
                "{name} round-trip should have 0 changes, got {:?}",
                prev.changes
            );
            assert!(prev.added.is_empty());
            assert!(prev.removed.is_empty());
        }
    }

    let _ = std::fs::remove_dir_all(&tmp_dir);
}

#[test]
fn health_check_and_relations_run_cleanly() {
    let gd = game_data_dir();
    if !gd.is_dir() {
        return;
    }
    let mut ws = ParserWorkspace::new();
    ws.open_folder(&gd).unwrap();
    let rep = run_health_check(&mut ws, None);
    assert!(rep.item_summary.is_some());
    assert!(rep.relation_summary.is_some());
    assert!(rep.good_count > 0);
}

fn live_415_input_dir() -> PathBuf {
    studio_415_input_dir()
}

#[test]
fn nd_item_desc_joins_and_edits_via_desc_pointer() {
    let dir = live_415_input_dir();
    let raw_item_path = dir.join("Client").join("DataTable").join("Item.edf");
    if !raw_item_path.is_file() {
        return;
    }

    let mut ws = ParserWorkspace::new();
    ws.open_folder(&dir).unwrap();
    let item_path = ws.open_file(&raw_item_path).unwrap();

    // 1. Verify WeaponItem lookup uses Description pointer instead of file_row
    let weapon_idx = ws
        .doc(&item_path)
        .unwrap()
        .tables
        .iter()
        .position(|t| t.name.eq_ignore_ascii_case("WeaponItem"))
        .unwrap();
    let metas = apply_joins(&mut ws, &item_path, weapon_idx).unwrap();
    let desc_meta = metas
        .iter()
        .find(|m| m.name.eq_ignore_ascii_case("Description") || m.name.eq_ignore_ascii_case("Description (en-ph)"))
        .expect("WeaponItem Description joined meta")
        .clone();
    assert!(desc_meta.desc_key_col.is_some());

    // Row 999 (JM Staff, Description=803) should mention Force, not Cutting and stabbing
    let d999 = read_joined_cell(&ws, &desc_meta, &item_path, weapon_idx, 999);
    assert!(
        d999.contains("Force"),
        "expected WeaponItem row 999 (Description=803) to mention Force, got: {d999:?}"
    );
    // Row 10050 (Saint Siege Bow, Description=9681) must be non-empty
    let d10050 = read_joined_cell(&ws, &desc_meta, &item_path, weapon_idx, 10050);
    assert!(
        d10050.to_ascii_lowercase().contains("arrow"),
        "expected WeaponItem row 10050 (Description=9681) to mention arrow, got: {d10050:?}"
    );

    // 2. Verify BulletItem row 427 (Mineral Rocket [1000], Description=462)
    let bullet_idx = ws
        .doc(&item_path)
        .unwrap()
        .tables
        .iter()
        .position(|t| t.name.eq_ignore_ascii_case("BulletItem"))
        .unwrap();
    let b_metas = apply_joins(&mut ws, &item_path, bullet_idx).unwrap();
    let b_desc = b_metas
        .iter()
        .find(|m| m.name.eq_ignore_ascii_case("Description") || m.name.eq_ignore_ascii_case("Description (en-ph)"))
        .unwrap()
        .clone();
    let d427 = read_joined_cell(&ws, &b_desc, &item_path, bullet_idx, 427);
    assert!(
        d427.contains("Earth Single Damage Launcher"),
        "expected BulletItem row 427 to mention Earth Single Damage Launcher, got: {d427:?}"
    );

    // 3. In-memory edit tests on WeaponItem (never saved to disk)
    // 3a. Add description to a row with missing/unlinked ID (row 11612)
    apply_joins(&mut ws, &item_path, weapon_idx).unwrap();
    edit_joined_cell(
        &mut ws,
        &desc_meta,
        &item_path,
        weapon_idx,
        11612,
        "Custom Mythic Launcher Desc",
    )
    .unwrap();
    assert_eq!(
        read_joined_cell(&ws, &desc_meta, &item_path, weapon_idx, 11612),
        "Custom Mythic Launcher Desc"
    );

    // 3b. Copy-on-write when editing a shared Description ID
    let dkc = desc_ref_column(&ws.doc(&item_path).unwrap().tables[weapon_idx]).unwrap();
    let (row_a, row_b) = {
        let tbl = &ws.doc(&item_path).unwrap().tables[weapon_idx];
        let mut by_id: std::collections::HashMap<String, usize> = std::collections::HashMap::new();
        let mut pair = None;
        for r in 0..tbl.count() {
            let mut s = String::new();
            tbl.cell_text(r, dkc, &mut s);
            if s != "4294967295" {
                if let Some(&prev) = by_id.get(&s) {
                    pair = Some((prev, r));
                    break;
                }
                by_id.insert(s, r);
            }
        }
        pair.expect("expected at least one shared WeaponItem Description ID")
    };
    let before_b = read_joined_cell(&ws, &desc_meta, &item_path, weapon_idx, row_b);
    edit_joined_cell(
        &mut ws,
        &desc_meta,
        &item_path,
        weapon_idx,
        row_a,
        "Split Shared Description",
    )
    .unwrap();
    assert_eq!(
        read_joined_cell(&ws, &desc_meta, &item_path, weapon_idx, row_a),
        "Split Shared Description"
    );
    assert_eq!(
        read_joined_cell(&ws, &desc_meta, &item_path, weapon_idx, row_b),
        before_b,
        "sibling row sharing the old Description ID must remain unchanged"
    );

    // 3c. Clear description sets pointer to 4294967295
    edit_joined_cell(&mut ws, &desc_meta, &item_path, weapon_idx, 11612, "").unwrap();
    assert_eq!(
        read_joined_cell(&ws, &desc_meta, &item_path, weapon_idx, 11612),
        ""
    );
    let mut ptr = String::new();
    ws.doc(&item_path).unwrap().tables[weapon_idx].cell_text(11612, dkc, &mut ptr);
    assert!(
        ptr == "4294967295" || ptr == "-1",
        "expected cleared Description pointer to be 4294967295 or -1, got {ptr:?}"
    );
}
