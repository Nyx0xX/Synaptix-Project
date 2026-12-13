use std::collections::HashSet;
use std::path::Path;

use synaptix_parser::doc::{Document, Table};
use synaptix_parser::item_importer::extract_texture_filenames_from_bytes;
use synaptix_parser::schema::Registry;

const TW_DT: &str = r"D:\Games\RF Online TW 455\CCRPLAY\RFOnline\DataTable";
const LIVE_RES: &str = r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Client\DataTable\Resource.edf";
const STUDIO_IN_RES: &str =
    r"D:\Coding Zone\Synaptix_Project\SynaptixStudio\dist\Synaptix Studio\4.15\Parser\input\Client\DataTable\Resource.edf";
const STUDIO_OUT_RES: &str =
    r"D:\Coding Zone\Synaptix_Project\SynaptixStudio\dist\Synaptix Studio\4.15\Parser\output\Client\DataTable\Resource.edf";
const TW_CLI: &str = r"D:\Games\RF Online TW 455\CCRPLAY\RFOnline";
const LIVE_CLI: &str = r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Client";

fn find_col(t: &Table, name: &str) -> Option<usize> {
    t.cols.iter().position(|c| c.name.eq_ignore_ascii_case(name))
}

fn read_cell(t: &Table, r: usize, col: usize) -> String {
    let mut s = String::new();
    t.cell_text(r, col, &mut s);
    s.trim().to_string()
}

fn copy_if_missing(rel: &str, copied: &mut usize) {
    let tw_p = Path::new(TW_CLI).join(rel);
    let lv_p = Path::new(LIVE_CLI).join(rel);
    if tw_p.exists() && !lv_p.exists() {
        if let Some(parent) = lv_p.parent() {
            let _ = std::fs::create_dir_all(parent);
        }
        std::fs::copy(&tw_p, &lv_p).unwrap_or_else(|e| panic!("copy {rel}: {e}"));
        *copied += 1;
    }
}

fn main() {
    let (reg, errs) = Registry::load_embedded();
    assert!(errs.is_empty(), "Schema errors: {errs:?}");

    let tw_res = Document::open(&Path::new(TW_DT).join("Resource.edf"), &reg).expect("TW Res");
    let mut live_res = Document::open(Path::new(LIVE_RES), &reg).expect("Live Res");

    let mut total_rows_added = 0usize;
    let mut primary_copied = 0usize;
    let mut tex_copied = 0usize;

    for ti in [1usize, 2, 16, 17] {
        let tt = &tw_res.tables[ti];
        let lt = &live_res.tables[ti];
        assert_eq!(
            tt.row_size, lt.row_size,
            "Row byte mismatch on Resource.edf T{ti}"
        );

        let c_path = find_col(tt, "PathName");
        let c_file = find_col(tt, "FileName");
        let c_tex = find_col(tt, "TexturePath");

        let mut live_ids = HashSet::new();
        for r in 0..lt.count() {
            live_ids.insert(read_cell(lt, r, 0).to_ascii_lowercase());
        }

        let mut added_here = 0usize;
        for r in 0..tt.count() {
            let id = read_cell(tt, r, 0).to_ascii_lowercase();
            if !id.is_empty() && !live_ids.contains(&id) {
                live_res
                    .append_raw_row(ti, tt.row(r).to_vec())
                    .expect("append_raw_row");
                live_ids.insert(id);
                added_here += 1;
            }

            let p = c_path.map(|c| read_cell(tt, r, c)).unwrap_or_default();
            let f = c_file.map(|c| read_cell(tt, r, c)).unwrap_or_default();
            let tp = c_tex.map(|c| read_cell(tt, r, c)).unwrap_or_default();

            if !f.is_empty() && f != "0" {
                let rel = format!(
                    "{}{}",
                    p.trim_start_matches(r".\").trim_start_matches("./"),
                    f
                );
                copy_if_missing(&rel, &mut primary_copied);

                let tw_p = Path::new(TW_CLI).join(&rel);
                if tw_p.exists() && (ti == 1 || ti == 16) {
                    if let Ok(bytes) = std::fs::read(&tw_p) {
                        for tex in extract_texture_filenames_from_bytes(&bytes) {
                            let rel_tex = format!(
                                "{}{}",
                                tp.trim_start_matches(r".\").trim_start_matches("./"),
                                tex
                            );
                            copy_if_missing(&rel_tex, &mut tex_copied);
                        }
                    }
                }
            }
        }
        total_rows_added += added_here;
        println!(
            "Res T{:02} ({}): added {added_here} rows (now {})",
            ti,
            tt.name,
            live_res.tables[ti].count()
        );
    }

    live_res
        .save(Some(Path::new(LIVE_RES)), false)
        .expect("save LIVE_RES");
    std::fs::copy(LIVE_RES, STUDIO_IN_RES).expect("copy to STUDIO_IN_RES");
    std::fs::copy(LIVE_RES, STUDIO_OUT_RES).expect("copy to STUDIO_OUT_RES");

    let verify = Document::open(Path::new(LIVE_RES), &reg).expect("verify re-open");
    println!(
        "DONE Phase 1 assets: rows_added={total_rows_added}, primary_copied={primary_copied}, tex_copied={tex_copied}, verified_tables={}",
        verify.tables.len()
    );
}
