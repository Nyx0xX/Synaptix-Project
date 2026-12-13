use std::path::Path;

use synaptix_parser::doc::Document;
use synaptix_parser::schema::Registry;

fn find_col(t: &synaptix_parser::doc::Table, name: &str) -> Option<usize> {
    t.cols.iter().position(|c| c.name.eq_ignore_ascii_case(name))
}

fn read_cell(t: &synaptix_parser::doc::Table, r: usize, col: usize) -> String {
    let mut s = String::new();
    t.cell_text(r, col, &mut s);
    s.trim().to_string()
}

fn main() {
    let args: Vec<String> = std::env::args().collect();
    let res_path = args
        .get(1)
        .map(String::as_str)
        .unwrap_or(r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Client\DataTable\Resource.edf");
    let path = Path::new(res_path);

    let (reg, errs) = Registry::load_embedded();
    assert!(errs.is_empty(), "Schema load errors: {errs:?}");

    let mut doc = Document::open(path, &reg).expect("Failed to open Resource.edf");
    println!("Opened Resource.edf: {} tables", doc.tables.len());

    let mut shield_fixed = 0usize;
    let mut modelitem_fixed = 0usize;
    let mut npc_bone_fixed = 0usize;

    // T16 Item Meshes
    if let Some(t16) = doc.tables.get(16) {
        let c_path = find_col(t16, "PathName").expect("T16 PathName");
        let c_tex = find_col(t16, "TexturePath").expect("T16 TexturePath");
        let rows = t16.count();
        let mut updates: Vec<(usize, usize, &'static str)> = Vec::new();
        for r in 0..rows {
            let p = read_cell(t16, r, c_path);
            let tp = read_cell(t16, r, c_tex);
            let p_lo = p.to_ascii_lowercase();
            let tp_lo = tp.to_ascii_lowercase();
            if p_lo.starts_with(r".\item\shield\mesh - ") {
                updates.push((r, c_path, r".\ITEM\SHIELD\MESH\"));
                shield_fixed += 1;
            } else if p_lo == r".\item\modelitem\" {
                updates.push((r, c_path, r".\ITEM\MODELITEM\MESH\"));
                modelitem_fixed += 1;
            }
            if tp_lo.starts_with(r".\item\shield\tex - ") {
                updates.push((r, c_tex, r".\ITEM\SHIELD\TEX\"));
            } else if tp_lo == r".\item\modelitem\" {
                updates.push((r, c_tex, r".\ITEM\MODELITEM\TEX\"));
            }
        }
        for (r, c, val) in updates {
            doc.set_cell(16, r, c, val).expect("set_cell T16");
        }
    }

    // T12 NPC Bones: row with .\CHARACTER\NPC\MESH\ -> .\CHARACTER\NPC\BONE\ if file is in Bone\
    if let Some(t12) = doc.tables.get(12) {
        let c_path = find_col(t12, "PathName").expect("T12 PathName");
        let c_file = find_col(t12, "FileName").expect("T12 FileName");
        let rows = t12.count();
        let mut updates: Vec<(usize, usize, &'static str)> = Vec::new();
        for r in 0..rows {
            let p = read_cell(t12, r, c_path);
            let f = read_cell(t12, r, c_file);
            if p.eq_ignore_ascii_case(r".\CHARACTER\NPC\MESH\")
                && f.to_ascii_lowercase().ends_with(".bn")
            {
                updates.push((r, c_path, r".\CHARACTER\NPC\BONE\"));
                npc_bone_fixed += 1;
            }
        }
        for (r, c, val) in updates {
            doc.set_cell(12, r, c, val).expect("set_cell T12");
        }
    }

    doc.save(None, false).expect("Failed to save Resource.edf");
    println!(
        "Saved Resource.edf: shield_fixed={shield_fixed}, modelitem_fixed={modelitem_fixed}, npc_bone_fixed={npc_bone_fixed}"
    );

    // Re-open and verify
    let verify = Document::open(path, &reg).expect("Failed to re-open Resource.edf");
    assert_eq!(verify.tables.len(), doc.tables.len());
    println!("Verified Resource.edf re-opens cleanly ({} tables).", verify.tables.len());
}
