//! Cross-version extended importer: scans and migrates 6 extended RF 4.55
//! domains (PotionEffects, BulletEffects, Skills, TimerItems, MakeData, Monsters)
//! from a donor `DataTable` directory into an open AoP 4.15 `ParserWorkspace`.

use std::collections::{HashMap, HashSet};
use std::path::{Path, PathBuf};

use crate::doc::{Document, Table};
use crate::item_importer::{
    extract_texture_filenames_from_bytes, normalize_rf_rel_path, resolve_client_root,
};
use crate::workspace::ParserWorkspace;

#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash, PartialOrd, Ord)]
pub enum ExtendedDomain {
    PotionEffects,
    BulletEffects,
    Skills,
    TimerItems,
    MakeData,
    Monsters,
}

impl ExtendedDomain {
    pub fn all() -> &'static [Self] {
        &[
            Self::PotionEffects,
            Self::BulletEffects,
            Self::Skills,
            Self::TimerItems,
            Self::MakeData,
            Self::Monsters,
        ]
    }

    pub fn label(self) -> &'static str {
        match self {
            Self::PotionEffects => "Potion Effects",
            Self::BulletEffects => "Bullet Effects",
            Self::Skills => "Skills",
            Self::TimerItems => "Timer Items",
            Self::MakeData => "Craft Recipes",
            Self::Monsters => "Monsters",
        }
    }

    fn skillforce_table(self) -> Option<usize> {
        match self {
            Self::PotionEffects => Some(4),
            Self::BulletEffects => Some(3),
            Self::Skills => Some(1),
            _ => None,
        }
    }

    fn server_stem(self) -> &'static str {
        match self {
            Self::PotionEffects => "PotionItemEffect",
            Self::BulletEffects => "BulletItemEffect",
            Self::Skills => "Skill",
            Self::TimerItems => "TimerItem",
            Self::MakeData => "ItemMakeData",
            Self::Monsters => "MonsterCharacter",
        }
    }
}

#[derive(Clone, Debug)]
pub struct ExtendedDomainSummary {
    pub domain: ExtendedDomain,
    pub target_rows: usize,
    pub donor_rows: usize,
    pub new_count: usize,
    pub has_server_dat: bool,
}

#[derive(Clone, Debug)]
pub struct ExtendedCandidate {
    pub domain: ExtendedDomain,
    pub donor_row: usize,
    pub code: String,
    pub suggested_code: String,
    pub source_name: String,
    pub target_name: String,
    pub detail: String,
    pub auto_donor_row: Option<usize>,
    pub auto_donor_label: String,
}

#[derive(Clone, Debug)]
pub struct ExtendedScanResult {
    pub donor_dir: PathBuf,
    pub summaries: Vec<ExtendedDomainSummary>,
    pub candidates: Vec<ExtendedCandidate>,
    pub warnings: Vec<String>,
}

#[derive(Clone, Debug)]
pub struct ExtendedSelection {
    pub domain: ExtendedDomain,
    pub donor_row: usize,
    pub override_code: Option<String>,
    pub override_name: Option<String>,
    pub donor_server_row: Option<usize>,
}

#[derive(Clone, Debug, Default)]
pub struct ExtendedImportOptions {
    pub merge_resource_edf: bool,
    pub copy_3d_assets: bool,
    pub target_client_root: Option<PathBuf>,
}

#[derive(Clone, Debug, Default)]
pub struct ExtendedApplyReport {
    pub imported_count: usize,
    pub potion_effects_imported: usize,
    pub bullet_effects_imported: usize,
    pub skills_imported: usize,
    pub timers_imported: usize,
    pub make_data_imported: usize,
    pub monsters_imported: usize,
    pub resources_merged: usize,
    pub mesh_files_copied: usize,
    pub texture_files_copied: usize,
    pub client_files_updated: Vec<String>,
    pub server_files_updated: Vec<String>,
    pub warnings: Vec<String>,
}

// ---------------------------------------------------------------------------
// Shared table / file helpers
// ---------------------------------------------------------------------------

fn find_col(t: &Table, names: &[&str]) -> Option<usize> {
    for &n in names {
        if let Some(i) = t.cols.iter().position(|c| c.name.eq_ignore_ascii_case(n)) {
            return Some(i);
        }
    }
    None
}

fn read_cell(t: &Table, r: usize, col: Option<usize>) -> String {
    let Some(c) = col else {
        return String::new();
    };
    if r >= t.count() || c >= t.cols.len() {
        return String::new();
    }
    let mut s = String::new();
    t.cell_text(r, c, &mut s);
    s.trim().to_string()
}

