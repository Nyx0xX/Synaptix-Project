use std::collections::HashSet;
use std::path::Path;

use synaptix_parser::doc::{Document, Table};
use synaptix_parser::extended_importer::{
    decode_store_item_hex, load_valid_lend_server_item_codes, load_valid_server_item_codes,
};
use synaptix_parser::schema::Registry;

const STUDIO_CLI: &str =
    r"D:\Coding Zone\Synaptix_Project\Synaptix Studio\dist\Synaptix Studio\4.15\Parser\input\Client\DataTable";
const STUDIO_OUT_CLI: &str =
    r"D:\Coding Zone\Synaptix_Project\Synaptix Studio\dist\Synaptix Studio\4.15\Parser\output\Client\DataTable";
const AOP_CLI: &str = r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Client\DataTable";
const STUDIO_SRV: &str =
    r"D:\Coding Zone\Synaptix_Project\Synaptix Studio\dist\Synaptix Studio\4.15\Parser\input\Server\Script";
const STUDIO_OUT_SRV: &str =
    r"D:\Coding Zone\Synaptix_Project\Synaptix Studio\dist\Synaptix Studio\4.15\Parser\output\Server\Script";
const ZONE_SRV: &str =
    r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Server\Zoneserver\RF_Bin\script";
const CSP_SRV: &str = r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Server\CSP\RF_Bin\script";

fn find_col(t: &Table, name: &str) -> Option<usize> {
    t.cols.iter().position(|c| c.name.eq_ignore_ascii_case(name))
}

fn read_cell(t: &Table, r: usize, col: usize) -> String {
    let mut s = String::new();
    t.cell_text(r, col, &mut s);
    s.trim().to_string()
}

fn hex_to_code(raw: &str, width5: bool) -> Option<String> {
    let t = raw.trim();
    if t.len() == 8 && t.bytes().all(|b| b.is_ascii_hexdigit()) {
        let v = u32::from_str_radix(t, 16).ok()?;
        if width5 {
            Some(format!("{:05X}", v & 0xF_FFFF))
        } else {
            Some(format!("{v:X}"))
        }
    } else {
        None
    }
}

fn fix_pair_codes(
    reg: &Registry,
    srv_dir: &Path,
    stem: &str,
    start_row: usize,
    width5: bool,
) -> usize {
    let dat_p = srv_dir.join(format!("{stem}.dat"));
    let str_p = srv_dir.join(format!("{stem}_str.dat"));
    let mut dat = Document::open(&dat_p, reg).expect("open dat");
    let mut str_doc = Document::open(&str_p, reg).ok();

    let c_code = find_col(&dat.tables[0], "Code").expect("Code col");
    let mut used = HashSet::new();
    for r in 0..start_row.min(dat.tables[0].count()) {
        used.insert(read_cell(&dat.tables[0], r, c_code).to_ascii_uppercase());
    }

    let mut fixed = 0usize;
    let cnt = dat.tables[0].count();
    let s_code = str_doc.as_ref().and_then(|d| find_col(&d.tables[0], "Code"));

    for r in start_row..cnt {
        let cur = read_cell(&dat.tables[0], r, c_code);
        let mut target = hex_to_code(&cur, width5).unwrap_or_else(|| cur.to_ascii_uppercase());
        if !used.insert(target.clone()) {
            // Resolve any rare collision deterministically while keeping exact length
            for n in 0..0xFFFFu32 {
                let cand = if width5 {
                    format!("F{n:04X}")
                } else {
                    format!("{:X}", 0x900 + n)
                };
                if used.insert(cand.clone()) {
                    target = cand;
                    break;
                }
            }
        }
        if target != cur {
            dat.set_cell(0, r, c_code, &target).expect("set dat code");
            if let (Some(sd), Some(sc)) = (str_doc.as_mut(), s_code) {
                if r < sd.tables[0].count() {
                    let _ = sd.set_cell(0, r, sc, &target);
                }
            }
            fixed += 1;
        }
    }
    dat.save(None, false).expect("save dat");
    if let Some(mut sd) = str_doc {
        sd.save(None, false).expect("save str_dat");
    }
    fixed
}

