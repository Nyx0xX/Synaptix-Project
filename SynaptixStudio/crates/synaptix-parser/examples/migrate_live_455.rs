use std::collections::{HashMap, HashSet};
use std::path::Path;

use synaptix_parser::doc::Document;
use synaptix_parser::extended_importer::{
    apply_extended_import, scan_extended_donor, ExtendedDomain, ExtendedImportOptions,
    ExtendedSelection,
};
use synaptix_parser::item_importer::{
    apply_import_with_options, scan_donor_diff, ImportOptions, ImportSelection,
};
use synaptix_parser::schema::Registry;
use synaptix_parser::workspace::ParserWorkspace;

const STUDIO_INPUT: &str =
    r"D:\Coding Zone\Synaptix_Project\Synaptix Studio\dist\Synaptix Studio\4.15\Parser\input";
const TW_455_DT: &str = r"D:\Games\RF Online TW 455\CCRPLAY\RFOnline\DataTable";
const AOP_CLIENT_ROOT: &str = r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Client";
const AOP_ITEM_SPR: &str =
    r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Client\SpriteImage\common\item.spr";
const GLOSSARY_JSON: &str =
    r"C:\Users\ASUS\.gemini\antigravity\brain\7370fb8d-d3aa-4634-94ff-49db8092959c\scratch\tw455_glossary.json";

fn truncate_ascii(s: &str, max_bytes: usize) -> String {
    let clean: String = s
        .chars()
        .filter(|c| c.is_ascii() && !c.is_control())
        .collect();
    let trimmed = clean.trim();
    if trimmed.len() <= max_bytes {
        trimmed.to_string()
    } else {
        trimmed[..max_bytes].trim_end().to_string()
    }
}

fn harvest_tm(
    aop_dt: &Path,
    tw_dt: &Path,
    reg: &Registry,
    tm: &mut HashMap<String, String>,
) {
    for fn_name in ["NDItem.edf", "NDSkillForce.edf", "NDCharacter.edf"] {
        let Ok(da) = Document::open(&aop_dt.join("en-ph").join(fn_name), reg) else {
            continue;
        };
        let Ok(dt) = Document::open(&tw_dt.join("zh-tw").join(fn_name), reg) else {
            continue;
        };
        for ti in 0..da.tables.len().min(dt.tables.len()) {
            let ta = &da.tables[ti];
            let tt = &dt.tables[ti];
            for r in 0..ta.count().min(tt.count()) {
                let mut en = String::new();
                let mut zh = String::new();
                ta.cell_text(r, 0, &mut en);
                tt.cell_text(r, 0, &mut zh);
                let en = en.trim();
                let zh = zh.trim();
                if !zh.is_empty()
                    && !zh.is_ascii()
                    && !en.is_empty()
                    && en != "0"
                    && en.is_ascii()
                {
                    tm.entry(zh.to_string()).or_insert_with(|| en.to_string());
                }
            }
        }
    }
}

fn translate_zh_to_en(
    src: &str,
    tm: &HashMap<String, String>,
    glossary: &[(String, String)],
    fallback_target: &str,
    max_bytes: usize,
) -> String {
    let trimmed = src.trim();
    if let Some(en) = tm.get(trimmed) {
        let out = truncate_ascii(en, max_bytes);
        if !out.is_empty() {
            return out;
        }
    }
    if !trimmed.is_empty() && trimmed.is_ascii() {
        let out = truncate_ascii(trimmed, max_bytes);
        if !out.is_empty() {
            return out;
        }
    }
    if !trimmed.is_empty() {
        let mut s = trimmed.to_string();
        for (zh, en) in glossary {
            if s.contains(zh.as_str()) {
                s = s.replace(zh.as_str(), en.as_str());
            }
        }
        s = s
            .replace('（', "(")
            .replace('）', ")")
            .replace('［', "[")
            .replace('］', "]")
            .replace('：', ":")
            .replace('＋', "+")
            .replace('－', "-")
            .replace('％', "%")
            .replace('　', " ");
        let ascii: String = s
            .chars()
            .map(|c| if (' '..='~').contains(&c) { c } else { ' ' })
            .collect();
        let collapsed: String = ascii.split_whitespace().collect::<Vec<_>>().join(" ");
        let collapsed = collapsed
            .replace(" ]", "]")
            .replace(" )", ")")
            .replace("[ ", "[")
            .replace("( ", "(");
        if collapsed.chars().filter(|c| c.is_ascii_alphanumeric()).count() >= 2 {
            let out = truncate_ascii(&collapsed, max_bytes);
            if !out.is_empty() {
                return out;
            }
        }
    }
    let fb = truncate_ascii(fallback_target, max_bytes);
    if !fb.is_empty() {
        fb
    } else {
        "RF455 Item".to_string()
    }
}