fn resolve_server_file(server_dir: &Path, stem: &str, suffix: &str) -> Option<PathBuf> {
    let want = format!("{stem}{suffix}").to_ascii_lowercase();
    let rd = std::fs::read_dir(server_dir).ok()?;
    for entry in rd.flatten() {
        let p = entry.path();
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

/// AoP 4.15 server item tables (indices 0..=36 in `schemas/item.json`).
pub const AOP_SERVER_ITEM_TABLES: [(u32, &str, &str); 37] = [
    (0, "if", "FaceItem"),
    (1, "iu", "UpperItem"),
    (2, "il", "LowerItem"),
    (3, "ig", "GauntletItem"),
    (4, "is", "ShoeItem"),
    (5, "ih", "HelmetItem"),
    (6, "iw", "WeaponItem"),
    (7, "id", "ShieldItem"),
    (8, "ik", "cloaKItem"),
    (9, "ii", "RingItem"),
    (10, "ia", "AmuletItem"),
    (11, "ib", "BulletItem"),
    (12, "im", "MakeToolItem"),
    (13, "ip", "PotionItem"),
    (14, "ie", "bagItem"),
    (15, "it", "baTteryItem"),
    (16, "io", "OreItem"),
    (17, "ir", "ResourceItem"),
    (18, "ic", "ForceItem"),
    (19, "in", "UnitKeyItem"),
    (20, "iy", "BootyItem"),
    (21, "iz", "MapItem"),
    (22, "iq", "TOWNItem"),
    (23, "ix", "BattleDungeonItem"),
    (24, "ij", "AnimusItem"),
    (25, "gt", "GuardTowerItem"),
    (26, "tr", "TrapItem"),
    (27, "sk", "SiegeKitItem"),
    (28, "ti", "TicketItem"),
    (29, "ev", "EventItem"),
    (30, "re", "RecoveryItem"),
    (31, "bx", "BoxItem"),
    (32, "fi", "FireCracker"),
    (33, "un", "UNmannedminer"),
    (34, "rd", "RadarItem"),
    (35, "lk", "NPCLinkItem"),
    (36, "cu", "CouponItem"),
];

/// Decodes an 8-byte `store` hex string (`[u32 LE table_idx][4-byte clcode]`)
/// into a 7-char RF item code. When `valid_by_tbl` is `Some`, returns the
/// first candidate present in that table's valid codes (or `None` if missing).
pub fn decode_store_item_hex(
    raw: &str,
    valid_by_tbl: Option<&HashMap<u32, HashSet<String>>>,
) -> Option<String> {
    let t = raw.trim();
    if t.len() != 16 || !t.bytes().all(|b| b.is_ascii_hexdigit()) {
        return None;
    }
    let mut bytes = [0u8; 8];
    for i in 0..8 {
        bytes[i] = u8::from_str_radix(&t[i * 2..i * 2 + 2], 16).ok()?;
    }
    let tbl_idx = u32::from_le_bytes(bytes[0..4].try_into().ok()?);
    let (_, pfx_str, _) = AOP_SERVER_ITEM_TABLES
        .iter()
        .find(|&&(idx, _, _)| idx == tbl_idx)?;
    let pfx = pfx_str.as_bytes();
    let cands = crate::codec::decode_clcode_candidates([pfx[0], pfx[1]], &bytes[4..8]);
    if let Some(map) = valid_by_tbl {
        let valid_set = map.get(&tbl_idx)?;
        for c in cands {
            let lower = c.to_ascii_lowercase();
            if valid_set.contains(&lower) {
                return Some(lower);
            }
        }
        None
    } else {
        cands.into_iter().next().map(|s| s.to_ascii_lowercase())
    }
}

/// Loads all valid lowercase item `Code`s per table index (0..=36) from `server_dir`.
pub fn load_valid_server_item_codes(
    server_dir: &Path,
    reg: &crate::schema::Registry,
) -> HashMap<u32, HashSet<String>> {
    let mut map = HashMap::new();
    for &(idx, _, stem) in &AOP_SERVER_ITEM_TABLES {
        let Some(p) = resolve_server_file(server_dir, stem, ".dat") else {
            continue;
        };
        let Ok(doc) = Document::open(&p, reg) else {
            continue;
        };
        let Some(tbl) = doc.tables.first() else {
            continue;
        };
        map.insert(idx, collect_codes(tbl));
    }
    map
}

/// Loads lowercase item `Code`s per table index (0..=36) that have an `IsTime`
/// column with a non-zero value (matching `ZoneServer` `IsLendItem`).
pub fn load_valid_lend_server_item_codes(
    server_dir: &Path,
    reg: &crate::schema::Registry,
) -> HashMap<u32, HashSet<String>> {
    let mut map = HashMap::new();
    for &(idx, _, stem) in &AOP_SERVER_ITEM_TABLES {
        let Some(p) = resolve_server_file(server_dir, stem, ".dat") else {
            continue;
        };
        let Ok(doc) = Document::open(&p, reg) else {
            continue;
        };
        let Some(tbl) = doc.tables.first() else {
            continue;
        };
        let Some(c_time) = find_col(tbl, &["IsTime"]) else {
            continue;
        };
        let c_code = find_col(tbl, &["Code"]);
        let mut set = HashSet::new();
        for r in 0..tbl.count() {
            let tv = read_cell(tbl, r, Some(c_time));
            let is_time = tv.parse::<i64>().unwrap_or(0) != 0;
            if is_time {
                let c = read_cell(tbl, r, c_code).to_ascii_lowercase();
                if !c.is_empty() {
                    set.insert(c);
                }
            }
        }
        map.insert(idx, set);
    }
    map
}

fn open_donor_nd_prefer_en(
    donor_dir: &Path,
    filename: &str,
    ws_locale: &str,
    reg: &crate::schema::Registry,
) -> (Option<Document>, Option<Document>) {
    let mut en_doc: Option<Document> = None;
    for loc in ["en-ph", "en-gb", "en-id", "en-us"] {
        let p = donor_dir.join(loc).join(filename);
        if p.is_file() {
            if let Ok(doc) = Document::open(&p, reg) {
                en_doc = Some(doc);
                break;
            }
        }
    }

    // Pick the fallback ND file with the most rows across its tables so an
    // outdated en-ph ND file (e.g. 446 vs 711 PotionEffects) never shadows zh-tw.
    let mut seen_locs = HashSet::new();
    let mut cands = Vec::new();
    for loc in [
        "zh-tw",
        "ko-kr",
        "zh-cn",
        "ru-ru",
        ws_locale,
        "en-ph",
        "en-gb",
        "en-id",
    ] {
        let lower = loc.to_ascii_lowercase();
        if !lower.is_empty() && seen_locs.insert(lower) {
            cands.push(donor_dir.join(loc).join(filename));
        }
    }
    cands.push(donor_dir.join(filename));

    let mut fallback_doc: Option<Document> = None;
    let mut best_rows = 0usize;
    for p in cands {
        if p.is_file() {
            if let Ok(doc) = Document::open(&p, reg) {
                let total_rows: usize = doc.tables.iter().map(|t| t.count()).sum();
                if fallback_doc.is_none() || total_rows > best_rows {
                    best_rows = total_rows;
                    fallback_doc = Some(doc);
                }
            }
        }
    }

    (en_doc, fallback_doc)
}

fn read_donor_nd_names(
    en_doc: Option<&Document>,
    fb_doc: Option<&Document>,
    ti: usize,
    row: usize,
    inline_name: &str,
) -> (String, String) {
    let clean = |s: String| {
        if s == "0" {
            String::new()
        } else {
            s
        }
    };
    let en_nd = en_doc
        .and_then(|d| d.tables.get(ti))
        .map(|t| clean(read_cell(t, row, Some(0))))
        .unwrap_or_default();
    let fb_from_doc = fb_doc
        .and_then(|d| d.tables.get(ti))
        .map(|t| clean(read_cell(t, row, Some(0))))
        .unwrap_or_default();
    let fb_nd = if !fb_from_doc.is_empty() {
        fb_from_doc
    } else {
        clean(inline_name.trim().to_string())
    };
    (en_nd, fb_nd)
}

fn format_skillforce_detail(domain: ExtendedDomain, dt: &Table, r: usize) -> String {
    let icon = read_cell(dt, r, find_col(dt, &["Icon"]));
    let cls = read_cell(dt, r, find_col(dt, &["Class"]));
    let mast = read_cell(dt, r, find_col(dt, &["MastIndex"]));
    let lv = read_cell(dt, r, find_col(dt, &["Lv"]));
    let dur_str = read_cell(dt, r, find_col(dt, &["ContEffSec1"]));
    let delay_str = read_cell(dt, r, find_col(dt, &["ActDealy", "ActDelay"]));
    let eff_cls = read_cell(dt, r, find_col(dt, &["EffectClass"]));

    let mut parts = Vec::new();
    match domain {
        ExtendedDomain::PotionEffects => {
            if !icon.is_empty() && icon != "0" {
                parts.push(format!("Icon #{icon}"));
            }
            if let Ok(sec) = dur_str.parse::<u32>() {
                if sec > 0 {
                    parts.push(format!("Dur {sec}s"));
                }
            }
            if let Ok(delay) = delay_str.parse::<f32>() {
                if delay > 0.0 {
                    parts.push(format!("Delay {delay:.1}s"));
                }
            }
            if !eff_cls.is_empty() && eff_cls != "0" {
                parts.push(format!("EffCls {eff_cls}"));
            }
            if parts.is_empty() {
                if !cls.is_empty() {
                    parts.push(format!("Class {cls}"));
                }
                if !lv.is_empty() {
                    parts.push(format!("Lv {lv}"));
                }
            }
        }
        ExtendedDomain::BulletEffects | ExtendedDomain::Skills => {
            if !cls.is_empty() {
                parts.push(format!("Class {cls}"));
            }
            if !mast.is_empty() {
                parts.push(format!("Mast {mast}"));
            }
            if !lv.is_empty() {
                parts.push(format!("Lv {lv}"));
            }
            if !icon.is_empty() && icon != "0" {
                parts.push(format!("Icon #{icon}"));
            }
            if let Ok(sec) = dur_str.parse::<u32>() {
                if sec > 0 {
                    parts.push(format!("Dur {sec}s"));
                }
            }
        }
        _ => {}
    }
    parts.join(" | ")
}

fn sanitize_name(
    en_name: &str,
    fallback_name: &str,
    fallback_label: &str,
    donor_row: usize,
    allow_utf8: bool,
) -> (String, String) {
    let source = if !en_name.is_empty() {
        en_name.to_string()
    } else {
        fallback_name.to_string()
    };
    let target = if !en_name.is_empty() && (en_name.is_ascii() || allow_utf8) {
        en_name.to_string()
    } else if !fallback_name.is_empty() && (fallback_name.is_ascii() || allow_utf8) {
        fallback_name.to_string()
    } else {
        format!("RF455 {fallback_label} #{donor_row}")
    };
    (source, target)
}

fn collect_codes(t: &Table) -> HashSet<String> {
    let mut set = HashSet::with_capacity(t.count());
    let cc = find_col(t, &["Code"]);
    for r in 0..t.count() {
        let c = read_cell(t, r, cc);
        if !c.is_empty() {
            set.insert(c.to_ascii_lowercase());
        }
    }
    set
}

fn make_unique_code(
    raw_code: &str,
    donor_row: usize,
    used_codes: &mut HashSet<String>,
    default_pfx: &str,
) -> String {
    let trimmed = raw_code.trim();
    if !trimmed.is_empty()
        && !trimmed.contains('?')
        && used_codes.insert(trimmed.to_ascii_lowercase())
    {
        return trimmed.to_string();
    }
    let prefix: String = trimmed
        .chars()
        .take(2)
        .filter(|c| c.is_ascii_alphabetic())
        .collect();
    let pfx = if prefix.len() == 2 {
        prefix.to_ascii_lowercase()
    } else {
        default_pfx.to_string()
    };
    for attempt in 0..10000usize {
        let n = donor_row.saturating_add(attempt);
        let cand = format!("{pfx}x{n:04}");
        if used_codes.insert(cand.to_ascii_lowercase()) {
            return cand;
        }
    }
    format!("{pfx}{donor_row:05}")
}

fn format_server_hex_code(domain: ExtendedDomain, raw_code: &str) -> String {
    let trimmed = raw_code.trim();
    if trimmed.len() == 8 && trimmed.bytes().all(|b| b.is_ascii_hexdigit()) {
        if let Ok(val) = u32::from_str_radix(trimmed, 16) {
            return match domain {
                ExtendedDomain::Monsters | ExtendedDomain::Skills => {
                    format!("{:05X}", val & 0xF_FFFF)
                }
                ExtendedDomain::PotionEffects | ExtendedDomain::BulletEffects => {
                    format!("{val:X}")
                }
                _ => trimmed.to_string(),
            };
        }
    }
    trimmed.to_string()
}

fn copy_matching_named_cols(
    src_tbl: &Table,
    src_row: usize,
    dst_doc: &mut Document,
    dst_ti: usize,
    dst_row: usize,
    skip_cols: &[&str],
) {
    for (sci, scol) in src_tbl.cols.iter().enumerate() {
        let lname = scol.name.to_ascii_lowercase();
        if skip_cols.iter().any(|s| s.eq_ignore_ascii_case(&lname))
            || lname.starts_with("reserved")
            || lname.starts_with("none")
            || lname.starts_with("hz")
        {
            continue;
        }
        let val = read_cell(src_tbl, src_row, Some(sci));
        if val.is_empty() {
            continue;
        }
        if let Some(dci) = dst_doc.tables[dst_ti]
            .cols
            .iter()
            .position(|c| c.name.eq_ignore_ascii_case(&scol.name))
        {
            let _ = dst_doc.set_cell(dst_ti, dst_row, dci, &val);
        }
    }
}

fn append_client_row_copy_cols(
    donor_tbl: &Table,
    donor_row: usize,
    target_doc: &mut Document,
    table_idx: usize,
) -> Result<usize, String> {
    if donor_tbl.row_size == target_doc.tables[table_idx].row_size {
        target_doc.append_raw_row(table_idx, donor_tbl.row(donor_row).to_vec())
    } else {
        let cnt = target_doc.tables[table_idx].count();
        let tmpl = (cnt > 0).then_some(cnt - 1);
        target_doc.insert_rows(table_idx, cnt, 1, tmpl)?;
        let nr = target_doc.tables[table_idx].count() - 1;
        copy_matching_named_cols(donor_tbl, donor_row, target_doc, table_idx, nr, &[]);
        Ok(nr)
    }
}

fn append_server_str_row(
    ws: &mut ParserWorkspace,
    server_dir: Option<&Path>,
    stem: &str,
    code: &str,
    name: &str,
    touched_server: &mut HashSet<String>,
) {
    let Some(str_np) = server_dir
        .and_then(|sd| resolve_server_file(sd, stem, "_str.dat"))
        .and_then(|p| ws.open_file(&p).ok())
    else {
        return;
    };
    if let Some(str_doc) = ws.docs.get_mut(&str_np) {
        let st_cnt = str_doc.tables[0].count();
        let tmpl = (st_cnt > 0).then_some(st_cnt - 1);
        if str_doc.insert_rows(0, st_cnt, 1, tmpl).is_ok() {
            let new_r = str_doc.tables[0].count() - 1;
            let code_col = find_col(&str_doc.tables[0], &["Code"]);
            if let Some(sc) = code_col {
                let _ = str_doc.set_cell(0, new_r, sc, code);
            }
            let text_cols: Vec<usize> = str_doc.tables[0]
                .cols
                .iter()
                .enumerate()
                .filter(|&(ci, col)| {
                    Some(ci) != code_col
                        && matches!(
                            col.ty.kind,
                            crate::codec::Kind::Str | crate::codec::Kind::Text
                        )
                })
                .map(|(ci, _)| ci)
                .collect();
            for ci in text_cols {
                let _ = str_doc.set_cell(0, new_r, ci, name);
            }
            if let Some(fname) = str_np.file_name().and_then(|n| n.to_str()) {
                touched_server.insert(fname.to_string());
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Nearest server donor matching
// ---------------------------------------------------------------------------

fn find_nearest_skill_server_row(
    srv_tbl: &Table,
    class_val: &str,
    mast_val: &str,
    lv_val: i32,
    icon_val: &str,
    dur_val: &str,
) -> Option<(usize, String)> {
    let c_code = find_col(srv_tbl, &["Code"]);
    let c_name = find_col(srv_tbl, &["EngName", "Name"]);
    let c_cls = find_col(srv_tbl, &["Class"]);
    let c_mast = find_col(srv_tbl, &["MastIndex"]);
    let c_lv = find_col(srv_tbl, &["Lv"]);
    let c_icon = find_col(srv_tbl, &["Icon"]);
    let c_dur = find_col(srv_tbl, &["ContEffSec1"]);

    let mut best: Option<(i32, usize, String)> = None;
    for r in 0..srv_tbl.count() {
        let mut score = 0i32;
        if !class_val.is_empty() && read_cell(srv_tbl, r, c_cls) == class_val {
            score += 100;
        }
        if !mast_val.is_empty() && read_cell(srv_tbl, r, c_mast) == mast_val {
            score += 60;
        }
        if !icon_val.is_empty() && icon_val != "0" && read_cell(srv_tbl, r, c_icon) == icon_val {
            score += 30;
        }
        if !dur_val.is_empty() && dur_val != "0" && read_cell(srv_tbl, r, c_dur) == dur_val {
            score += 20;
        }
        let slv = read_cell(srv_tbl, r, c_lv).parse::<i32>().unwrap_or(0);
        score += (20 - (slv - lv_val).abs()).max(0);
        if best.as_ref().is_none_or(|b| score > b.0) {
            let code = read_cell(srv_tbl, r, c_code);
            let name = read_cell(srv_tbl, r, c_name);
            let label = if name.is_empty() || name == "0" {
                format!("#{r} {code}")
            } else {
                format!("#{r} {code} ({name})")
            };
            best = Some((score, r, label));
        }
    }
    best.map(|(_, r, lbl)| (r, lbl))
}

fn find_nearest_makedata_server_row(
    srv_tbl: &Table,
    mastery: &str,
    civil: &str,
) -> Option<(usize, String)> {
    let c_code = find_col(srv_tbl, &["Code"]);
    let c_mast = find_col(srv_tbl, &["MakeMastery"]);
    let c_civ = find_col(srv_tbl, &["Civil"]);

    let mut best: Option<(i32, usize, String)> = None;
    for r in 0..srv_tbl.count() {
        let mut score = 0i32;
        if !mastery.is_empty() && read_cell(srv_tbl, r, c_mast) == mastery {
            score += 100;
        }
        if !civil.is_empty() && read_cell(srv_tbl, r, c_civ) == civil {
            score += 50;
        }
        if best.as_ref().is_none_or(|b| score > b.0) {
            let code = read_cell(srv_tbl, r, c_code);
            best = Some((score, r, format!("#{r} {code}")));
        }
    }
    best.map(|(_, r, lbl)| (r, lbl))
}

fn find_nearest_monster_server_row(
    srv_tbl: &Table,
    mob_grade: &str,
    race_code: &str,
    level: f32,
) -> Option<(usize, String)> {
    let c_code = find_col(srv_tbl, &["Code"]);
    let c_name = find_col(srv_tbl, &["Name"]);
    let c_grade = find_col(srv_tbl, &["MobGrade"]);
    let c_race = find_col(srv_tbl, &["RaceCode"]);
    let c_lv = find_col(srv_tbl, &["Level"]);

    let mut best: Option<(i32, usize, String)> = None;
    for r in 0..srv_tbl.count() {
        let mut score = 0i32;
        if !mob_grade.is_empty() && read_cell(srv_tbl, r, c_grade) == mob_grade {
            score += 100;
        }
        if !race_code.is_empty() && read_cell(srv_tbl, r, c_race) == race_code {
            score += 60;
        }
        let slv = read_cell(srv_tbl, r, c_lv).parse::<f32>().unwrap_or(0.0);
        score += (30 - (slv - level).abs().round() as i32).max(0);
        if best.as_ref().is_none_or(|b| score > b.0) {
            let code = read_cell(srv_tbl, r, c_code);
            let name = read_cell(srv_tbl, r, c_name);
            let label = if name.is_empty() || name == "0" {
                format!("#{r} {code}")
            } else {
                format!("#{r} {code} ({name})")
            };
            best = Some((score, r, label));
        }
    }
    best.map(|(_, r, lbl)| (r, lbl))
}

// ---------------------------------------------------------------------------
// Scanning
// ---------------------------------------------------------------------------

pub fn scan_extended_donor(
    ws: &mut ParserWorkspace,
    donor_dir: &Path,
) -> Result<ExtendedScanResult, String> {
    let target_client_dir = ws
        .client_dir()
        .ok_or_else(|| "Target workspace has no Client DataTable directory".to_string())?;
    let server_dir = ws.server_dir();

    let mut summaries = Vec::new();
    let mut candidates = Vec::new();
    let mut warnings = Vec::new();

    // 1. SkillForce domains (PotionEffects, BulletEffects, Skills)
    scan_skillforce_domains(
        ws,
        donor_dir,
        &target_client_dir,
        server_dir.as_deref(),
        &mut summaries,
        &mut candidates,
        &mut warnings,
    );

    // 2. TimerItems
    scan_timer_items(
        ws,
        donor_dir,
        &target_client_dir,
        server_dir.as_deref(),
        &mut summaries,
        &mut candidates,
        &mut warnings,
    );

    // 3. MakeData (Item.edf table 44)
    scan_make_data(
        ws,
        donor_dir,
        &target_client_dir,
        server_dir.as_deref(),
        &mut summaries,
        &mut candidates,
        &mut warnings,
    );

    // 4. Monsters (Character.edf table 2)
    scan_monsters(
        ws,
        donor_dir,
        &target_client_dir,
        server_dir.as_deref(),
        &mut summaries,
        &mut candidates,
        &mut warnings,
    );

    Ok(ExtendedScanResult {
        donor_dir: donor_dir.to_path_buf(),
        summaries,
        candidates,
        warnings,
    })
}

fn open_server_tbl_if_present(
    ws: &mut ParserWorkspace,
    server_dir: Option<&Path>,
    stem: &str,
) -> Option<PathBuf> {
    server_dir
        .and_then(|sd| resolve_server_file(sd, stem, ".dat"))
        .and_then(|p| ws.open_file(&p).ok())
}

fn scan_skillforce_domains(
    ws: &mut ParserWorkspace,
    donor_dir: &Path,
    target_client_dir: &Path,
    server_dir: Option<&Path>,
    summaries: &mut Vec<ExtendedDomainSummary>,
    candidates: &mut Vec<ExtendedCandidate>,
    warnings: &mut Vec<String>,
) {
    let donor_sf_p = donor_dir.join("SkillForce.edf");
    let target_sf_p = target_client_dir.join("SkillForce.edf");

    let donor_sf = match Document::open(&donor_sf_p, &ws.reg) {
        Ok(d) => Some(d),
        Err(e) => {
            warnings.push(format!("SkillForce.edf scan skipped: {e}"));
            None
        }
    };
    let target_sf_np = if target_sf_p.is_file() {
        ws.open_file(&target_sf_p).ok()
    } else {
        warnings.push("Target SkillForce.edf not found.".into());
        None
    };

    let (donor_nd_en, donor_nd_fb) =
        open_donor_nd_prefer_en(donor_dir, "NDSkillForce.edf", &ws.locale, &ws.reg);

    for domain in [
        ExtendedDomain::PotionEffects,
        ExtendedDomain::BulletEffects,
        ExtendedDomain::Skills,
    ] {
        let Some(ti) = domain.skillforce_table() else {
            continue;
        };
        let srv_np = open_server_tbl_if_present(ws, server_dir, domain.server_stem());
        let has_server_dat = srv_np.is_some();

        let (Some(d_doc), Some(t_np)) = (donor_sf.as_ref(), target_sf_np.as_ref()) else {
            summaries.push(ExtendedDomainSummary {
                domain,
                target_rows: 0,
                donor_rows: 0,
                new_count: 0,
                has_server_dat,
            });
            continue;
        };

        let (Some(dt), Some(tt)) = (d_doc.tables.get(ti), ws.doc(t_np).and_then(|d| d.tables.get(ti))) else {
            warnings.push(format!(
                "SkillForce.edf missing table {ti} for {}.",
                domain.label()
            ));
            continue;
        };

        let target_rows = tt.count();
        let donor_rows = dt.count();
        let target_codes = collect_codes(tt);
        let mut used_codes = target_codes.clone();
        if let Some(ref snp) = srv_np {
            if let Some(st) = ws.doc(snp).and_then(|d| d.tables.first()) {
                used_codes.extend(collect_codes(st));
            }
        }

        let c_code = find_col(dt, &["Code"]);
        let c_cls = find_col(dt, &["Class"]);
        let c_mast = find_col(dt, &["MastIndex"]);
        let c_lv = find_col(dt, &["Lv"]);
        let c_icon = find_col(dt, &["Icon"]);
        let c_dur = find_col(dt, &["ContEffSec1"]);
        let c_eng = find_col(dt, &["EngName", "Name"]);

        let mut new_count = 0usize;
        for r in 0..donor_rows {
            let code = read_cell(dt, r, c_code);
            let code_lower = code.to_ascii_lowercase();
            let is_new = if !code_lower.is_empty() {
                !target_codes.contains(&code_lower)
            } else {
                r >= target_rows
            };
            if !is_new {
                continue;
            }

            new_count += 1;
            let suggested_code = make_unique_code(&code, r, &mut used_codes, "sk");

            let inline_name = read_cell(dt, r, c_eng);
            let (en_nd, fb_nd) = read_donor_nd_names(
                donor_nd_en.as_ref(),
                donor_nd_fb.as_ref(),
                ti,
                r,
                &inline_name,
            );
            let (source_name, target_name) = sanitize_name(
                &en_nd,
                &fb_nd,
                domain.label(),
                r,
                ws.force_utf8_nd,
            );

            let cls = read_cell(dt, r, c_cls);
            let mast = read_cell(dt, r, c_mast);
            let lv_str = read_cell(dt, r, c_lv);
            let lv = lv_str.parse::<i32>().unwrap_or(0);
            let icon = read_cell(dt, r, c_icon);
            let dur = read_cell(dt, r, c_dur);
            let detail = format_skillforce_detail(domain, dt, r);

            let (auto_donor_row, auto_donor_label) = srv_np
                .as_ref()
                .and_then(|snp| ws.doc(snp))
                .and_then(|d| d.tables.first())
                .and_then(|st| find_nearest_skill_server_row(st, &cls, &mast, lv, &icon, &dur))
                .map(|(sr, lbl)| (Some(sr), lbl))
                .unwrap_or((None, String::new()));

            candidates.push(ExtendedCandidate {
                domain,
                donor_row: r,
                code,
                suggested_code,
                source_name,
                target_name,
                detail,
                auto_donor_row,
                auto_donor_label,
            });
        }

        summaries.push(ExtendedDomainSummary {
            domain,
            target_rows,
            donor_rows,
            new_count,
            has_server_dat,
        });
    }
}

fn scan_timer_items(
    ws: &mut ParserWorkspace,
    donor_dir: &Path,
    target_client_dir: &Path,
    server_dir: Option<&Path>,
    summaries: &mut Vec<ExtendedDomainSummary>,
    candidates: &mut Vec<ExtendedCandidate>,
    warnings: &mut Vec<String>,
) {
    let srv_np = open_server_tbl_if_present(ws, server_dir, ExtendedDomain::TimerItems.server_stem());
    let has_server_dat = srv_np.is_some();

    let donor_p = donor_dir.join("ItemTimer.edf");
    let target_p = target_client_dir.join("ItemTimer.edf");
    let d_doc = match Document::open(&donor_p, &ws.reg) {
        Ok(d) => d,
        Err(e) => {
            warnings.push(format!("ItemTimer.edf scan skipped: {e}"));
            summaries.push(ExtendedDomainSummary {
                domain: ExtendedDomain::TimerItems,
                target_rows: 0,
                donor_rows: 0,
                new_count: 0,
                has_server_dat,
            });
            return;
        }
    };
    let Ok(t_np) = ws.open_file(&target_p) else {
        warnings.push("Target ItemTimer.edf not found.".into());
        summaries.push(ExtendedDomainSummary {
            domain: ExtendedDomain::TimerItems,
            target_rows: 0,
            donor_rows: d_doc.tables.first().map(|t| t.count()).unwrap_or(0),
            new_count: 0,
            has_server_dat,
        });
        return;
    };

    let (Some(dt), Some(tt)) = (d_doc.tables.first(), ws.doc(&t_np).and_then(|d| d.tables.first())) else {
        warnings.push("ItemTimer.edf missing table 0.".into());
        return;
    };

    let mut existing_pairs = HashSet::new();
    let mut used_codes = HashSet::new();
    let tc_code = find_col(tt, &["Code"]);
    let tc_item = find_col(tt, &["Item"]);
    for r in 0..tt.count() {
        let c = read_cell(tt, r, tc_code).to_ascii_lowercase();
        let it = read_cell(tt, r, tc_item).to_ascii_lowercase();
        if !c.is_empty() {
            used_codes.insert(c.clone());
        }
        existing_pairs.insert((c, it));
    }

    let mut existing_srv_items = HashSet::new();
    if let Some(ref snp) = srv_np {
        if let Some(st) = ws.doc(snp).and_then(|d| d.tables.first()) {
            let ic = find_col(st, &["Item"]);
            for r in 0..st.count() {
                let it = read_cell(st, r, ic).to_ascii_lowercase();
                if !it.is_empty() {
                    existing_srv_items.insert(it);
                }
            }
        }
    }
    let lend_by_tbl = server_dir
        .map(|sd| load_valid_lend_server_item_codes(sd, &ws.reg))
        .filter(|m| !m.is_empty());

    let dc_code = find_col(dt, &["Code"]);
    let dc_item = find_col(dt, &["Item"]);
    let dc_type = find_col(dt, &["Type"]);
    let dc_time = find_col(dt, &["Time"]);

    let mut new_count = 0usize;
    for r in 0..dt.count() {
        let code = read_cell(dt, r, dc_code);
        let item = read_cell(dt, r, dc_item);
        let key = (code.to_ascii_lowercase(), item.to_ascii_lowercase());
        if existing_pairs.contains(&key) {
            continue;
        }
        let decoded_item = decode_store_item_hex(&item, lend_by_tbl.as_ref());
        if srv_np.is_some() {
            let Some(ref dec) = decoded_item else {
                continue;
            };
            if existing_srv_items.contains(dec) {
                continue;
            }
        }
        new_count += 1;
        let suggested_code = if !code.is_empty() && !used_codes.contains(&code.to_ascii_lowercase()) {
            used_codes.insert(code.to_ascii_lowercase());
            code.clone()
        } else {
            make_unique_code(&code, r, &mut used_codes, "tm")
        };
        let ty = read_cell(dt, r, dc_type);
        let tm = read_cell(dt, r, dc_time);
        let display_item = decoded_item.unwrap_or_else(|| item.clone());
        candidates.push(ExtendedCandidate {
            domain: ExtendedDomain::TimerItems,
            donor_row: r,
            code,
            suggested_code,
            source_name: display_item.clone(),
            target_name: display_item.clone(),
            detail: format!("Item: {display_item} | Type: {ty} | Time: {tm}"),
            auto_donor_row: None,
            auto_donor_label: String::new(),
        });
    }

    summaries.push(ExtendedDomainSummary {
        domain: ExtendedDomain::TimerItems,
        target_rows: tt.count(),
        donor_rows: dt.count(),
        new_count,
        has_server_dat,
    });
}

fn scan_make_data(
    ws: &mut ParserWorkspace,
    donor_dir: &Path,
    target_client_dir: &Path,
    server_dir: Option<&Path>,
    summaries: &mut Vec<ExtendedDomainSummary>,
    candidates: &mut Vec<ExtendedCandidate>,
    warnings: &mut Vec<String>,
) {
    let srv_np = open_server_tbl_if_present(ws, server_dir, ExtendedDomain::MakeData.server_stem());
    let has_server_dat = srv_np.is_some();

    let donor_p = donor_dir.join("Item.edf");
    let target_p = target_client_dir.join("Item.edf");
    let d_doc = match Document::open(&donor_p, &ws.reg) {
        Ok(d) => d,
        Err(e) => {
            warnings.push(format!("Item.edf (MakeData) scan skipped: {e}"));
            summaries.push(ExtendedDomainSummary {
                domain: ExtendedDomain::MakeData,
                target_rows: 0,
                donor_rows: 0,
                new_count: 0,
                has_server_dat,
            });
            return;
        }
    };
    let Ok(t_np) = ws.open_file(&target_p) else {
        warnings.push("Target Item.edf not found for MakeData.".into());
        return;
    };

    let (Some(dt), Some(tt)) = (d_doc.tables.get(44), ws.doc(&t_np).and_then(|d| d.tables.get(44))) else {
        warnings.push("Item.edf missing table 44 (ItemMakeData).".into());
        summaries.push(ExtendedDomainSummary {
            domain: ExtendedDomain::MakeData,
            target_rows: 0,
            donor_rows: 0,
            new_count: 0,
            has_server_dat,
        });
        return;
    };

    let target_rows = tt.count();
    let donor_rows = dt.count();
    let target_codes = collect_codes(tt);
    let mut used_codes = target_codes.clone();
    if let Some(ref snp) = srv_np {
        if let Some(st) = ws.doc(snp).and_then(|d| d.tables.first()) {
            used_codes.extend(collect_codes(st));
        }
    }

    let c_code = find_col(dt, &["Code"]);
    let c_mast = find_col(dt, &["MakeMastery"]);
    let c_civ = find_col(dt, &["Civil"]);
    let mat_cols: Vec<Option<usize>> = (1..=5)
        .map(|i| find_col(dt, &[&format!("NeedCode{i}"), &format!("Mat{i}")]))
        .collect();

    let mut new_count = 0usize;
    for r in 0..donor_rows {
        let code = read_cell(dt, r, c_code);
        let code_lower = code.to_ascii_lowercase();
        let is_new = if !code_lower.is_empty() {
            !target_codes.contains(&code_lower)
        } else {
            r >= target_rows
        };
        if !is_new {
            continue;
        }
        new_count += 1;
        let suggested_code = make_unique_code(&code, r, &mut used_codes, "mk");
        let mast = read_cell(dt, r, c_mast);
        let civ = read_cell(dt, r, c_civ);
        let mats: Vec<String> = mat_cols
            .iter()
            .map(|&mc| read_cell(dt, r, mc))
            .filter(|m| !m.is_empty() && m != "00000000" && m != "0")
            .collect();
        let mut detail_parts = Vec::new();
        if !mast.is_empty() {
            detail_parts.push(format!("Mastery {mast}"));
        }
        if !civ.is_empty() {
            detail_parts.push(format!("Civil {civ}"));
        }
        if !mats.is_empty() {
            detail_parts.push(format!("Mats: {}", mats.join(", ")));
        }
        let detail = detail_parts.join(" | ");

        let (auto_donor_row, auto_donor_label) = srv_np
            .as_ref()
            .and_then(|snp| ws.doc(snp))
            .and_then(|d| d.tables.first())
            .and_then(|st| find_nearest_makedata_server_row(st, &mast, &civ))
            .map(|(sr, lbl)| (Some(sr), lbl))
            .unwrap_or((None, String::new()));

        candidates.push(ExtendedCandidate {
            domain: ExtendedDomain::MakeData,
            donor_row: r,
            code: code.clone(),
            suggested_code,
            source_name: code.clone(),
            target_name: code,
            detail,
            auto_donor_row,
            auto_donor_label,
        });
    }

    summaries.push(ExtendedDomainSummary {
        domain: ExtendedDomain::MakeData,
        target_rows,
        donor_rows,
        new_count,
        has_server_dat,
    });
}

fn scan_monsters(
    ws: &mut ParserWorkspace,
    donor_dir: &Path,
    target_client_dir: &Path,
    server_dir: Option<&Path>,
    summaries: &mut Vec<ExtendedDomainSummary>,
    candidates: &mut Vec<ExtendedCandidate>,
    warnings: &mut Vec<String>,
) {
    let srv_np = open_server_tbl_if_present(ws, server_dir, ExtendedDomain::Monsters.server_stem());
    let has_server_dat = srv_np.is_some();

    let donor_p = donor_dir.join("Character.edf");
    let target_p = target_client_dir.join("Character.edf");
    let d_doc = match Document::open(&donor_p, &ws.reg) {
        Ok(d) => d,
        Err(e) => {
            warnings.push(format!("Character.edf (Monsters) scan skipped: {e}"));
            summaries.push(ExtendedDomainSummary {
                domain: ExtendedDomain::Monsters,
                target_rows: 0,
                donor_rows: 0,
                new_count: 0,
                has_server_dat,
            });
            return;
        }
    };
    let Ok(t_np) = ws.open_file(&target_p) else {
        warnings.push("Target Character.edf not found.".into());
        return;
    };

    let (Some(dt), Some(tt)) = (d_doc.tables.get(2), ws.doc(&t_np).and_then(|d| d.tables.get(2))) else {
        warnings.push("Character.edf missing table 2 (Monster).".into());
        summaries.push(ExtendedDomainSummary {
            domain: ExtendedDomain::Monsters,
            target_rows: 0,
            donor_rows: 0,
            new_count: 0,
            has_server_dat,
        });
        return;
    };

    let (donor_nd_en, donor_nd_fb) =
        open_donor_nd_prefer_en(donor_dir, "NDCharacter.edf", &ws.locale, &ws.reg);

    let target_rows = tt.count();
    let donor_rows = dt.count();
    let target_codes = collect_codes(tt);
    let mut used_codes = target_codes.clone();
    if let Some(ref snp) = srv_np {
        if let Some(st) = ws.doc(snp).and_then(|d| d.tables.first()) {
            used_codes.extend(collect_codes(st));
        }
    }

    let c_code = find_col(dt, &["Code"]);
    let c_name = find_col(dt, &["Name"]);
    let c_grade = find_col(dt, &["MobGrade"]);
    let c_race = find_col(dt, &["RaceCode"]);
    let c_lv = find_col(dt, &["Level"]);
    let c_hp = find_col(dt, &["MaxHP"]);

    let mut new_count = 0usize;
    for r in 0..donor_rows {
        let code = read_cell(dt, r, c_code);
        let code_lower = code.to_ascii_lowercase();
        let is_new = if !code_lower.is_empty() {
            !target_codes.contains(&code_lower)
        } else {
            r >= target_rows
        };
        if !is_new {
            continue;
        }
        new_count += 1;
        let suggested_code = make_unique_code(&code, r, &mut used_codes, "mn");

        let inline_name = read_cell(dt, r, c_name);
        let (en_nd, fb_nd) = read_donor_nd_names(
            donor_nd_en.as_ref(),
            donor_nd_fb.as_ref(),
            2,
            r,
            &inline_name,
        );
        let (source_name, target_name) =
            sanitize_name(&en_nd, &fb_nd, "Monster", r, ws.force_utf8_nd);

        let grade = read_cell(dt, r, c_grade);
        let race = read_cell(dt, r, c_race);
        let lv_str = read_cell(dt, r, c_lv);
        let lv = lv_str.parse::<f32>().unwrap_or(0.0);
        let hp = read_cell(dt, r, c_hp);
        let mut detail_parts = Vec::new();
        if !lv_str.is_empty() {
            detail_parts.push(format!("Lv {lv_str}"));
        }
        if !grade.is_empty() {
            detail_parts.push(format!("Grade {grade}"));
        }
        if !race.is_empty() {
            detail_parts.push(format!("Race {race}"));
        }
        if !hp.is_empty() {
            detail_parts.push(format!("HP {hp}"));
        }
        let detail = detail_parts.join(" | ");

        let (auto_donor_row, auto_donor_label) = srv_np
            .as_ref()
            .and_then(|snp| ws.doc(snp))
            .and_then(|d| d.tables.first())
            .and_then(|st| find_nearest_monster_server_row(st, &grade, &race, lv))
            .map(|(sr, lbl)| (Some(sr), lbl))
            .unwrap_or((None, String::new()));

        candidates.push(ExtendedCandidate {
            domain: ExtendedDomain::Monsters,
            donor_row: r,
            code,
            suggested_code,
            source_name,
            target_name,
            detail,
            auto_donor_row,
            auto_donor_label,
        });
    }

    summaries.push(ExtendedDomainSummary {
        domain: ExtendedDomain::Monsters,
        target_rows,
        donor_rows,
        new_count,
        has_server_dat,
    });
}

// ---------------------------------------------------------------------------
// Apply Extended Import
// ---------------------------------------------------------------------------

pub fn apply_extended_import(
    ws: &mut ParserWorkspace,
    donor_dir: &Path,
    selections: &[ExtendedSelection],
    opts: &ExtendedImportOptions,
) -> Result<ExtendedApplyReport, String> {
    if selections.is_empty() {
        return Err("No extended entries selected for import.".into());
    }
    let target_client_dir = ws
        .client_dir()
        .ok_or_else(|| "Target workspace has no Client DataTable directory".to_string())?;
    let server_dir = ws.server_dir();

    let mut report = ExtendedApplyReport::default();
    let mut touched_client: HashSet<String> = HashSet::new();
    let mut touched_server: HashSet<String> = HashSet::new();
    let mut monster_codes_for_res: HashSet<String> = HashSet::new();

    let mut by_domain: HashMap<ExtendedDomain, Vec<&ExtendedSelection>> = HashMap::new();
    for sel in selections {
        by_domain.entry(sel.domain).or_default().push(sel);
    }

    for domain in ExtendedDomain::all() {
        let Some(sels) = by_domain.get(domain) else {
            continue;
        };
        match domain {
            ExtendedDomain::PotionEffects | ExtendedDomain::BulletEffects | ExtendedDomain::Skills => {
                apply_skillforce_domain(
                    ws,
                    *domain,
                    donor_dir,
                    &target_client_dir,
                    server_dir.as_deref(),
                    sels,
                    &mut touched_client,
                    &mut touched_server,
                    &mut report,
                );
            }
            ExtendedDomain::TimerItems => {
                apply_timer_items(
                    ws,
                    donor_dir,
                    &target_client_dir,
                    server_dir.as_deref(),
                    sels,
                    &HashMap::new(),
                    &mut touched_client,
                    &mut touched_server,
                    &mut report,
                );
            }
            ExtendedDomain::MakeData => {
                apply_make_data(
                    ws,
                    donor_dir,
                    &target_client_dir,
                    server_dir.as_deref(),
                    sels,
                    &HashMap::new(),
                    &mut touched_client,
                    &mut touched_server,
                    &mut report,
                );
            }
            ExtendedDomain::Monsters => {
                apply_monsters(
                    ws,
                    donor_dir,
                    &target_client_dir,
                    server_dir.as_deref(),
                    sels,
                    &mut monster_codes_for_res,
                    &mut touched_client,
                    &mut touched_server,
                    &mut report,
                );
            }
        }
    }

    // Optional Monster Resource.edf merge & 3D asset copy (tables 3, 4, 5)
    if (opts.merge_resource_edf || opts.copy_3d_assets) && !monster_codes_for_res.is_empty() {
        let donor_res_p = donor_dir.join("Resource.edf");
        if donor_res_p.is_file() {
            if let Ok(d_res) = Document::open(&donor_res_p, &ws.reg) {
                if opts.merge_resource_edf {
                    let target_res_p = target_client_dir.join("Resource.edf");
                    if target_res_p.is_file() {
                        if let Ok(t_res_np) = ws.open_file(&target_res_p) {
                            let merged = merge_monster_resources(
                                ws,
                                &d_res,
                                &t_res_np,
                                &monster_codes_for_res,
                            );
                            if merged > 0 {
                                report.resources_merged += merged;
                                touched_client.insert("Resource.edf".into());
                            }
                        }
                    }
                }
                if opts.copy_3d_assets {
                    let donor_root = resolve_client_root(donor_dir);
                    let target_root = opts
                        .target_client_root
                        .clone()
                        .or_else(|| resolve_client_root(&target_client_dir));
                    match (donor_root, target_root) {
                        (Some(d_root), Some(t_root)) => {
                            copy_monster_3d_assets(
                                &d_res,
                                &d_root,
                                &t_root,
                                &monster_codes_for_res,
                                &mut report,
                            );
                        }
                        _ => {
                            report.warnings.push(
                                "Skipped monster 3D asset copy: donor or target Client root not found."
                                    .into(),
                            );
                        }
                    }
                }
            }
        }
    }

    let mut c_list: Vec<String> = touched_client.into_iter().collect();
    c_list.sort();
    report.client_files_updated = c_list;

    let mut s_list: Vec<String> = touched_server.into_iter().collect();
    s_list.sort();
    report.server_files_updated = s_list;

    Ok(report)
}

#[allow(clippy::too_many_arguments)]
fn apply_skillforce_domain(
    ws: &mut ParserWorkspace,
    domain: ExtendedDomain,
    donor_dir: &Path,
    target_client_dir: &Path,
    server_dir: Option<&Path>,
    sels: &[&ExtendedSelection],
    touched_client: &mut HashSet<String>,
    touched_server: &mut HashSet<String>,
    report: &mut ExtendedApplyReport,
) {
    let Some(ti) = domain.skillforce_table() else {
        return;
    };
    let Ok(d_doc) = Document::open(&donor_dir.join("SkillForce.edf"), &ws.reg) else {
        report.warnings.push("Failed to open donor SkillForce.edf.".into());
        return;
    };
    let Some(dt) = d_doc.tables.get(ti) else {
        return;
    };
    let Ok(t_np) = ws.open_file(&target_client_dir.join("SkillForce.edf")) else {
        report.warnings.push("Target SkillForce.edf not found.".into());
        return;
    };

    let (donor_nd_en, donor_nd_fb) =
        open_donor_nd_prefer_en(donor_dir, "NDSkillForce.edf", &ws.locale, &ws.reg);
    let target_nd_np = ws
        .locale_file("NDSkillForce")
        .and_then(|p| ws.open_file(&p).ok());
    let srv_np = open_server_tbl_if_present(ws, server_dir, domain.server_stem());

    let mut used_codes = ws
        .doc(&t_np)
        .and_then(|d| d.tables.get(ti))
        .map(collect_codes)
        .unwrap_or_default();
    if let Some(ref snp) = srv_np {
        if let Some(st) = ws.doc(snp).and_then(|d| d.tables.first()) {
            used_codes.extend(collect_codes(st));
        }
    }

    let c_code = find_col(dt, &["Code"]);
    let c_cls = find_col(dt, &["Class"]);
    let c_mast = find_col(dt, &["MastIndex"]);
    let c_lv = find_col(dt, &["Lv"]);
    let c_icon = find_col(dt, &["Icon"]);
    let c_dur = find_col(dt, &["ContEffSec1"]);
    let c_eng = find_col(dt, &["EngName", "Name"]);

    for sel in sels {
        if sel.donor_row >= dt.count() {
            continue;
        }
        let raw_code = read_cell(dt, sel.donor_row, c_code);
        let final_code = match sel.override_code.as_deref().map(str::trim) {
            Some(oc) if !oc.is_empty() && used_codes.insert(oc.to_ascii_lowercase()) => {
                oc.to_string()
            }
            _ => make_unique_code(&raw_code, sel.donor_row, &mut used_codes, "sk"),
        };

        let inline_name = read_cell(dt, sel.donor_row, c_eng);
        let (en_nd, fb_nd) = read_donor_nd_names(
            donor_nd_en.as_ref(),
            donor_nd_fb.as_ref(),
            ti,
            sel.donor_row,
            &inline_name,
        );
        let (_, auto_name) =
            sanitize_name(&en_nd, &fb_nd, domain.label(), sel.donor_row, ws.force_utf8_nd);
        let final_name = match sel.override_name.as_deref().map(str::trim) {
            Some(on) if !on.is_empty() => on.to_string(),
            _ => auto_name,
        };

        // 1. Client SkillForce.edf
        if let Some(tdoc) = ws.docs.get_mut(&t_np) {
            if let Ok(nr) = append_client_row_copy_cols(dt, sel.donor_row, tdoc, ti) {
                if let Some(cc) = find_col(&tdoc.tables[ti], &["Code"]) {
                    let _ = tdoc.set_cell(ti, nr, cc, &final_code);
                }
                if let Some(ec) = find_col(&tdoc.tables[ti], &["EngName"]) {
                    let _ = tdoc.set_cell(ti, nr, ec, &final_name);
                }
                if let Some(nc) = find_col(&tdoc.tables[ti], &["Name"]) {
                    let _ = tdoc.set_cell(ti, nr, nc, &final_name);
                }
                touched_client.insert("SkillForce.edf".into());
            }
        }

        // 2. Client NDSkillForce.edf
        if let Some(ref nd_np) = target_nd_np {
            if let Some(nd_doc) = ws.docs.get_mut(nd_np) {
                if ti < nd_doc.tables.len() {
                    let cnt = nd_doc.tables[ti].count();
                    if nd_doc.insert_rows(ti, cnt, 1, None).is_ok() {
                        let nr = nd_doc.tables[ti].count() - 1;
                        let _ = nd_doc.set_cell(ti, nr, 0, &final_name);
                        let desc_en = donor_nd_en
                            .as_ref()
                            .and_then(|d| d.tables.get(ti))
                            .map(|t| read_cell(t, sel.donor_row, find_col(t, &["Description"])))
                            .unwrap_or_default();
                        let desc = if !desc_en.is_empty() {
                            desc_en
                        } else {
                            donor_nd_fb
                                .as_ref()
                                .and_then(|d| d.tables.get(ti))
                                .map(|t| read_cell(t, sel.donor_row, find_col(t, &["Description"])))
                                .unwrap_or_default()
                        };
                        if !desc.is_empty() && (desc.is_ascii() || ws.force_utf8_nd) {
                            if let Some(dc) = find_col(&nd_doc.tables[ti], &["Description"]) {
                                let _ = nd_doc.set_cell(ti, nr, dc, &desc);
                            }
                        }
                        touched_client.insert("NDSkillForce.edf".into());
                    }
                }
            }
        }

        // 3. Server PotionItemEffect.dat / BulletItemEffect.dat / Skill.dat (+ *_str.dat)
        let srv_code = format_server_hex_code(domain, &final_code);
        if let Some(ref snp) = srv_np {
            let donor_srv_row = sel.donor_server_row.or_else(|| {
                let cls = read_cell(dt, sel.donor_row, c_cls);
                let mast = read_cell(dt, sel.donor_row, c_mast);
                let lv = read_cell(dt, sel.donor_row, c_lv).parse::<i32>().unwrap_or(0);
                let icon = read_cell(dt, sel.donor_row, c_icon);
                let dur = read_cell(dt, sel.donor_row, c_dur);
                ws.doc(snp)
                    .and_then(|d| d.tables.first())
                    .and_then(|st| find_nearest_skill_server_row(st, &cls, &mast, lv, &icon, &dur))
                    .map(|(r, _)| r)
            });

            if let Some(sdoc) = ws.docs.get_mut(snp) {
                let cnt = sdoc.tables[0].count();
                let tmpl = donor_srv_row.filter(|&r| r < cnt);
                if sdoc.insert_rows(0, cnt, 1, tmpl).is_ok() {
                    let nr = sdoc.tables[0].count() - 1;
                    copy_matching_named_cols(
                        dt,
                        sel.donor_row,
                        sdoc,
                        0,
                        nr,
                        &["Code", "EngName", "Name"],
                    );
                    if let Some(sc) = find_col(&sdoc.tables[0], &["Code"]) {
                        let _ = sdoc.set_cell(0, nr, sc, &srv_code);
                    }
                    if let Some(sc) = find_col(&sdoc.tables[0], &["EngName"]) {
                        let _ = sdoc.set_cell(0, nr, sc, &final_name);
                    }
                    if let Some(sc) = find_col(&sdoc.tables[0], &["Name"]) {
                        let _ = sdoc.set_cell(0, nr, sc, &final_name);
                    }
                    if let Some(fname) = snp.file_name().and_then(|n| n.to_str()) {
                        touched_server.insert(fname.to_string());
                    }
                }
            }
            append_server_str_row(
                ws,
                server_dir,
                domain.server_stem(),
                &srv_code,
                &final_name,
                touched_server,
            );
        }

        report.imported_count += 1;
        match domain {
            ExtendedDomain::PotionEffects => report.potion_effects_imported += 1,
            ExtendedDomain::BulletEffects => report.bullet_effects_imported += 1,
            ExtendedDomain::Skills => report.skills_imported += 1,
            _ => {}
        }
    }
}

#[allow(clippy::too_many_arguments)]
fn apply_timer_items(
    ws: &mut ParserWorkspace,
    donor_dir: &Path,
    target_client_dir: &Path,
    server_dir: Option<&Path>,
    sels: &[&ExtendedSelection],
    item_code_remap: &HashMap<String, String>,
    touched_client: &mut HashSet<String>,
    touched_server: &mut HashSet<String>,
    report: &mut ExtendedApplyReport,
) {
    let Ok(d_doc) = Document::open(&donor_dir.join("ItemTimer.edf"), &ws.reg) else {
        report.warnings.push("Failed to open donor ItemTimer.edf.".into());
        return;
    };
    let Some(dt) = d_doc.tables.first() else {
        return;
    };
    let Ok(t_np) = ws.open_file(&target_client_dir.join("ItemTimer.edf")) else {
        report.warnings.push("Target ItemTimer.edf not found.".into());
        return;
    };
    let srv_np = open_server_tbl_if_present(ws, server_dir, ExtendedDomain::TimerItems.server_stem());

    let mut existing_cli = HashSet::new();
    let mut used_codes = HashSet::new();
    if let Some(tt) = ws.doc(&t_np).and_then(|d| d.tables.first()) {
        let cc = find_col(tt, &["Code"]);
        let ic = find_col(tt, &["Item"]);
        for r in 0..tt.count() {
            let c = read_cell(tt, r, cc).to_ascii_lowercase();
            let it = read_cell(tt, r, ic).to_ascii_lowercase();
            if !c.is_empty() {
                used_codes.insert(c.clone());
            }
            existing_cli.insert((c, it));
        }
    }
    let mut existing_srv = HashSet::new();
    let mut existing_srv_items = HashSet::new();
    let mut used_srv_codes = HashSet::new();
    if let Some(ref snp) = srv_np {
        if let Some(st) = ws.doc(snp).and_then(|d| d.tables.first()) {
            let cc = find_col(st, &["Code"]);
            let ic = find_col(st, &["Item"]);
            for r in 0..st.count() {
                let c = read_cell(st, r, cc).to_ascii_lowercase();
                let it = read_cell(st, r, ic).to_ascii_lowercase();
                if !c.is_empty() {
                    used_srv_codes.insert(c.clone());
                }
                if !it.is_empty() {
                    existing_srv_items.insert(it.clone());
                }
                existing_srv.insert((c, it));
            }
        }
    }
    let valid_by_tbl = server_dir.map(|sd| load_valid_lend_server_item_codes(sd, &ws.reg));
    let all_valid_srv_codes: HashSet<String> = valid_by_tbl
        .as_ref()
        .map(|m| m.values().flat_map(|s| s.iter().cloned()).collect())
        .unwrap_or_default();

    let dc_code = find_col(dt, &["Code"]);
    let dc_item = find_col(dt, &["Item"]);

    for sel in sels {
        if sel.donor_row >= dt.count() {
            continue;
        }
        let raw_code = read_cell(dt, sel.donor_row, dc_code);
        let raw_item = read_cell(dt, sel.donor_row, dc_item);
        let final_item = item_code_remap
            .get(&raw_item.to_ascii_lowercase())
            .cloned()
            .unwrap_or_else(|| raw_item.clone());
        let final_code = match sel.override_code.as_deref().map(str::trim) {
            Some(oc) if !oc.is_empty() && !oc.starts_with('#') && oc.len() <= 7 => oc.to_string(),
            _ => {
                if !raw_code.is_empty()
                    && !raw_code.starts_with('#')
                    && raw_code.len() <= 7
                    && !used_codes.contains(&raw_code.to_ascii_lowercase())
                {
                    used_codes.insert(raw_code.to_ascii_lowercase());
                    raw_code.clone()
                } else {
                    make_unique_code(&raw_code, sel.donor_row, &mut used_codes, "tm")
                }
            }
        };
        let key = (
            final_code.to_ascii_lowercase(),
            final_item.to_ascii_lowercase(),
        );
        if !existing_cli.insert(key.clone()) {
            continue;
        }

        if let Some(tdoc) = ws.docs.get_mut(&t_np) {
            if let Ok(nr) = append_client_row_copy_cols(dt, sel.donor_row, tdoc, 0) {
                if let Some(cc) = find_col(&tdoc.tables[0], &["Code"]) {
                    let _ = tdoc.set_cell(0, nr, cc, &final_code);
                }
                if let Some(ic) = find_col(&tdoc.tables[0], &["Item"]) {
                    let _ = tdoc.set_cell(0, nr, ic, &final_item);
                }
                touched_client.insert("ItemTimer.edf".into());
            }
        }

        if let Some(ref snp) = srv_np {
            let decoded_srv_item = valid_by_tbl
                .as_ref()
                .and_then(|vmap| decode_store_item_hex(&raw_item, Some(vmap)))
                .or_else(|| decode_store_item_hex(&raw_item, None))
                .or_else(|| {
                    let low = raw_item.trim().to_ascii_lowercase();
                    (low.len() <= 7 && all_valid_srv_codes.contains(&low)).then_some(low)
                });
            let mapped_srv_item = decoded_srv_item.map(|d| {
                item_code_remap
                    .get(&d)
                    .map(|m| m.to_ascii_lowercase())
                    .unwrap_or(d)
            });

            if let Some(srv_item) = mapped_srv_item {
                if (all_valid_srv_codes.is_empty() || all_valid_srv_codes.contains(&srv_item))
                    && existing_srv_items.insert(srv_item.clone())
                {
                    let srv_code = if final_code.to_ascii_lowercase().starts_with("ti")
                        && final_code.len() <= 7
                        && used_srv_codes.insert(final_code.to_ascii_lowercase())
                    {
                        final_code.clone()
                    } else {
                        make_unique_code("ti", sel.donor_row, &mut used_srv_codes, "ti")
                    };
                    let srv_key = (srv_code.to_ascii_lowercase(), srv_item.clone());
                    if existing_srv.insert(srv_key) {
                        if let Some(sdoc) = ws.docs.get_mut(snp) {
                            let cnt = sdoc.tables[0].count();
                            let tmpl = (cnt > 0).then_some(cnt - 1);
                            if sdoc.insert_rows(0, cnt, 1, tmpl).is_ok() {
                                let nr = sdoc.tables[0].count() - 1;
                                copy_matching_named_cols(dt, sel.donor_row, sdoc, 0, nr, &["Code", "Item"]);
                                if let Some(cc) = find_col(&sdoc.tables[0], &["Code"]) {
                                    let _ = sdoc.set_cell(0, nr, cc, &srv_code);
                                }
                                if let Some(ic) = find_col(&sdoc.tables[0], &["Item"]) {
                                    let _ = sdoc.set_cell(0, nr, ic, &srv_item);
                                }
                                if let Some(fname) = snp.file_name().and_then(|n| n.to_str()) {
                                    touched_server.insert(fname.to_string());
                                }
                            }
                        }
                    }
                }
            }
        }

        report.timers_imported += 1;
        report.imported_count += 1;
    }
}

#[allow(clippy::too_many_arguments)]
fn apply_make_data(
    ws: &mut ParserWorkspace,
    donor_dir: &Path,
    target_client_dir: &Path,
    server_dir: Option<&Path>,
    sels: &[&ExtendedSelection],
    item_code_remap: &HashMap<String, String>,
    touched_client: &mut HashSet<String>,
    touched_server: &mut HashSet<String>,
    report: &mut ExtendedApplyReport,
) {
    let Ok(d_doc) = Document::open(&donor_dir.join("Item.edf"), &ws.reg) else {
        report.warnings.push("Failed to open donor Item.edf for MakeData.".into());
        return;
    };
    let Some(dt) = d_doc.tables.get(44) else {
        return;
    };
    let Ok(t_np) = ws.open_file(&target_client_dir.join("Item.edf")) else {
        report.warnings.push("Target Item.edf not found.".into());
        return;
    };
    let srv_np = open_server_tbl_if_present(ws, server_dir, ExtendedDomain::MakeData.server_stem());

    let mut used_codes = ws
        .doc(&t_np)
        .and_then(|d| d.tables.get(44))
        .map(collect_codes)
        .unwrap_or_default();
    if let Some(ref snp) = srv_np {
        if let Some(st) = ws.doc(snp).and_then(|d| d.tables.first()) {
            used_codes.extend(collect_codes(st));
        }
    }

    let c_code = find_col(dt, &["Code"]);
    let c_mast = find_col(dt, &["MakeMastery"]);
    let c_civ = find_col(dt, &["Civil"]);

    for sel in sels {
        if sel.donor_row >= dt.count() {
            continue;
        }
        let raw_code = read_cell(dt, sel.donor_row, c_code);
        let final_code = match sel.override_code.as_deref().map(str::trim) {
            Some(oc) if !oc.is_empty() && used_codes.insert(oc.to_ascii_lowercase()) => {
                oc.to_string()
            }
            _ => {
                if let Some(remapped) = item_code_remap.get(&raw_code.to_ascii_lowercase()) {
                    if used_codes.insert(remapped.to_ascii_lowercase()) {
                        remapped.clone()
                    } else {
                        make_unique_code(remapped, sel.donor_row, &mut used_codes, "mk")
                    }
                } else {
                    make_unique_code(&raw_code, sel.donor_row, &mut used_codes, "mk")
                }
            }
        };

        // 1. Client Item.edf table 44
        if let Some(tdoc) = ws.docs.get_mut(&t_np) {
            if tdoc.tables.len() > 44 {
                if let Ok(nr) = append_client_row_copy_cols(dt, sel.donor_row, tdoc, 44) {
                    if let Some(cc) = find_col(&tdoc.tables[44], &["Code"]) {
                        let _ = tdoc.set_cell(44, nr, cc, &final_code);
                    }
                    touched_client.insert("Item.edf".into());
                }
            }
        }

        // 2. Server ItemMakeData.dat
        if let Some(ref snp) = srv_np {
            let mast = read_cell(dt, sel.donor_row, c_mast);
            let civ = read_cell(dt, sel.donor_row, c_civ);
            let donor_srv_row = sel.donor_server_row.or_else(|| {
                ws.doc(snp)
                    .and_then(|d| d.tables.first())
                    .and_then(|st| find_nearest_makedata_server_row(st, &mast, &civ))
                    .map(|(r, _)| r)
            });

            if let Some(sdoc) = ws.docs.get_mut(snp) {
                let cnt = sdoc.tables[0].count();
                let tmpl = donor_srv_row.filter(|&r| r < cnt);
                if sdoc.insert_rows(0, cnt, 1, tmpl).is_ok() {
                    let nr = sdoc.tables[0].count() - 1;
                    if let Some(sc) = find_col(&sdoc.tables[0], &["Code"]) {
                        let _ = sdoc.set_cell(0, nr, sc, &final_code);
                    }
                    if let Some(sc) = find_col(&sdoc.tables[0], &["MakeMastery"]) {
                        if !mast.is_empty() {
                            let _ = sdoc.set_cell(0, nr, sc, &mast);
                        }
                    }
                    if let Some(sc) = find_col(&sdoc.tables[0], &["Civil"]) {
                        if !civ.is_empty() {
                            let _ = sdoc.set_cell(0, nr, sc, &civ);
                        }
                    }
                    for i in 1..=5 {
                        let mat_val = read_cell(
                            dt,
                            sel.donor_row,
                            find_col(dt, &[&format!("NeedCode{i}"), &format!("Mat{i}")]),
                        );
                        if !mat_val.is_empty() {
                            let mapped_mat = item_code_remap
                                .get(&mat_val.to_ascii_lowercase())
                                .cloned()
                                .unwrap_or(mat_val);
                            if let Some(mc) = find_col(&sdoc.tables[0], &[&format!("Mat{i}")]) {
                                let _ = sdoc.set_cell(0, nr, mc, &mapped_mat);
                            }
                        }
                        let dur_val = read_cell(
                            dt,
                            sel.donor_row,
                            find_col(dt, &[&format!("NeedNum{i}"), &format!("Dur{i}")]),
                        );
                        if !dur_val.is_empty() {
                            if let Some(dc) = find_col(&sdoc.tables[0], &[&format!("Dur{i}")]) {
                                let _ = sdoc.set_cell(0, nr, dc, &dur_val);
                            }
                        }
                    }
                    if let Some(oc) = find_col(&sdoc.tables[0], &["ItemOut1"]) {
                        let _ = sdoc.set_cell(0, nr, oc, &final_code);
                    }
                    if let Some(fname) = snp.file_name().and_then(|n| n.to_str()) {
                        touched_server.insert(fname.to_string());
                    }
                }
            }
        }

        report.make_data_imported += 1;
        report.imported_count += 1;
    }
}

#[allow(clippy::too_many_arguments)]
fn apply_monsters(
    ws: &mut ParserWorkspace,
    donor_dir: &Path,
    target_client_dir: &Path,
    server_dir: Option<&Path>,
    sels: &[&ExtendedSelection],
    monster_codes_for_res: &mut HashSet<String>,
    touched_client: &mut HashSet<String>,
    touched_server: &mut HashSet<String>,
    report: &mut ExtendedApplyReport,
) {
    let Ok(d_doc) = Document::open(&donor_dir.join("Character.edf"), &ws.reg) else {
        report.warnings.push("Failed to open donor Character.edf.".into());
        return;
    };
    let Some(dt) = d_doc.tables.get(2) else {
        return;
    };
    let Ok(t_np) = ws.open_file(&target_client_dir.join("Character.edf")) else {
        report.warnings.push("Target Character.edf not found.".into());
        return;
    };

    let (donor_nd_en, donor_nd_fb) =
        open_donor_nd_prefer_en(donor_dir, "NDCharacter.edf", &ws.locale, &ws.reg);
    let target_nd_np = ws
        .locale_file("NDCharacter")
        .and_then(|p| ws.open_file(&p).ok());
    let srv_np = open_server_tbl_if_present(ws, server_dir, ExtendedDomain::Monsters.server_stem());

    let mut used_codes = ws
        .doc(&t_np)
        .and_then(|d| d.tables.get(2))
        .map(collect_codes)
        .unwrap_or_default();
    if let Some(ref snp) = srv_np {
        if let Some(st) = ws.doc(snp).and_then(|d| d.tables.first()) {
            used_codes.extend(collect_codes(st));
        }
    }

    let c_code = find_col(dt, &["Code"]);
    let c_name = find_col(dt, &["Name"]);
    let c_grade = find_col(dt, &["MobGrade"]);
    let c_race = find_col(dt, &["RaceCode"]);
    let c_lv = find_col(dt, &["Level"]);

    for sel in sels {
        if sel.donor_row >= dt.count() {
            continue;
        }
        let raw_code = read_cell(dt, sel.donor_row, c_code);
        if !raw_code.is_empty() && raw_code != "00000000" {
            monster_codes_for_res.insert(raw_code.to_ascii_lowercase());
        }
        let final_code = match sel.override_code.as_deref().map(str::trim) {
            Some(oc) if !oc.is_empty() && used_codes.insert(oc.to_ascii_lowercase()) => {
                oc.to_string()
            }
            _ => make_unique_code(&raw_code, sel.donor_row, &mut used_codes, "mn"),
        };

        let inline_name = read_cell(dt, sel.donor_row, c_name);
        let (en_nd, fb_nd) = read_donor_nd_names(
            donor_nd_en.as_ref(),
            donor_nd_fb.as_ref(),
            2,
            sel.donor_row,
            &inline_name,
        );
        let (_, auto_name) =
            sanitize_name(&en_nd, &fb_nd, "Monster", sel.donor_row, ws.force_utf8_nd);
        let final_name = match sel.override_name.as_deref().map(str::trim) {
            Some(on) if !on.is_empty() => on.to_string(),
            _ => auto_name,
        };

        // 1. Client Character.edf table 2
        if let Some(tdoc) = ws.docs.get_mut(&t_np) {
            if tdoc.tables.len() > 2 {
                if let Ok(nr) = append_client_row_copy_cols(dt, sel.donor_row, tdoc, 2) {
                    if let Some(cc) = find_col(&tdoc.tables[2], &["Code"]) {
                        let _ = tdoc.set_cell(2, nr, cc, &final_code);
                    }
                    if let Some(nc) = find_col(&tdoc.tables[2], &["Name"]) {
                        let _ = tdoc.set_cell(2, nr, nc, &final_name);
                    }
                    touched_client.insert("Character.edf".into());
                }
            }
        }

        // 2. Client NDCharacter.edf table 2
        if let Some(ref nd_np) = target_nd_np {
            if let Some(nd_doc) = ws.docs.get_mut(nd_np) {
                if nd_doc.tables.len() > 2 {
                    let cnt = nd_doc.tables[2].count();
                    if nd_doc.insert_rows(2, cnt, 1, None).is_ok() {
                        let nr = nd_doc.tables[2].count() - 1;
                        let _ = nd_doc.set_cell(2, nr, 0, &final_name);
                        touched_client.insert("NDCharacter.edf".into());
                    }
                }
            }
        }

        // 3. Server MonsterCharacter.dat (+ MonsterCharacter_str.dat)
        let srv_code = format_server_hex_code(ExtendedDomain::Monsters, &final_code);
        if let Some(ref snp) = srv_np {
            let donor_srv_row = sel.donor_server_row.or_else(|| {
                let grade = read_cell(dt, sel.donor_row, c_grade);
                let race = read_cell(dt, sel.donor_row, c_race);
                let lv = read_cell(dt, sel.donor_row, c_lv).parse::<f32>().unwrap_or(0.0);
                ws.doc(snp)
                    .and_then(|d| d.tables.first())
                    .and_then(|st| find_nearest_monster_server_row(st, &grade, &race, lv))
                    .map(|(r, _)| r)
            });

            if let Some(sdoc) = ws.docs.get_mut(snp) {
                let cnt = sdoc.tables[0].count();
                let tmpl = donor_srv_row.filter(|&r| r < cnt);
                if sdoc.insert_rows(0, cnt, 1, tmpl).is_ok() {
                    let nr = sdoc.tables[0].count() - 1;
                    copy_matching_named_cols(
                        dt,
                        sel.donor_row,
                        sdoc,
                        0,
                        nr,
                        &["Code", "Name"],
                    );
                    if let Some(sc) = find_col(&sdoc.tables[0], &["Code"]) {
                        let _ = sdoc.set_cell(0, nr, sc, &srv_code);
                    }
                    if let Some(sc) = find_col(&sdoc.tables[0], &["Name"]) {
                        let _ = sdoc.set_cell(0, nr, sc, &final_name);
                    }
                    if let Some(fname) = snp.file_name().and_then(|n| n.to_str()) {
                        touched_server.insert(fname.to_string());
                    }
                }
            }
            append_server_str_row(
                ws,
                server_dir,
                ExtendedDomain::Monsters.server_stem(),
                &srv_code,
                &final_name,
                touched_server,
            );
        }

        report.monsters_imported += 1;
        report.imported_count += 1;
    }
}

// ---------------------------------------------------------------------------
// Monster Resource.edf merge & 3D Asset Copy (tables 3, 4, 5)
// ---------------------------------------------------------------------------

fn merge_monster_resources(
    ws: &mut ParserWorkspace,
    d_res: &Document,
    t_res_np: &Path,
    monster_codes: &HashSet<String>,
) -> usize {
    let Some(t_res) = ws.docs.get_mut(t_res_np) else {
        return 0;
    };
    let mut merged = 0usize;

    // Table 4: Monster Meshes -> match ID in monster_codes, collect transitive BoneID
    let mut bone_ids: HashSet<String> = HashSet::new();
    let mut mesh_ids: HashSet<String> = monster_codes.clone();

    if let (Some(dt), Some(tt)) = (d_res.tables.get(4), t_res.tables.get(4)) {
        if dt.row_size == tt.row_size {
            let mut existing_ids = HashSet::new();
            let tc_id = find_col(tt, &["ID", "Index", "Code"]);
            for r in 0..tt.count() {
                existing_ids.insert(read_cell(tt, r, tc_id).to_ascii_lowercase());
            }
            let dc_id = find_col(dt, &["ID", "Index", "Code"]);
            let dc_bone = find_col(dt, &["BoneID"]);
            let mut to_append = Vec::new();
            for r in 0..dt.count() {
                let id_v = read_cell(dt, r, dc_id).to_ascii_lowercase();
                if monster_codes.contains(&id_v) {
                    let b_v = read_cell(dt, r, dc_bone).to_ascii_lowercase();
                    if !b_v.is_empty() && b_v != "0" && b_v != "00000000" {
                        bone_ids.insert(b_v);
                    }
                    mesh_ids.insert(id_v.clone());
                    if existing_ids.insert(id_v) {
                        to_append.push(dt.row(r).to_vec());
                    }
                }
            }
            for raw in to_append {
                if t_res.append_raw_row(4, raw).is_ok() {
                    merged += 1;
                }
            }
        }
    }

    // Table 3: Monster Bones -> match ID in bone_ids or monster_codes
    if let (Some(dt), Some(tt)) = (d_res.tables.get(3), t_res.tables.get(3)) {
        if dt.row_size == tt.row_size {
            let mut existing_ids = HashSet::new();
            let tc_id = find_col(tt, &["ID", "Index", "Code", "BoneID"]);
            for r in 0..tt.count() {
                existing_ids.insert(read_cell(tt, r, tc_id).to_ascii_lowercase());
            }
            let dc_id = find_col(dt, &["ID", "Index", "Code", "BoneID"]);
            let mut to_append = Vec::new();
            for r in 0..dt.count() {
                let id_v = read_cell(dt, r, dc_id).to_ascii_lowercase();
                if (bone_ids.contains(&id_v) || monster_codes.contains(&id_v))
                    && existing_ids.insert(id_v)
                {
                    to_append.push(dt.row(r).to_vec());
                }
            }
            for raw in to_append {
                if t_res.append_raw_row(3, raw).is_ok() {
                    merged += 1;
                }
            }
        }
    }

    // Table 5: Monster Animations -> match ID in mesh_ids or Num in bone_ids
    if let (Some(dt), Some(tt)) = (d_res.tables.get(5), t_res.tables.get(5)) {
        if dt.row_size == tt.row_size {
            let mut existing_keys = HashSet::new();
            let tc_id = find_col(tt, &["ID", "Index", "Code"]);
            let tc_num = find_col(tt, &["Num", "BoneID"]);
            for r in 0..tt.count() {
                existing_keys.insert((
                    read_cell(tt, r, tc_id).to_ascii_lowercase(),
                    read_cell(tt, r, tc_num).to_ascii_lowercase(),
                ));
            }
            let dc_id = find_col(dt, &["ID", "Index", "Code"]);
            let dc_num = find_col(dt, &["Num", "BoneID"]);
            let mut to_append = Vec::new();
            for r in 0..dt.count() {
                let id_v = read_cell(dt, r, dc_id).to_ascii_lowercase();
                let num_v = read_cell(dt, r, dc_num).to_ascii_lowercase();
                let matches = (!id_v.is_empty() && mesh_ids.contains(&id_v))
                    || (!num_v.is_empty() && num_v != "0" && bone_ids.contains(&num_v));
                if matches && existing_keys.insert((id_v, num_v)) {
                    to_append.push(dt.row(r).to_vec());
                }
            }
            for raw in to_append {
                if t_res.append_raw_row(5, raw).is_ok() {
                    merged += 1;
                }
            }
        }
    }

    merged
}

fn resolve_ci_path(root: &Path, rel: &Path) -> Option<PathBuf> {
    let mut cur = root.to_path_buf();
    for comp in rel.components() {
        let name = comp.as_os_str().to_string_lossy();
        let direct = cur.join(&*name);
        if direct.exists() {
            cur = direct;
            continue;
        }
        let mut matched = None;
        if let Ok(rd) = std::fs::read_dir(&cur) {
            for entry in rd.flatten() {
                if entry
                    .file_name()
                    .to_string_lossy()
                    .eq_ignore_ascii_case(&name)
                {
                    matched = Some(entry.path());
                    break;
                }
            }
        }
        cur = matched?;
    }
    Some(cur)
}

fn copy_if_needed(src: &Path, dst: &Path) -> Result<bool, String> {
    if !src.is_file() {
        return Ok(false);
    }
    let src_len = std::fs::metadata(src)
        .map_err(|e| format!("Metadata error for {}: {e}", src.display()))?
        .len();
    if dst.is_file() {
        if let Ok(meta) = std::fs::metadata(dst) {
            if meta.len() == src_len {
                return Ok(false);
            }
        }
    }
    if let Some(parent) = dst.parent() {
        std::fs::create_dir_all(parent)
            .map_err(|e| format!("Failed to create dir {}: {e}", parent.display()))?;
    }
    std::fs::copy(src, dst)
        .map_err(|e| format!("Failed to copy {} -> {}: {e}", src.display(), dst.display()))?;
    Ok(true)
}

fn copy_monster_3d_assets(
    d_res: &Document,
    donor_root: &Path,
    target_root: &Path,
    monster_codes: &HashSet<String>,
    report: &mut ExtendedApplyReport,
) {
    let mut bone_ids = HashSet::new();
    let mut asset_rows: Vec<(usize, usize)> = Vec::new();

    if let Some(dt) = d_res.tables.get(4) {
        let c_id = find_col(dt, &["ID", "Index", "Code"]);
        let c_bone = find_col(dt, &["BoneID"]);
        for r in 0..dt.count() {
            let id_v = read_cell(dt, r, c_id).to_ascii_lowercase();
            if monster_codes.contains(&id_v) {
                asset_rows.push((4, r));
                let b_v = read_cell(dt, r, c_bone).to_ascii_lowercase();
                if !b_v.is_empty() && b_v != "0" && b_v != "00000000" {
                    bone_ids.insert(b_v);
                }
            }
        }
    }
    if let Some(dt) = d_res.tables.get(3) {
        let c_id = find_col(dt, &["ID", "Index", "Code", "BoneID"]);
        for r in 0..dt.count() {
            let id_v = read_cell(dt, r, c_id).to_ascii_lowercase();
            if bone_ids.contains(&id_v) || monster_codes.contains(&id_v) {
                asset_rows.push((3, r));
            }
        }
    }
    if let Some(dt) = d_res.tables.get(5) {
        let c_id = find_col(dt, &["ID", "Index", "Code"]);
        let c_num = find_col(dt, &["Num", "BoneID"]);
        for r in 0..dt.count() {
            let id_v = read_cell(dt, r, c_id).to_ascii_lowercase();
            let num_v = read_cell(dt, r, c_num).to_ascii_lowercase();
            if monster_codes.contains(&id_v) || (!num_v.is_empty() && bone_ids.contains(&num_v)) {
                asset_rows.push((5, r));
            }
        }
    }

    for (ti, r) in asset_rows {
        let Some(dt) = d_res.tables.get(ti) else {
            continue;
        };
        let rel_dir = normalize_rf_rel_path(&read_cell(dt, r, find_col(dt, &["PathName"])));
        let file_name = read_cell(dt, r, find_col(dt, &["FileName"]));
        let bbox_name = read_cell(dt, r, find_col(dt, &["BBoxName"]));
        let tex_path = read_cell(dt, r, find_col(dt, &["TexturePath"]));

        if !file_name.is_empty() {
            let rel_file = rel_dir.join(&file_name);
            if let Some(src_file) = resolve_ci_path(donor_root, &rel_file) {
                match copy_if_needed(&src_file, &target_root.join(&rel_file)) {
                    Ok(true) => report.mesh_files_copied += 1,
                    Ok(false) => {}
                    Err(e) => report.warnings.push(e),
                }
                let lower = file_name.to_ascii_lowercase();
                if lower.ends_with(".msh") || lower.ends_with(".r3m") {
                    if let Ok(bytes) = std::fs::read(&src_file) {
                        let tex_rel = normalize_rf_rel_path(&tex_path);
                        if let Some(d_tex_dir) = resolve_ci_path(donor_root, &tex_rel) {
                            for tex_name in extract_texture_filenames_from_bytes(&bytes) {
                                if let Some(src_tex) = resolve_ci_path(&d_tex_dir, Path::new(&tex_name)) {
                                    let out_name = src_tex
                                        .file_name()
                                        .unwrap_or_else(|| std::ffi::OsStr::new(&tex_name));
                                    let dst_tex = target_root.join(&tex_rel).join(out_name);
                                    match copy_if_needed(&src_tex, &dst_tex) {
                                        Ok(true) => report.texture_files_copied += 1,
                                        Ok(false) => {}
                                        Err(e) => report.warnings.push(e),
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
        if !bbox_name.is_empty() {
            let rel_bbox = rel_dir.join(&bbox_name);
            if let Some(src_bbox) = resolve_ci_path(donor_root, &rel_bbox) {
                match copy_if_needed(&src_bbox, &target_root.join(&rel_bbox)) {
                    Ok(true) => report.mesh_files_copied += 1,
                    Ok(false) => {}
                    Err(e) => report.warnings.push(e),
                }
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Linked Extended Sync for Item Imports
// ---------------------------------------------------------------------------

pub fn sync_linked_extended_for_items(
    ws: &mut ParserWorkspace,
    donor_dir: &Path,
    code_remap: &HashMap<String, String>,
    effect_codes: &HashSet<String>,
    sync_timers: bool,
    sync_effects: bool,
    sync_make_data: bool,
) -> (usize, usize, usize) {
    let Some(target_client_dir) = ws.client_dir() else {
        return (0, 0, 0);
    };
    let server_dir = ws.server_dir();

    let mut report = ExtendedApplyReport::default();
    let mut touched_client = HashSet::new();
    let mut touched_server = HashSet::new();

    if sync_timers && !code_remap.is_empty() {
        if let Ok(d_doc) = Document::open(&donor_dir.join("ItemTimer.edf"), &ws.reg) {
            if let Some(dt) = d_doc.tables.first() {
                let c_item = find_col(dt, &["Item"]);
                let sels: Vec<ExtendedSelection> = (0..dt.count())
                    .filter(|&r| {
                        let it = read_cell(dt, r, c_item).to_ascii_lowercase();
                        let decoded = decode_store_item_hex(&it, None).unwrap_or(it);
                        !decoded.is_empty() && code_remap.contains_key(&decoded)
                    })
                    .map(|r| ExtendedSelection {
                        domain: ExtendedDomain::TimerItems,
                        donor_row: r,
                        override_code: None,
                        override_name: None,
                        donor_server_row: None,
                    })
                    .collect();
                let refs: Vec<&ExtendedSelection> = sels.iter().collect();
                if !refs.is_empty() {
                    apply_timer_items(
                        ws,
                        donor_dir,
                        &target_client_dir,
                        server_dir.as_deref(),
                        &refs,
                        code_remap,
                        &mut touched_client,
                        &mut touched_server,
                        &mut report,
                    );
                }
            }
        }
    }

    if sync_effects && !effect_codes.is_empty() {
        if let Ok(d_doc) = Document::open(&donor_dir.join("SkillForce.edf"), &ws.reg) {
            let eff_lower: HashSet<String> = effect_codes
                .iter()
                .map(|s| s.to_ascii_lowercase())
                .collect();
            for domain in [ExtendedDomain::PotionEffects, ExtendedDomain::BulletEffects] {
                let Some(ti) = domain.skillforce_table() else {
                    continue;
                };
                if let Some(dt) = d_doc.tables.get(ti) {
                    let c_code = find_col(dt, &["Code"]);
                    let existing = ws
                        .open_file(&target_client_dir.join("SkillForce.edf"))
                        .ok()
                        .and_then(|np| ws.doc(&np))
                        .and_then(|d| d.tables.get(ti))
                        .map(collect_codes)
                        .unwrap_or_default();
                    let sels: Vec<ExtendedSelection> = (0..dt.count())
                        .filter(|&r| {
                            let c = read_cell(dt, r, c_code).to_ascii_lowercase();
                            !c.is_empty() && eff_lower.contains(&c) && !existing.contains(&c)
                        })
                        .map(|r| ExtendedSelection {
                            domain,
                            donor_row: r,
                            override_code: None,
                            override_name: None,
                            donor_server_row: None,
                        })
                        .collect();
                    let refs: Vec<&ExtendedSelection> = sels.iter().collect();
                    if !refs.is_empty() {
                        apply_skillforce_domain(
                            ws,
                            domain,
                            donor_dir,
                            &target_client_dir,
                            server_dir.as_deref(),
                            &refs,
                            &mut touched_client,
                            &mut touched_server,
                            &mut report,
                        );
                    }
                }
            }
        }
    }

    if sync_make_data && !code_remap.is_empty() {
        if let Ok(d_doc) = Document::open(&donor_dir.join("Item.edf"), &ws.reg) {
            if let Some(dt) = d_doc.tables.get(44) {
                let c_code = find_col(dt, &["Code"]);
                let sels: Vec<ExtendedSelection> = (0..dt.count())
                    .filter(|&r| {
                        let c = read_cell(dt, r, c_code).to_ascii_lowercase();
                        !c.is_empty() && code_remap.contains_key(&c)
                    })
                    .map(|r| ExtendedSelection {
                        domain: ExtendedDomain::MakeData,
                        donor_row: r,
                        override_code: None,
                        override_name: None,
                        donor_server_row: None,
                    })
                    .collect();
                let refs: Vec<&ExtendedSelection> = sels.iter().collect();
                if !refs.is_empty() {
                    apply_make_data(
                        ws,
                        donor_dir,
                        &target_client_dir,
                        server_dir.as_deref(),
                        &refs,
                        code_remap,
                        &mut touched_client,
                        &mut touched_server,
                        &mut report,
                    );
                }
            }
        }
    }

    let effects_imported = report.potion_effects_imported + report.bullet_effects_imported;
    (
        report.timers_imported,
        effects_imported,
        report.make_data_imported,
    )
}