fn main() {
    let (reg, errs) = Registry::load_embedded();
    assert!(errs.is_empty(), "Schema errors: {errs:?}");
    let srv_dir = Path::new(STUDIO_SRV);

    // 1. ResourceItem.dat: enforce AncStdPrice == ExStdPrice == MecaStdPrice
    {
        let p = srv_dir.join("ResourceItem.dat");
        let mut doc = Document::open(&p, &reg).expect("open ResourceItem.dat");
        let c_anc = find_col(&doc.tables[0], "AncStdPrice").unwrap();
        let c_ex = find_col(&doc.tables[0], "ExStdPrice").unwrap();
        let c_mec = find_col(&doc.tables[0], "MecaStdPrice").unwrap();
        let mut res_fixed = 0usize;
        for r in 628..doc.tables[0].count() {
            let anc_raw = read_cell(&doc.tables[0], r, c_anc);
            let price = match anc_raw.parse::<i32>() {
                Ok(v) if v > 0 => v.to_string(),
                _ => "1".to_string(),
            };
            doc.set_cell(0, r, c_anc, &price).unwrap();
            doc.set_cell(0, r, c_ex, &price).unwrap();
            doc.set_cell(0, r, c_mec, &price).unwrap();
            res_fixed += 1;
        }
        doc.save(None, false).unwrap();
        println!("ResourceItem.dat fixed: {res_fixed} rows");
    }

    // 2. Extended code formats
    println!("MonsterCharacter fixed: {}", fix_pair_codes(&reg, srv_dir, "MonsterCharacter", 1722, true));
    println!("Skill fixed           : {}", fix_pair_codes(&reg, srv_dir, "Skill", 77, true));
    println!("PotionItemEffect fixed: {}", fix_pair_codes(&reg, srv_dir, "PotionItemEffect", 603, false));
    println!("BulletItemEffect fixed: {}", fix_pair_codes(&reg, srv_dir, "BulletItemEffect", 39, false));

    // 3. TimerItem.dat: decode 8-byte store hex -> 7-char lend item code (IsTime != 0), drop unresolvable/dups, normalize Code
    let valid_by_tbl = load_valid_server_item_codes(srv_dir, &reg);
    let all_valid_codes: HashSet<String> = valid_by_tbl
        .values()
        .flat_map(|s| s.iter().cloned())
        .collect();
    let lend_by_tbl = load_valid_lend_server_item_codes(srv_dir, &reg);
    let all_lend_codes: HashSet<String> = lend_by_tbl
        .values()
        .flat_map(|s| s.iter().cloned())
        .collect();
    println!(
        "Loaded {} valid server item codes ({} lend items with IsTime != 0).",
        all_valid_codes.len(),
        all_lend_codes.len()
    );

    {
        let p = srv_dir.join("TimerItem.dat");
        let mut doc = Document::open(&p, &reg).expect("open TimerItem.dat");
        let c_code = find_col(&doc.tables[0], "Code").unwrap();
        let c_item = find_col(&doc.tables[0], "Item").unwrap();
        let mut used_codes = HashSet::new();
        let mut seen_items = HashSet::new();
        let orig_cnt = doc.tables[0].count();

        for r in 0..733.min(orig_cnt) {
            let c = read_cell(&doc.tables[0], r, c_code).to_ascii_lowercase();
            let it = read_cell(&doc.tables[0], r, c_item).to_ascii_lowercase();
            if !c.is_empty() && !c.starts_with('#') && c.len() <= 7 {
                used_codes.insert(c);
            }
            if !it.is_empty() {
                seen_items.insert(it);
            }
        }

        let mut rows_to_delete = Vec::new();
        let mut decoded_cnt = 0usize;
        for r in 733..orig_cnt {
            let cur_code = read_cell(&doc.tables[0], r, c_code);
            let cur_item = read_cell(&doc.tables[0], r, c_item);
            let cur_item_low = cur_item.to_ascii_lowercase();

            let resolved = if cur_item_low.len() <= 7 && all_lend_codes.contains(&cur_item_low) {
                Some(cur_item_low.clone())
            } else if cur_item_low.len() == 16 {
                decode_store_item_hex(&cur_item, Some(&lend_by_tbl))
            } else {
                None
            };

            let Some(item_code) = resolved else {
                rows_to_delete.push(r);
                continue;
            };
            if !seen_items.insert(item_code.clone()) {
                rows_to_delete.push(r);
                continue;
            }
            if item_code != cur_item_low {
                doc.set_cell(0, r, c_item, &item_code).unwrap();
                decoded_cnt += 1;
            }
            let cur_code_low = cur_code.to_ascii_lowercase();
            if !cur_code_low.starts_with("ti") || cur_code.starts_with('#') || cur_code.len() > 7 {
                for n in r..30000 {
                    let cand = format!("tix{n:04}");
                    if used_codes.insert(cand.clone()) {
                        doc.set_cell(0, r, c_code, &cand).unwrap();
                        break;
                    }
                }
            } else {
                used_codes.insert(cur_code_low);
            }
        }

        for &r in rows_to_delete.iter().rev() {
            doc.delete_rows(0, r, 1).unwrap();
        }
        let new_cnt = doc.tables[0].count();
        doc.save(None, false).unwrap();
        println!(
            "TimerItem.dat repaired: {orig_cnt} -> {new_cnt} (decoded {decoded_cnt}, deleted {})",
            rows_to_delete.len()
        );
    }

    // 4. Trim SkillForce.edf & en-ph/NDSkillForce.edf T1 back to 77 rows
    let cli_dir = Path::new(STUDIO_CLI);
    for rel in ["SkillForce.edf", r"en-ph\NDSkillForce.edf"] {
        let p = cli_dir.join(rel);
        let mut doc = Document::open(&p, &reg).expect("open SkillForce/ND");
        let cur = doc.tables[1].count();
        if cur > 77 {
            doc.delete_rows(1, 77, cur - 77).unwrap();
            doc.save(None, false).unwrap();
            println!("{rel} T1 trimmed: {cur} -> 77");
        }
        for dst in [STUDIO_OUT_CLI, AOP_CLI] {
            std::fs::copy(&p, Path::new(dst).join(rel)).unwrap();
        }
    }

    // 5. Normalize PotionItem.dat (603..) & BulletItem.dat (485..) EffCode
    for (fname, start_r) in [("PotionItem.dat", 603usize), ("BulletItem.dat", 485usize)] {
        let p = srv_dir.join(fname);
        let mut doc = Document::open(&p, &reg).expect("open Potion/Bullet");
        let c_eff = find_col(&doc.tables[0], "EffCode")
            .or_else(|| find_col(&doc.tables[0], "EffectIndex"))
            .unwrap();
        let mut eff_fixed = 0usize;
        for r in start_r..doc.tables[0].count() {
            let cur = read_cell(&doc.tables[0], r, c_eff);
            let trimmed = cur.trim();
            let next = if trimmed.eq_ignore_ascii_case("ffffffff") {
                Some("-1".to_string())
            } else if trimmed.len() == 8 && trimmed.bytes().all(|b| b.is_ascii_hexdigit()) {
                u32::from_str_radix(trimmed, 16)
                    .ok()
                    .map(|v| format!("{v:X}"))
            } else {
                None
            };
            if let Some(val) = next {
                if val != trimmed {
                    doc.set_cell(0, r, c_eff, &val).unwrap();
                    eff_fixed += 1;
                }
            }
        }
        doc.save(None, false).unwrap();
        println!("{fname} EffCode fixed: {eff_fixed} rows");
    }

    // 5b. ItemMakeData.dat + Item.edf T44 synchronized cleanup
    {
        let make_p = srv_dir.join("ItemMakeData.dat");
        let mut make_doc = Document::open(&make_p, &reg).expect("open ItemMakeData.dat");
        let item_edf_p = cli_dir.join("Item.edf");
        let mut item_edf = Document::open(&item_edf_p, &reg).expect("open Item.edf");

        let make_cnt = make_doc.tables[0].count();
        let edf_cnt = item_edf.tables[44].count();
        println!("ItemMakeData.dat rows={make_cnt}, Item.edf T44 rows={edf_cnt}");

        let c_code = find_col(&make_doc.tables[0], "Code").unwrap();
        let c_out1 = find_col(&make_doc.tables[0], "ItemOut1").unwrap();
        let mat_cols: Vec<usize> = (1..=5)
            .filter_map(|i| find_col(&make_doc.tables[0], &format!("Mat{i}")))
            .collect();
        let c_edf_code = find_col(&item_edf.tables[44], "Code").unwrap();

        let mut bad_rows = Vec::new();
        for r in 1220..make_cnt {
            let out1 = read_cell(&make_doc.tables[0], r, c_out1).to_ascii_lowercase();
            let out_bad = !out1.is_empty() && out1 != "0" && !all_valid_codes.contains(&out1);
            let mat_bad = mat_cols.iter().any(|&mc| {
                let mv = read_cell(&make_doc.tables[0], r, mc).to_ascii_lowercase();
                !mv.is_empty() && mv != "0" && !all_valid_codes.contains(&mv)
            });
            if out_bad || mat_bad {
                bad_rows.push(r);
            }
        }

        let matched_codes = if make_cnt == edf_cnt {
            (0..make_cnt)
                .filter(|&r| {
                    read_cell(&make_doc.tables[0], r, c_code)
                        .eq_ignore_ascii_case(&read_cell(&item_edf.tables[44], r, c_edf_code))
                })
                .count()
        } else {
            0
        };
        let sync_edf = make_cnt == edf_cnt && matched_codes * 100 >= make_cnt.max(1) * 95;
        assert!(
            sync_edf || bad_rows.is_empty(),
            "ItemMakeData.dat ({make_cnt}) and Item.edf T44 ({edf_cnt}) are not aligned! matched={matched_codes}/{make_cnt}"
        );

        for &r in bad_rows.iter().rev() {
            make_doc.delete_rows(0, r, 1).unwrap();
            if sync_edf {
                item_edf.delete_rows(44, r, 1).unwrap();
            }
        }
        let new_make_cnt = make_doc.tables[0].count();
        if let Some(c_idx) = find_col(&make_doc.tables[0], "Index") {
            for r in 0..new_make_cnt {
                make_doc.set_cell(0, r, c_idx, &r.to_string()).unwrap();
            }
        }
        if sync_edf {
            if let Some(c_edf_idx) = find_col(&item_edf.tables[44], "Index") {
                for r in 0..item_edf.tables[44].count() {
                    let _ = item_edf.set_cell(44, r, c_edf_idx, &r.to_string());
                }
            }
            item_edf.save(None, false).unwrap();
            for dst in [STUDIO_OUT_CLI, AOP_CLI] {
                std::fs::copy(&item_edf_p, Path::new(dst).join("Item.edf")).unwrap();
            }
        }
        make_doc.save(None, false).unwrap();
        println!(
            "ItemMakeData.dat cleaned: {make_cnt} -> {new_make_cnt} (deleted {}, sync_edf={sync_edf})",
            bad_rows.len()
        );
    }

    // 6. Deploy all 13 repaired server files to Studio output, ZoneServer, and CSP
    let files = [
        "ResourceItem.dat",
        "MonsterCharacter.dat",
        "MonsterCharacter_str.dat",
        "Skill.dat",
        "Skill_str.dat",
        "PotionItemEffect.dat",
        "PotionItemEffect_str.dat",
        "BulletItemEffect.dat",
        "BulletItemEffect_str.dat",
        "TimerItem.dat",
        "ItemMakeData.dat",
        "PotionItem.dat",
        "BulletItem.dat",
    ];
    for dst_root in [STUDIO_OUT_SRV, ZONE_SRV, CSP_SRV] {
        for f in &files {
            std::fs::copy(srv_dir.join(f), Path::new(dst_root).join(f))
                .unwrap_or_else(|e| panic!("copy {f} to {dst_root}: {e}"));
        }
    }
    println!("Deployed all 12 repaired server files + SkillForce/NDSkillForce.");
}
