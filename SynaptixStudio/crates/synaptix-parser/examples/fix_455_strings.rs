use std::collections::HashMap;
use std::path::Path;

use synaptix_parser::codec::Kind;
use synaptix_parser::doc::Document;
use synaptix_parser::schema::Registry;
use synaptix_parser::workspace::ParserWorkspace;

const LIVE_CLIENT_DT: &str = r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Client\DataTable";
const LIVE_ZONE_SCRIPT: &str =
    r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Server\Zoneserver\RF_Bin\script";
const LIVE_CSP_SCRIPT: &str =
    r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Server\CSP\RF_Bin\script";
const STUDIO_INPUT: &str =
    r"D:\Coding Zone\Synaptix_Project\SynaptixStudio\dist\Synaptix Studio\4.15\Parser\input";
const STUDIO_OUTPUT: &str =
    r"D:\Coding Zone\Synaptix_Project\SynaptixStudio\dist\Synaptix Studio\4.15\Parser\output";
const BACKUP_CLIENT_DT: &str = r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\_synaptix_backup_455\20261128_090123\Client\DataTable";
const BACKUP_SRV_SCRIPT: &str = r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\_synaptix_backup_455\20261128_090123\Server_Zoneserver_script";
const TW_455_DT: &str = r"D:\Games\RF Online TW 455\CCRPLAY\RFOnline\DataTable";
const GLOSSARY_JSON: &str =
    r"C:\Users\ASUS\.gemini\antigravity\brain\7370fb8d-d3aa-4634-94ff-49db8092959c\scratch\tw455_glossary.json";

const ITEM_STEMS: &[(usize, &str)] = &[
    (0, "FaceItem"),
    (1, "UpperItem"),
    (2, "LowerItem"),
    (3, "GauntletItem"),
    (4, "ShoeItem"),
    (5, "HelmetItem"),
    (6, "WeaponItem"),
    (7, "shielDItem"),
    (8, "cloaKItem"),
    (9, "rIngItem"),
    (10, "AmuletItem"),
    (11, "BulletItem"),
    (12, "MakeToolItem"),
    (13, "PotionItem"),
    (14, "bagItem"),
    (15, "baTteryItem"),
    (16, "OreItem"),
    (17, "ResourceItem"),
    (18, "forCeItem"),
    (19, "UnitkeyItem"),
    (20, "bootYItem"),
    (21, "MAPItem"),
    (22, "TOWNItem"),
    (23, "BattleDungeonItem"),
    (24, "AnimusItem"),
    (25, "GuardTowerItem"),
    (26, "TrapItem"),
    (27, "SiegeKitItem"),
    (28, "TicketItem"),
    (29, "EventItem"),
    (30, "RecoveryItem"),
    (31, "BoxItem"),
    (32, "FireCracker"),
    (33, "UNmannedminer"),
    (34, "RadarItem"),
    (35, "NPCLinkItem"),
    (36, "CouponItem"),
    (37, "UnitHead"),
    (38, "UnitUpper"),
    (39, "UnitLower"),
    (40, "UnitArms"),
    (41, "UnitShoulder"),
    (42, "UnitBack"),
    (43, "UnitBullet"),
];

fn needs_fix(s: &str) -> bool {
    let t = s.trim();
    t.is_empty()
        || !t.is_ascii()
        || t.contains('?')
        || t.contains("RF455")
        || t.contains("[]")
        || t.contains("()")
}

fn truncate_ascii(s: &str, max_bytes: usize) -> String {
    let clean: String = s.chars().filter(|c| c.is_ascii() && !c.is_control()).collect();
    let trimmed = clean.trim();
    if trimmed.len() <= max_bytes {
        trimmed.to_string()
    } else {
        trimmed[..max_bytes].trim_end().to_string()
    }
}

fn norm_code(s: &str) -> String {
    let t = s.trim().to_ascii_lowercase();
    let stripped = t.trim_start_matches('0');
    if stripped.is_empty() {
        "0".to_string()
    } else {
        stripped.to_string()
    }
}

