use std::path::{Path, PathBuf};
use synaptix_parser::item_importer::{
    apply_import, apply_import_with_options, detect_default_base_item_spr,
    extract_texture_filenames_from_bytes, find_item_spr, normalize_rf_rel_path,
    resolve_client_root, scan_donor_diff, ImportOptions, ImportSelection,
};
use synaptix_parser::item_version::{detect_item_version, ItemFormatVersion};
use synaptix_parser::workspace::ParserWorkspace;

const VANILLA_BACKUP_415: &str =
    r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\_synaptix_backup_455\20261128_090123\Studio_415_input";
const VANILLA_415: &str =
    r"D:\Coding Zone\Synaptix_Project\Synaptix Studio\dist\Synaptix Studio\4.15\Parser\output";
const TW_455: &str = r"D:\Games\RF Online TW 455\CCRPLAY\RFOnline\DataTable";

fn resolve_vanilla_415_root() -> Option<&'static Path> {
    let bk = Path::new(VANILLA_BACKUP_415);
    if bk.is_dir() {
        return Some(bk);
    }
    let van = Path::new(VANILLA_415);
    van.is_dir().then_some(van)
}

fn copy_dir_files(src: &Path, dst: &Path, names: &[&str]) {
    std::fs::create_dir_all(dst).unwrap();
    for n in names {
        let s = src.join(n);
        if s.is_file() {
            std::fs::copy(&s, dst.join(n)).unwrap();
        }
    }
}

#[test]
fn cross_version_importer_replicates_tw455_items_to_aop415_client_and_server() {
    let Some(van_root) = resolve_vanilla_415_root() else {
        return;
    };
    let tw_dir = Path::new(TW_455);
    if !tw_dir.is_dir() {
        return;
    }

    let tmp: PathBuf = std::env::temp_dir().join("synaptix_importer_test_ws");
    let _ = std::fs::remove_dir_all(&tmp);
    let cli_dst = tmp.join("Client").join("DataTable");
    let srv_dst = tmp.join("Server").join("Script");

    copy_dir_files(
        &van_root.join("Client").join("DataTable"),
        &cli_dst,
        &["Item.edf", "Resource.edf"],
    );
    copy_dir_files(
        &van_root.join("Client").join("DataTable").join("en-ph"),
        &cli_dst.join("en-ph"),
        &["NDItem.edf"],
    );
    copy_dir_files(
        &van_root.join("Server").join("Script"),
        &srv_dst,
        &[
            "WeaponItem.dat",
            "WeaponItem_str.dat",
            "UpperItem.dat",
            "UpperItem_str.dat",
            "cloaKItem.dat",
            "cloaKItem_str.dat",
        ],
    );

    let mut ws = ParserWorkspace::new();
    ws.open_folder(&tmp).unwrap();

    let scan = scan_donor_diff(&mut ws, tw_dir).unwrap();
    assert_eq!(scan.donor_version, ItemFormatVersion::Rf455);

    let weapon_cat = scan.categories.iter().find(|c| c.table_idx == 6).unwrap();
    assert_eq!(weapon_cat.new_count, 1181);
    let upper_cat = scan.categories.iter().find(|c| c.table_idx == 1).unwrap();
    assert_eq!(upper_cat.new_count, 237);
    let cloak_cat = scan.categories.iter().find(|c| c.table_idx == 8).unwrap();
    assert_eq!(cloak_cat.new_count, 471);

    // Pick 2 Weapons, 2 Uppers, 2 Cloaks
    let mut picks = Vec::new();
    for tidx in [6usize, 1usize, 8usize] {
        for cand in scan.candidates.iter().filter(|c| c.table_idx == tidx).take(2) {
            assert!(
                cand.auto_donor_row.is_some(),
                "Expected auto_donor_row for table {tidx}"
            );
            picks.push(ImportSelection {
                table_idx: cand.table_idx,
                donor_row: cand.donor_row,
                override_code: Some(cand.suggested_code.clone()),
                override_name: Some(cand.target_name.clone()),
                donor_server_row: cand.auto_donor_row,
            });
        }
    }
    assert_eq!(picks.len(), 6);

    let rep = apply_import(&mut ws, tw_dir, &picks, true).unwrap();
    assert_eq!(rep.imported_items, 6);
    assert_eq!(rep.client_tables_updated, 3);
    assert_eq!(rep.nditem_names_added, 6);
    assert!(rep.server_files_updated.len() >= 6);

    // Verify in-memory AoP 4.15 structure & row counts
    let item_np = ws.open_file(&cli_dst.join("Item.edf")).unwrap();
    let item_doc = ws.doc(&item_np).unwrap();
    assert_eq!(detect_item_version(item_doc), Some(ItemFormatVersion::Aop415));
    assert_eq!(item_doc.tables[6].count(), weapon_cat.target_rows + 2);
    assert_eq!(item_doc.tables[1].count(), upper_cat.target_rows + 2);
    assert_eq!(item_doc.tables[1].row_size, 240);
    assert_eq!(item_doc.tables[8].count(), cloak_cat.target_rows + 2);
    assert_eq!(item_doc.tables[8].row_size, 244);

    // Save all dirty files and verify clean reload
    let saved = ws.save_all().unwrap();
    assert!(saved.len() >= 8);

    let mut ws2 = ParserWorkspace::new();
    ws2.open_folder(&tmp).unwrap();
    let item2 = ws2.open_file(&cli_dst.join("Item.edf")).unwrap();
    assert_eq!(ws2.doc(&item2).unwrap().tables[6].count(), weapon_cat.target_rows + 2);
    let w_srv2 = ws2.open_file(&srv_dst.join("WeaponItem.dat")).unwrap();
    assert_eq!(ws2.doc(&w_srv2).unwrap().tables[0].count(), weapon_cat.target_rows + 2);
    let u_srv2 = ws2.open_file(&srv_dst.join("UpperItem.dat")).unwrap();
    assert_eq!(ws2.doc(&u_srv2).unwrap().tables[0].count(), upper_cat.target_rows + 2);
    let c_srv2 = ws2.open_file(&srv_dst.join("cloaKItem.dat")).unwrap();
    assert_eq!(ws2.doc(&c_srv2).unwrap().tables[0].count(), cloak_cat.target_rows + 2);

    let _ = std::fs::remove_dir_all(&tmp);
}