fn main() {
    let g_raw =
        std::fs::read_to_string(GLOSSARY_JSON).expect("Failed to read tw455_glossary.json");
    let glossary: Vec<(String, String)> =
        serde_json::from_str(&g_raw).expect("Failed to parse tw455_glossary.json");

    let input_root = Path::new(STUDIO_INPUT);
    let donor_dir = Path::new(TW_455_DT);
    let client_root = Path::new(AOP_CLIENT_ROOT);
    let item_spr = Path::new(AOP_ITEM_SPR);

    // Pre-flight file size assertions
    let nd_lang_size = std::fs::metadata(input_root.join(r"Client\DataTable\en-ph\NDLanguage.edf"))
        .expect("Missing NDLanguage.edf")
        .len();
    assert_eq!(
        nd_lang_size, 234_507,
        "Pre-flight failed: NDLanguage.edf size is {nd_lang_size}, expected 234507"
    );
    let nd_item_size = std::fs::metadata(input_root.join(r"Client\DataTable\en-ph\NDItem.edf"))
        .expect("Missing NDItem.edf")
        .len();
    assert!(
        nd_item_size >= 7_900_000,
        "Pre-flight failed: NDItem.edf size is {nd_item_size}, expected >= 7900000"
    );

    let mut ws = ParserWorkspace::new();
    ws.open_folder(input_root)
        .expect("Failed to open Studio 4.15 input workspace");

    let cloak_np = ws
        .open_file(&input_root.join(r"Server\Script\cloaKItem.dat"))
        .expect("Failed to open cloaKItem.dat");
    let cloak_rows = ws.doc(&cloak_np).unwrap().tables[0].count();
    assert_eq!(
        cloak_rows, 2071,
        "Pre-flight failed: cloaKItem.dat rows is {cloak_rows}, expected 2071"
    );
    println!(
        "Pre-flight OK: NDLanguage.edf={nd_lang_size}B, NDItem.edf={nd_item_size}B, cloaKItem.dat={cloak_rows} rows"
    );

    let mut tm = HashMap::new();
    harvest_tm(
        &input_root.join(r"Client\DataTable"),
        donor_dir,
        &ws.reg,
        &mut tm,
    );
    println!(
        "Loaded {} glossary rules + {} exact TM pairs. Sample Infernal Sword: {:?}",
        glossary.len(),
        tm.len(),
        translate_zh_to_en("地獄龍骨光束劍[Rare M]", &tm, &glossary, "fallback", 63)
    );

    // 1. Scan & Import ALL Server-compatible Item tables (has_server_dat == true)
    println!("Scanning TW 4.55 Item.edf...");
    let item_scan = scan_donor_diff(&mut ws, donor_dir).expect("scan_donor_diff failed");
    let allowed_tables: HashSet<usize> = item_scan
        .categories
        .iter()
        .filter(|c| c.has_server_dat)
        .map(|c| c.table_idx)
        .collect();
    println!(
        "Item scan: {} total candidates across {} server-compatible categories.",
        item_scan.candidates.len(),
        allowed_tables.len()
    );

    let item_sels: Vec<ImportSelection> = item_scan
        .candidates
        .iter()
        .filter(|c| allowed_tables.contains(&c.table_idx))
        .map(|c| {
            let name = translate_zh_to_en(&c.source_name, &tm, &glossary, &c.target_name, 63);
            ImportSelection {
                table_idx: c.table_idx,
                donor_row: c.donor_row,
                override_code: Some(c.suggested_code.clone()),
                override_name: Some(name),
                donor_server_row: c.auto_donor_row,
            }
        })
        .collect();

    println!(
        "Applying {} items (with Resource.edf, 3D assets, item.spr, SetEffects, Combines)...",
        item_sels.len()
    );
    let item_opts = ImportOptions {
        merge_resource_edf: true,
        copy_3d_assets: true,
        patch_sprite_icons: true,
        import_set_effects: true,
        import_combines: true,
        import_stores: false,
        import_timers: false,
        import_effects: false,
        import_make_data: false,
        target_client_root: Some(client_root.to_path_buf()),
        base_target_item_spr: Some(item_spr.to_path_buf()),
    };
    let item_rep = apply_import_with_options(&mut ws, donor_dir, &item_sels, &item_opts)
        .expect("apply_import_with_options failed");
    println!(
        "Items applied: {} items | client_tbls={} | nd_names={} | nd_descs={} | res={}m+{}b+{}a | 3d={}m+{}t | icons={} (exp={}, app={}) | sets={} | combines={} | sprs={:?}",
        item_rep.imported_items,
        item_rep.client_tables_updated,
        item_rep.nditem_names_added,
        item_rep.nditem_descs_added,
        item_rep.resources_merged,
        item_rep.bones_merged,
        item_rep.animations_merged,
        item_rep.mesh_files_copied,
        item_rep.texture_files_copied,
        item_rep.icons_patched,
        item_rep.icon_sheets_expanded,
        item_rep.icon_sheets_appended,
        item_rep.set_effects_imported,
        item_rep.combines_imported,
        item_rep.patched_spr_paths,
    );
    if !item_rep.warnings.is_empty() {
        println!(
            "Item warnings ({}): {:?}",
            item_rep.warnings.len(),
            &item_rep.warnings[..item_rep.warnings.len().min(10)]
        );
    }

    // 2. Scan & Import ALL 6 Extended Domains
    println!("Scanning TW 4.55 Extended domains...");
    let ext_scan = scan_extended_donor(&mut ws, donor_dir).expect("scan_extended_donor failed");
    println!(
        "Extended scan: {} total candidates.",
        ext_scan.candidates.len()
    );
    let ext_sels: Vec<ExtendedSelection> = ext_scan
        .candidates
        .iter()
        .map(|c| {
            let name = match c.domain {
                ExtendedDomain::TimerItems | ExtendedDomain::MakeData => c.target_name.clone(),
                _ => translate_zh_to_en(&c.source_name, &tm, &glossary, &c.target_name, 31),
            };
            ExtendedSelection {
                domain: c.domain,
                donor_row: c.donor_row,
                override_code: Some(c.suggested_code.clone()),
                override_name: Some(name),
                donor_server_row: c.auto_donor_row,
            }
        })
        .collect();

    let ext_opts = ExtendedImportOptions {
        merge_resource_edf: true,
        copy_3d_assets: true,
        target_client_root: Some(client_root.to_path_buf()),
    };
    let ext_rep = apply_extended_import(&mut ws, donor_dir, &ext_sels, &ext_opts)
        .expect("apply_extended_import failed");
    println!(
        "Extended applied: {} total (pot={}, bul={}, skl={}, tmr={}, make={}, mob={}) | res={} | 3d={}m+{}t",
        ext_rep.imported_count,
        ext_rep.potion_effects_imported,
        ext_rep.bullet_effects_imported,
        ext_rep.skills_imported,
        ext_rep.timers_imported,
        ext_rep.make_data_imported,
        ext_rep.monsters_imported,
        ext_rep.resources_merged,
        ext_rep.mesh_files_copied,
        ext_rep.texture_files_copied,
    );

    // 3. Save all dirty files and print exact saved list
    let saved = ws.save_all().expect("ws.save_all failed");
    println!("Saved {} files:", saved.len());
    for p in &saved {
        println!("  SAVED: {}", p.display());
    }

    // 4. Reload & verify iwswm75, cloaKItem.dat >= 2071 rows, NDItem.edf > 8,000,000 B
    let mut ws2 = ParserWorkspace::new();
    ws2.open_folder(input_root)
        .expect("Failed to re-open Studio 4.15 workspace");

    let cloak_np2 = ws2
        .open_file(&input_root.join(r"Server\Script\cloaKItem.dat"))
        .expect("Reload cloaKItem.dat failed");
    let cloak_rows2 = ws2.doc(&cloak_np2).unwrap().tables[0].count();
    assert!(
        cloak_rows2 >= 2071,
        "Post-flight failed: cloaKItem.dat rows={cloak_rows2} < 2071"
    );

    let nd_item_path = input_root.join(r"Client\DataTable\en-ph\NDItem.edf");
    let nd_item_size2 = std::fs::metadata(&nd_item_path)
        .expect("NDItem.edf missing after save")
        .len();
    assert!(
        nd_item_size2 > 8_000_000,
        "Post-flight failed: NDItem.edf size={nd_item_size2} <= 8000000"
    );

    let w_np = ws2
        .open_file(&input_root.join(r"Server\Script\WeaponItem.dat"))
        .expect("Reload WeaponItem.dat failed");
    let w_tbl = &ws2.doc(&w_np).unwrap().tables[0];
    let c_code = w_tbl
        .cols
        .iter()
        .position(|c| c.name.eq_ignore_ascii_case("Code"))
        .unwrap();
    let c_model = w_tbl
        .cols
        .iter()
        .position(|c| c.name.eq_ignore_ascii_case("Model"))
        .unwrap();
    let mut found_iwswm75 = false;
    for r in 0..w_tbl.count() {
        let mut c = String::new();
        w_tbl.cell_text(r, c_code, &mut c);
        if c.trim().eq_ignore_ascii_case("iwswm75") {
            let mut m = String::new();
            w_tbl.cell_text(r, c_model, &mut m);
            let nd_np = ws2.open_file(&nd_item_path).unwrap();
            let mut nm = String::new();
            ws2.doc(&nd_np).unwrap().tables[6].cell_text(r, 0, &mut nm);
            assert_eq!(
                nm.trim(),
                "Infernal Dragon Beam Sword [Rare M]",
                "Unexpected iwswm75 name: {nm:?}"
            );
            println!("VERIFIED iwswm75 at row {r}: model={m}, name={nm:?}");
            found_iwswm75 = true;
            break;
        }
    }
    assert!(found_iwswm75, "Post-flight failed: iwswm75 not found in WeaponItem.dat");
    println!(
        "Post-flight OK: cloaKItem.dat={cloak_rows2} rows, NDItem.edf={nd_item_size2}B"
    );
}