fn translate_zh(src: &str, glossary: &[(String, String)], max_bytes: usize) -> String {
    let mut s = src.trim().to_string();
    for (zh, en) in glossary {
        if s.contains(zh.as_str()) {
            s = s.replace(zh.as_str(), en.as_str());
        }
    }
    s = s
        .replace('?', "")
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
    truncate_ascii(&collapsed, max_bytes)
}

fn resolve_ci_file(dir: &Path, name: &str) -> Option<std::path::PathBuf> {
    let want = name.to_ascii_lowercase();
    for e in std::fs::read_dir(dir).ok()?.flatten() {
        let p = e.path();
        if p.is_file()
            && p.file_name()
                .and_then(|n| n.to_str())
                .is_some_and(|n| n.to_ascii_lowercase() == want)
        {
            return Some(p);
        }
    }
    None
}

fn main() {
    let g_raw = std::fs::read_to_string(GLOSSARY_JSON).expect("read glossary");
    let glossary: Vec<(String, String)> = serde_json::from_str(&g_raw).expect("parse glossary");
    let (reg, _) = Registry::load_embedded();

    // Explicit overrides for AoP-renamed TownItem scrolls missing by code in TW 4.55
    let explicit_codes: HashMap<&str, &str> = HashMap::from([
        ("iqx0085", "[Quest] Cauldron Volcanic Scroll"),
        ("iqx0086", "[Quest] Beast's Mountain Scroll"),
        ("iqx0087", "[Quest] Outcast's Land Scroll"),
        ("iqx0088", "[Quest] Cartella Lab Scroll"),
        ("iqx0089", "[Quest] Cartella Lab 2F Scroll"),
        ("iqx0090", "[Quest] Broken Novazan Fortress Scroll"),
    ]);

    let bak_item = Document::open(&Path::new(BACKUP_CLIENT_DT).join("Item.edf"), &reg).unwrap();
    let bak_nd = Document::open(
        &Path::new(BACKUP_CLIENT_DT).join("en-ph").join("NDItem.edf"),
        &reg,
    )
    .unwrap();
    let tw_item = Document::open(&Path::new(TW_455_DT).join("Item.edf"), &reg).unwrap();
    let tw_zh_nd = Document::open(
        &Path::new(TW_455_DT).join("zh-tw").join("NDItem.edf"),
        &reg,
    )
    .unwrap();

    let item_path = Path::new(LIVE_CLIENT_DT).join("Item.edf");
    let nd_path = Path::new(LIVE_CLIENT_DT).join("en-ph").join("NDItem.edf");
    let mut live_item = Document::open(&item_path, &reg).unwrap();
    let mut live_nd = Document::open(&nd_path, &reg).unwrap();

    let mut nd_fixed = 0usize;
    let mut item_name_fixed = 0usize;

    for ti in 0..44.min(live_item.tables.len()).min(live_nd.tables.len()) {
        let bak_item_cnt = bak_item.tables.get(ti).map(|t| t.count()).unwrap_or(0);
        let bak_nd_cnt = bak_nd.tables.get(ti).map(|t| t.count()).unwrap_or(0);

        let mut tw_code_map = HashMap::new();
        if let (Some(tw_it), Some(tw_zt)) = (tw_item.tables.get(ti), tw_zh_nd.tables.get(ti)) {
            if let Some(cc) = tw_it.cols.iter().position(|c| c.name.eq_ignore_ascii_case("Code")) {
                for tr in 0..tw_it.count().min(tw_zt.count()) {
                    let mut c = String::new();
                    let mut z = String::new();
                    tw_it.cell_text(tr, cc, &mut c);
                    tw_zt.cell_text(tr, 0, &mut z);
                    tw_code_map.insert(c.trim().to_ascii_lowercase(), z.trim().to_string());
                }
            }
        }

        let nd_cnt = live_nd.tables[ti].count();
        let item_cnt = live_item.tables[ti].count();
        let code_col = live_item.tables[ti]
            .cols
            .iter()
            .position(|c| c.name.eq_ignore_ascii_case("Code"));
        let name_col = live_item.tables[ti].cols.iter().position(|c| c.name == "Name");

        // 1. Fix en-ph\NDItem.edf on r >= bak_nd_cnt
        for r in bak_nd_cnt..nd_cnt {
            let mut cur = String::new();
            live_nd.tables[ti].cell_text(r, 0, &mut cur);
            if !needs_fix(&cur) {
                continue;
            }
            let mut code = String::new();
            if let Some(cc) = code_col {
                if r < item_cnt {
                    live_item.tables[ti].cell_text(r, cc, &mut code);
                }
            }
            let ck = code.trim().to_ascii_lowercase();
            let new_name = if let Some(&ov) = explicit_codes.get(ck.as_str()) {
                ov.to_string()
            } else if let Some(zh) = tw_code_map.get(&ck) {
                let tr = translate_zh(zh, &glossary, 63);
                assert!(!needs_fix(&tr) && !tr.is_empty(), "Failed to translate {ck}: {zh:?} -> {tr:?}");
                tr
            } else {
                panic!("Missing TW code for T{ti} r={r} code={ck} cur={cur:?}");
            };
            live_nd.set_cell(ti, r, 0, &new_name).unwrap();
            nd_fixed += 1;
        }

        // 2. Populate Item.edf inline Name on r >= bak_item_cnt
        if let Some(nc) = name_col {
            for r in bak_item_cnt..item_cnt {
                let mut cur_name = String::new();
                live_item.tables[ti].cell_text(r, nc, &mut cur_name);
                if cur_name.trim().is_empty() || needs_fix(&cur_name) {
                    let mut nd_name = String::new();
                    if r < nd_cnt {
                        live_nd.tables[ti].cell_text(r, 0, &mut nd_name);
                    }
                    let inline = truncate_ascii(&nd_name, 63);
                    assert!(!inline.is_empty(), "Empty ND name for T{ti} r={r}");
                    live_item.set_cell(ti, r, nc, &inline).unwrap();
                    item_name_fixed += 1;
                }
            }
        }
    }

    live_nd.save(Some(&nd_path), false).expect("save NDItem.edf");
    live_item.save(Some(&item_path), false).expect("save Item.edf");
    println!("Fixed NDItem.edf: {nd_fixed} rows; Item.edf inline Name: {item_name_fixed} rows.");

    // 3. Fix all *_str.dat in ZoneServer\RF_Bin\script
    let mut ws = ParserWorkspace::new();
    let zone_dir = Path::new(LIVE_ZONE_SCRIPT);
    let bak_srv = Path::new(BACKUP_SRV_SCRIPT);
    let mut str_rows_fixed = 0usize;
    let mut str_files_touched = 0usize;

    for &(ti, stem) in ITEM_STEMS {
        let Some(str_p) = resolve_ci_file(zone_dir, &format!("{stem}_str.dat")) else {
            continue;
        };
        let bak_cnt = resolve_ci_file(bak_srv, &format!("{stem}_str.dat"))
            .and_then(|vp| Document::open(&vp, &reg).ok())
            .and_then(|d| d.tables.first().map(|t| t.count()))
            .unwrap_or(0);

        let mut code_to_name = HashMap::new();
        let ct = &live_item.tables[ti];
        let nt = &live_nd.tables[ti];
        if let Some(cc) = ct.cols.iter().position(|c| c.name.eq_ignore_ascii_case("Code")) {
            for r in 0..ct.count().min(nt.count()) {
                let mut c = String::new();
                let mut n = String::new();
                ct.cell_text(r, cc, &mut c);
                nt.cell_text(r, 0, &mut n);
                let ck = c.trim().to_ascii_lowercase();
                let nv = n.trim().to_string();
                if !ck.is_empty() && !nv.is_empty() {
                    code_to_name.insert(ck, nv);
                }
            }
        }

        let np = ws.open_file(&str_p).unwrap();
        let doc = ws.docs.get_mut(&np).unwrap();
        let cnt = doc.tables[0].count();
        if cnt <= bak_cnt {
            continue;
        }
        let code_col = doc.tables[0]
            .cols
            .iter()
            .position(|c| c.name.eq_ignore_ascii_case("Code"));
        let text_cols: Vec<usize> = doc.tables[0]
            .cols
            .iter()
            .enumerate()
            .filter(|&(ci, col)| Some(ci) != code_col && matches!(col.ty.kind, Kind::Str | Kind::Text))
            .map(|(ci, _)| ci)
            .collect();

        let mut file_fixed = 0usize;
        for r in bak_cnt..cnt {
            let mut code = String::new();
            if let Some(cc) = code_col {
                doc.tables[0].cell_text(r, cc, &mut code);
            }
            let Some(target_name) = code_to_name.get(&code.trim().to_ascii_lowercase()) else {
                continue;
            };
            let mut row_needs = false;
            for &ci in &text_cols {
                let mut cur = String::new();
                doc.tables[0].cell_text(r, ci, &mut cur);
                if needs_fix(&cur) || cur.trim() != target_name {
                    row_needs = true;
                    break;
                }
            }
            if row_needs {
                for &ci in &text_cols {
                    let _ = doc.set_cell(0, r, ci, target_name);
                }
                file_fixed += 1;
            }
        }
        if file_fixed > 0 {
            str_rows_fixed += file_fixed;
            str_files_touched += 1;
        }
    }

    // MonsterCharacter_str.dat
    {
        let tw_ch = Document::open(&Path::new(TW_455_DT).join("Character.edf"), &reg).unwrap();
        let tw_zh_ch = Document::open(&Path::new(TW_455_DT).join("zh-tw").join("NDCharacter.edf"), &reg).unwrap();
        let mut mob_map = HashMap::new();
        for tr in 0..tw_ch.tables[2].count().min(tw_zh_ch.tables[2].count()) {
            let mut c = String::new();
            let mut z = String::new();
            tw_ch.tables[2].cell_text(tr, 0, &mut c);
            tw_zh_ch.tables[2].cell_text(tr, 0, &mut z);
            mob_map.insert(norm_code(&c), z.trim().to_string());
        }
        let str_p = resolve_ci_file(zone_dir, "MonsterCharacter_str.dat").unwrap();
        let bak_cnt = Document::open(&bak_srv.join("MonsterCharacter_str.dat"), &reg)
            .unwrap()
            .tables[0]
            .count();
        let np = ws.open_file(&str_p).unwrap();
        let doc = ws.docs.get_mut(&np).unwrap();
        let text_cols: Vec<usize> = doc.tables[0]
            .cols
            .iter()
            .enumerate()
            .filter(|&(ci, col)| ci != 0 && matches!(col.ty.kind, Kind::Str | Kind::Text))
            .map(|(ci, _)| ci)
            .collect();
        let mut file_fixed = 0usize;
        for r in bak_cnt..doc.tables[0].count() {
            let mut code = String::new();
            doc.tables[0].cell_text(r, 0, &mut code);
            let mut row_needs = false;
            for &ci in &text_cols {
                let mut cur = String::new();
                doc.tables[0].cell_text(r, ci, &mut cur);
                if needs_fix(&cur) {
                    row_needs = true;
                    break;
                }
            }
            if row_needs {
                let zh = mob_map.get(&norm_code(&code)).expect("missing TW mob code");
                let tr = translate_zh(zh, &glossary, 63);
                assert!(!needs_fix(&tr) && !tr.is_empty(), "Failed mob {code}: {zh:?} -> {tr:?}");
                for &ci in &text_cols {
                    let _ = doc.set_cell(0, r, ci, &tr);
                }
                file_fixed += 1;
            }
        }
        if file_fixed > 0 {
            str_rows_fixed += file_fixed;
            str_files_touched += 1;
        }
    }

    // PotionItemEffect_str.dat
    {
        let mut pot_item_names = HashMap::new();
        let pt = &live_item.tables[13];
        let pnt = &live_nd.tables[13];
        if let Some(cc) = pt.cols.iter().position(|c| c.name.eq_ignore_ascii_case("Code")) {
            for r in 0..pt.count().min(pnt.count()) {
                let mut c = String::new();
                let mut n = String::new();
                pt.cell_text(r, cc, &mut c);
                pnt.cell_text(r, 0, &mut n);
                pot_item_names.insert(c.trim().to_ascii_lowercase(), n.trim().to_string());
            }
        }
        let tw_sf = Document::open(&Path::new(TW_455_DT).join("SkillForce.edf"), &reg).unwrap();
        let tw_zh_sf = Document::open(&Path::new(TW_455_DT).join("zh-tw").join("NDSkillForce.edf"), &reg).unwrap();
        let mut pot_map = HashMap::new();
        for tr in 0..tw_sf.tables[4].count().min(tw_zh_sf.tables[4].count()) {
            let mut c = String::new();
            let mut z = String::new();
            tw_sf.tables[4].cell_text(tr, 0, &mut c);
            tw_zh_sf.tables[4].cell_text(tr, 0, &mut z);
            pot_map.insert(norm_code(&c), z.trim().to_string());
        }
        let str_p = resolve_ci_file(zone_dir, "PotionItemEffect_str.dat").unwrap();
        let bak_cnt = Document::open(&bak_srv.join("PotionItemEffect_str.dat"), &reg)
            .unwrap()
            .tables[0]
            .count();
        let np = ws.open_file(&str_p).unwrap();
        let doc = ws.docs.get_mut(&np).unwrap();
        let text_cols: Vec<usize> = doc.tables[0]
            .cols
            .iter()
            .enumerate()
            .filter(|&(ci, col)| ci != 0 && matches!(col.ty.kind, Kind::Str | Kind::Text))
            .map(|(ci, _)| ci)
            .collect();
        let mut file_fixed = 0usize;
        for r in bak_cnt..doc.tables[0].count() {
            let mut code = String::new();
            doc.tables[0].cell_text(r, 0, &mut code);
            let mut row_needs = false;
            let mut sample_cur = String::new();
            for &ci in &text_cols {
                let mut cur = String::new();
                doc.tables[0].cell_text(r, ci, &mut cur);
                if needs_fix(&cur) {
                    row_needs = true;
                    sample_cur = cur;
                    break;
                }
            }
            if row_needs {
                let ck = code.trim().to_ascii_lowercase();
                let tr = if let Some(zh) = pot_map.get(&norm_code(&code)) {
                    translate_zh(zh, &glossary, 63)
                } else if let Some(en) = pot_item_names.get(&ck) {
                    truncate_ascii(en, 63)
                } else {
                    let cleaned = sample_cur.replace("[]", "").replace("()", "").replace('?', "");
                    truncate_ascii(&cleaned.split_whitespace().collect::<Vec<_>>().join(" "), 63)
                };
                assert!(!needs_fix(&tr) && !tr.is_empty(), "Failed pot {code}: {tr:?}");
                for &ci in &text_cols {
                    let _ = doc.set_cell(0, r, ci, &tr);
                }
                file_fixed += 1;
            }
        }
        if file_fixed > 0 {
            str_rows_fixed += file_fixed;
            str_files_touched += 1;
        }
    }

    let saved = ws.save_all().expect("save *_str.dat");
    println!(
        "Fixed *_str.dat: {str_rows_fixed} rows across {str_files_touched} files (saved {} files).",
        saved.len()
    );

    // 4. Deploy identically to CSP, Studio input, Studio output
    for dst_dt in [
        Path::new(STUDIO_INPUT).join("Client").join("DataTable"),
        Path::new(STUDIO_OUTPUT).join("Client").join("DataTable"),
    ] {
        std::fs::copy(&item_path, dst_dt.join("Item.edf")).expect("copy Item.edf");
        std::fs::copy(&nd_path, dst_dt.join("en-ph").join("NDItem.edf")).expect("copy NDItem.edf");
    }

    for dst_srv in [
        Path::new(LIVE_CSP_SCRIPT).to_path_buf(),
        Path::new(STUDIO_INPUT).join("Server").join("Script"),
        Path::new(STUDIO_OUTPUT).join("Server").join("Script"),
    ] {
        for e in std::fs::read_dir(zone_dir).unwrap().flatten() {
            let p = e.path();
            if p.is_file()
                && p.file_name()
                    .and_then(|n| n.to_str())
                    .is_some_and(|n| n.to_ascii_lowercase().ends_with("_str.dat"))
            {
                let fname = p.file_name().unwrap();
                std::fs::copy(&p, dst_srv.join(fname)).expect("copy *_str.dat");
            }
        }
    }
    println!("Deployed Item.edf, en-ph\\NDItem.edf, and *_str.dat to all target trees.");
}