#[test]
fn normalize_rf_rel_path_handles_slashes_and_dots() {
    assert_eq!(
        normalize_rf_rel_path(r".\CHARACTER\PLAYER\MESH\"),
        PathBuf::from("CHARACTER").join("PLAYER").join("MESH")
    );
    assert_eq!(
        normalize_rf_rel_path("./Item/Texture/"),
        PathBuf::from("Item").join("Texture")
    );
    assert_eq!(
        normalize_rf_rel_path(r"  .\Chef\..\Mesh\sword.msh  "),
        PathBuf::from("Chef").join("Mesh").join("sword.msh")
    );
}

#[test]
fn extract_texture_filenames_finds_supported_extensions_and_deduplicates() {
    let mut blob = Vec::new();
    blob.extend_from_slice(b"\x00\x01.\\Tex\\weapon_01.DDS\x00\x02");
    blob.extend_from_slice(b"junk/WEAPON_01.dds\x00");
    blob.extend_from_slice(b"armor-alpha_2.r3t\x00foo.txt\x00");
    blob.extend_from_slice(b"shield_glow.TGA\x00cape.bmp\x00helm.tex\x00.dds\x00");

    let names = extract_texture_filenames_from_bytes(&blob);
    assert_eq!(
        names,
        vec![
            "weapon_01.DDS",
            "armor-alpha_2.r3t",
            "shield_glow.TGA",
            "cape.bmp",
            "helm.tex",
        ]
    );
}

#[test]
fn resolve_client_root_and_find_item_spr_work() {
    let tmp = std::env::temp_dir().join("synaptix_spr_lookup_test");
    let _ = std::fs::remove_dir_all(&tmp);
    let dt = tmp.join("DataTable");
    std::fs::create_dir_all(&dt).unwrap();

    assert_eq!(resolve_client_root(&dt), Some(tmp.clone()));
    assert_eq!(find_item_spr(&tmp), None);

    let en_ph_spr = tmp.join("SpriteImage").join("en-ph").join("item.spr");
    std::fs::create_dir_all(en_ph_spr.parent().unwrap()).unwrap();
    std::fs::write(&en_ph_spr, b"dummy").unwrap();
    assert_eq!(find_item_spr(&tmp), Some(en_ph_spr.clone()));

    let common_spr = tmp.join("SpriteImage").join("common").join("item.spr");
    std::fs::create_dir_all(common_spr.parent().unwrap()).unwrap();
    std::fs::write(&common_spr, b"dummy").unwrap();
    assert_eq!(find_item_spr(&tmp), Some(common_spr.clone()));
    assert_eq!(detect_default_base_item_spr(Some(&tmp)), Some(common_spr));

    let _ = std::fs::remove_dir_all(&tmp);
}

#[test]
fn apply_import_with_options_copies_assets_and_patches_item_spr() {
    let Some(van_root) = resolve_vanilla_415_root() else {
        return;
    };
    let tw_dir = Path::new(TW_455);
    if !tw_dir.is_dir() {
        return;
    }

    let tmp: PathBuf = std::env::temp_dir().join("synaptix_importer_full_opts_ws");
    let _ = std::fs::remove_dir_all(&tmp);
    let cli_root = tmp.join("Client");
    let cli_dst = cli_root.join("DataTable");
    let srv_dst = tmp.join("Server").join("Script");

    copy_dir_files(
        &van_root.join("Client").join("DataTable"),
        &cli_dst,
        &["Item.edf", "Resource.edf"],
    );
    copy_dir_files(
        &van_root.join("Client").join("DataTable").join("en-ph"),
        &cli_dst.join("en-ph"),
        &["NDItem.edf"],
    );
    copy_dir_files(
        &van_root.join("Server").join("Script"),
        &srv_dst,
        &["WeaponItem.dat", "WeaponItem_str.dat"],
    );

    let mut ws = ParserWorkspace::new();
    ws.open_folder(&tmp).unwrap();

    let scan = scan_donor_diff(&mut ws, tw_dir).unwrap();
    assert!(scan.donor_client_root.is_some());

    let picks: Vec<ImportSelection> = scan
        .candidates
        .iter()
        .filter(|c| c.table_idx == 6)
        .take(2)
        .map(|cand| ImportSelection {
            table_idx: cand.table_idx,
            donor_row: cand.donor_row,
            override_code: Some(cand.suggested_code.clone()),
            override_name: Some(cand.target_name.clone()),
            donor_server_row: cand.auto_donor_row,
        })
        .collect();
    assert_eq!(picks.len(), 2);

    let opts = ImportOptions {
        merge_resource_edf: true,
        copy_3d_assets: true,
        patch_sprite_icons: true,
        import_set_effects: true,
        import_combines: true,
        import_stores: false,
        target_client_root: Some(cli_root.clone()),
        base_target_item_spr: detect_default_base_item_spr(None),
        ..ImportOptions::default()
    };
    let rep = apply_import_with_options(&mut ws, tw_dir, &picks, &opts).unwrap();
    assert_eq!(rep.imported_items, 2);
    if scan.donor_item_spr.is_some() && opts.base_target_item_spr.is_some() {
        assert!(!rep.patched_spr_paths.is_empty() || rep.icons_patched == 0);
    }

    let _ = std::fs::remove_dir_all(&tmp);
}

#[test]
fn strip_win_verbatim_cleans_unc_and_drive_prefixes() {
    use synaptix_parser::item_importer::strip_win_verbatim;
    assert_eq!(
        strip_win_verbatim(Path::new(r"\\?\D:\Coding Zone\Synaptix_Project")),
        PathBuf::from(r"D:\Coding Zone\Synaptix_Project")
    );
    assert_eq!(
        strip_win_verbatim(Path::new(r"\\?\UNC\server\share\dir")),
        PathBuf::from(r"\\server\share\dir")
    );
}
