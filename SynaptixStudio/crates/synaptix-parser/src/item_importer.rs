//! Cross-version item importer: replicates selected RF 4.55 items from a
//! client-only DataTable folder (`Item.edf` + `NDItem.edf` + optional
//! `Resource.edf`) into an AoP 4.15 workspace (Client `Item.edf`, Client
//! `<locale>/NDItem.edf`, and Server `Script/<Table>.dat` + `*_str.dat`).

use std::collections::{HashMap, HashSet};
use std::path::{Path, PathBuf};

use synaptix_sprite::item_atlas::{
    compare_icon_slot_equal, open_item_spr_lazy, parse_model_hex, patch_item_icons,
    resolve_item_icon_sheet, resolve_slot_in_doc,
};

use crate::doc::{Document, Table};
use crate::item_version::{convert_item_row_455_to_415, detect_item_version, ItemFormatVersion};
use crate::workspace::ParserWorkspace;

struct TableSpec {
    idx: usize,
    server_stem: &'static str,
    advisory: Option<&'static str>,
}

const TABLE_SPECS: &[TableSpec] = &[
    TableSpec { idx: 0, server_stem: "FaceItem", advisory: None },
    TableSpec { idx: 1, server_stem: "UpperItem", advisory: None },
    TableSpec { idx: 2, server_stem: "LowerItem", advisory: None },
    TableSpec { idx: 3, server_stem: "GauntletItem", advisory: None },
    TableSpec { idx: 4, server_stem: "ShoeItem", advisory: None },
    TableSpec { idx: 5, server_stem: "HelmetItem", advisory: None },
    TableSpec { idx: 6, server_stem: "WeaponItem", advisory: None },
    TableSpec { idx: 7, server_stem: "shielDItem", advisory: None },
    TableSpec { idx: 8, server_stem: "cloaKItem", advisory: None },
    TableSpec { idx: 9, server_stem: "rIngItem", advisory: None },
    TableSpec { idx: 10, server_stem: "AmuletItem", advisory: None },
    TableSpec { idx: 11, server_stem: "BulletItem", advisory: None },
    TableSpec { idx: 12, server_stem: "MakeToolItem", advisory: None },
    TableSpec {
        idx: 13,
        server_stem: "PotionItem",
        advisory: Some("Verify EffCode exists in server PotionItemEffect.dat."),
    },
    TableSpec { idx: 14, server_stem: "bagItem", advisory: None },
    TableSpec { idx: 15, server_stem: "baTteryItem", advisory: None },
    TableSpec { idx: 16, server_stem: "OreItem", advisory: None },
    TableSpec { idx: 17, server_stem: "ResourceItem", advisory: None },
    TableSpec { idx: 18, server_stem: "forCeItem", advisory: None },
    TableSpec { idx: 19, server_stem: "UnitkeyItem", advisory: None },
    TableSpec { idx: 20, server_stem: "bootYItem", advisory: None },
    TableSpec { idx: 21, server_stem: "MAPItem", advisory: None },
    TableSpec { idx: 22, server_stem: "TOWNItem", advisory: None },
    TableSpec { idx: 23, server_stem: "BattleDungeonItem", advisory: None },
    TableSpec { idx: 24, server_stem: "AnimusItem", advisory: None },
    TableSpec { idx: 25, server_stem: "GuardTowerItem", advisory: None },
    TableSpec { idx: 26, server_stem: "TrapItem", advisory: None },
    TableSpec { idx: 27, server_stem: "SiegeKitItem", advisory: None },
    TableSpec { idx: 28, server_stem: "TicketItem", advisory: None },
    TableSpec { idx: 29, server_stem: "EventItem", advisory: None },
    TableSpec { idx: 30, server_stem: "RecoveryItem", advisory: None },
    TableSpec {
        idx: 31,
        server_stem: "BoxItem",
        advisory: Some("Box drop contents (BoxItemOut.dat) are server-only and must be configured separately."),
    },
    TableSpec { idx: 32, server_stem: "FireCracker", advisory: None },
    TableSpec { idx: 33, server_stem: "UNmannedminer", advisory: None },
    TableSpec { idx: 34, server_stem: "RadarItem", advisory: None },
    TableSpec { idx: 35, server_stem: "NPCLinkItem", advisory: None },
    TableSpec { idx: 36, server_stem: "CouponItem", advisory: None },
    TableSpec { idx: 37, server_stem: "UnitHead", advisory: None },
    TableSpec { idx: 38, server_stem: "UnitUpper", advisory: None },
    TableSpec { idx: 39, server_stem: "UnitLower", advisory: None },
    TableSpec { idx: 40, server_stem: "UnitArms", advisory: None },
    TableSpec { idx: 41, server_stem: "UnitShoulder", advisory: None },
    TableSpec { idx: 42, server_stem: "UnitBack", advisory: None },
    TableSpec { idx: 43, server_stem: "UnitBullet", advisory: None },
];

fn table_spec(idx: usize) -> Option<&'static TableSpec> {
    TABLE_SPECS.iter().find(|s| s.idx == idx)
}

#[derive(Clone, Debug)]
pub struct DonorCategorySummary {
    pub table_idx: usize,
    pub table_name: String,
    pub target_rows: usize,
    pub donor_rows: usize,
    pub new_count: usize,
    pub has_server_dat: bool,
    pub advisory: Option<String>,
}

#[derive(Clone, Debug, Default)]
pub struct ImportOptions {
    pub merge_resource_edf: bool,
    pub copy_3d_assets: bool,
    pub patch_sprite_icons: bool,
    pub import_set_effects: bool,
    pub import_combines: bool,
    pub import_stores: bool,
    pub import_timers: bool,
    pub import_effects: bool,
    pub import_make_data: bool,
    pub target_client_root: Option<PathBuf>,
    pub base_target_item_spr: Option<PathBuf>,
}

const DEFAULT_BASE_ITEM_SPR_FALLBACK: &str =
    r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Client\SpriteImage\common\item.spr";

/// Strips the Windows `\\?\` or `\\?\UNC\` verbatim prefix for clean UI display & path handling.
pub fn strip_win_verbatim(p: &Path) -> PathBuf {
    let s = p.to_string_lossy();
    if let Some(rest) = s.strip_prefix(r"\\?\UNC\") {
        PathBuf::from(format!(r"\\{rest}"))
    } else if let Some(rest) = s.strip_prefix(r"\\?\") {
        PathBuf::from(rest)
    } else {
        p.to_path_buf()
    }
}

/// Returns the parent Client directory of a `DataTable` folder if it exists.
pub fn resolve_client_root(datatable_dir: &Path) -> Option<PathBuf> {
    datatable_dir
        .parent()
        .filter(|p| p.is_dir())
        .map(strip_win_verbatim)
}

/// Locates `item.spr` under `SpriteImage/common/item.spr`, `SpriteImage/item.spr`,
/// or `SpriteImage/en-ph/item.spr`.
pub fn find_item_spr(client_root: &Path) -> Option<PathBuf> {
    let candidates = [
        client_root.join("SpriteImage").join("common").join("item.spr"),
        client_root.join("SpriteImage").join("item.spr"),
        client_root.join("SpriteImage").join("en-ph").join("item.spr"),
    ];
    candidates.into_iter().find(|p| p.is_file()).map(|p| strip_win_verbatim(&p))
}

/// Checks `target_client_root` first, then falls back to the default AoP 4.15 `item.spr`.
pub fn detect_default_base_item_spr(target_client_root: Option<&Path>) -> Option<PathBuf> {
    if let Some(root) = target_client_root {
        if let Some(p) = find_item_spr(root) {
            return Some(p);
        }
    }
    let fallback = Path::new(DEFAULT_BASE_ITEM_SPR_FALLBACK);
    if fallback.is_file() {
        return Some(strip_win_verbatim(fallback));
    }
    None
}

/// Normalizes an RF relative path (e.g. `.\CHARACTER\PLAYER\MESH\`) into a clean `PathBuf`.
pub fn normalize_rf_rel_path(raw: &str) -> PathBuf {
    let mut out = PathBuf::new();
    for seg in raw.trim().split(['\\', '/']) {
        let s = seg.trim();
        if s.is_empty() || s == "." || s == ".." {
            continue;
        }
        out.push(s);
    }
    out
}

/// Extracts unique embedded ASCII texture filenames ending in `.dds`, `.tga`, `.bmp`,
/// `.r3t`, or `.tex` (case-insensitive) from raw `.msh`/`.r3m` bytes.
pub fn extract_texture_filenames_from_bytes(bytes: &[u8]) -> Vec<String> {
    const EXTS: &[&str] = &[".dds", ".tga", ".bmp", ".r3t", ".tex"];
    let mut out = Vec::new();
    let mut seen = HashSet::new();
    let mut start: Option<usize> = None;

    for (i, &b) in bytes.iter().enumerate() {
        let valid = b.is_ascii_alphanumeric() || matches!(b, b'_' | b'.' | b'-');
        if valid {
            if start.is_none() {
                start = Some(i);
            }
        } else if let Some(s) = start.take() {
            if i - s > 4 {
                if let Ok(name) = std::str::from_utf8(&bytes[s..i]) {
                    let lower = name.to_ascii_lowercase();
                    if EXTS.iter().any(|ext| lower.ends_with(ext)) && seen.insert(lower) {
                        out.push(name.to_string());
                    }
                }
            }
        }
    }
    if let Some(s) = start {
        if bytes.len() - s > 4 {
            if let Ok(name) = std::str::from_utf8(&bytes[s..]) {
                let lower = name.to_ascii_lowercase();
                if EXTS.iter().any(|ext| lower.ends_with(ext)) && seen.insert(lower) {
                    out.push(name.to_string());
                }
            }
        }
    }
    out
}

#[derive(Clone, Debug)]
pub struct DonorItemCandidate {
    pub table_idx: usize,
    pub donor_row: usize,
    pub code: String,
    pub suggested_code: String,
    pub source_name: String,
    pub target_name: String,
    pub description: String,
    pub model_hex: String,
    pub icon_id: String,
    pub level_lim: String,
    pub grade: String,
    pub civil: String,
    pub model_in_target_resource: bool,
    pub auto_donor_row: Option<usize>,
    pub auto_donor_label: String,
    pub icon_in_target_spr: bool,
    pub icon_sheet: Option<usize>,
    pub icon_local_idx: Option<u32>,
    pub mesh_asset_count: usize,
}

#[derive(Clone, Debug)]
pub struct DonorScanResult {
    pub donor_dir: PathBuf,
    pub donor_version: ItemFormatVersion,
    pub categories: Vec<DonorCategorySummary>,
    pub candidates: Vec<DonorItemCandidate>,
    pub donor_has_resource_edf: bool,
    pub donor_client_root: Option<PathBuf>,
    pub donor_item_spr: Option<PathBuf>,
    pub target_item_spr: Option<PathBuf>,
    pub new_icon_count: usize,
    pub new_model_count: usize,
}

#[derive(Clone, Debug)]
pub struct ImportSelection {
    pub table_idx: usize,
    pub donor_row: usize,
    pub override_code: Option<String>,
    pub override_name: Option<String>,
    pub donor_server_row: Option<usize>,
}

#[derive(Clone, Debug, Default)]
pub struct ImportApplyReport {
    pub imported_items: usize,
    pub client_tables_updated: usize,
    pub server_files_updated: Vec<String>,
    pub nditem_names_added: usize,
    pub nditem_descs_added: usize,
    pub resources_merged: usize,
    pub warnings: Vec<String>,
    pub bones_merged: usize,
    pub animations_merged: usize,
    pub mesh_files_copied: usize,
    pub texture_files_copied: usize,
    pub icons_patched: usize,
    pub icon_sheets_expanded: usize,
    pub icon_sheets_appended: usize,
    pub patched_spr_paths: Vec<PathBuf>,
    pub set_effects_imported: usize,
    pub combines_imported: usize,
    pub store_entries_added: usize,
    pub timers_imported: usize,
    pub effects_imported: usize,
    pub make_data_imported: usize,
}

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

fn open_donor_nditem(donor_dir: &Path, ws_locale: &str, reg: &crate::schema::Registry) -> Option<Document> {
    let mut cands = Vec::new();
    for loc in [ws_locale, "zh-tw", "ko-kr", "en-ph", "en-id", "ru-ru"] {
        cands.push(donor_dir.join(loc).join("NDItem.edf"));
    }
    cands.push(donor_dir.join("NDItem.edf"));

    let mut best: Option<Document> = None;
    let mut best_weapons = 0usize;
    for p in cands {
        if !p.is_file() {
            continue;
        }
        if let Ok(doc) = Document::open(&p, reg) {
            let w_cnt = doc.tables.get(6).map(|t| t.count()).unwrap_or(0);
            if best.is_none() || w_cnt > best_weapons {
                best_weapons = w_cnt;
                best = Some(doc);
            }
        }
    }
    best
}

fn open_donor_en_nditem(donor_dir: &Path, reg: &crate::schema::Registry) -> Option<Document> {
    for loc in ["en-ph", "en-id", "en-gb", "en-us"] {
        let p = donor_dir.join(loc).join("NDItem.edf");
        if p.is_file() {
            if let Ok(doc) = Document::open(&p, reg) {
                return Some(doc);
            }
        }
    }
    None
}

fn collect_resource_ids(doc: &Document) -> HashSet<String> {
    let mut ids = HashSet::new();
    for t in &doc.tables {
        let Some(c) = find_col(t, &["Index", "ID", "Code", "MeshID", "BoneID"]) else {
            continue;
        };
        for r in 0..t.count() {
            let v = read_cell(t, r, Some(c)).to_ascii_lowercase();
            if !v.is_empty() && v != "0" && v != "00000000" {
                ids.insert(v);
            }
        }
    }
    ids
}

struct ServerMatchEntry {
    row: usize,
    code: String,
    name: String,
    wtype: String,
    subtype: String,
    civil: String,
    expert1: String,
    grade: String,
    iscash: String,
    level: i32,
}

struct ServerDonorIndex {
    entries: Vec<ServerMatchEntry>,
    used_codes: HashSet<String>,
}

impl ServerDonorIndex {
    fn from_table(t: &Table) -> Self {
        let c_code = find_col(t, &["Code"]);
        let c_name = find_col(t, &["Name"]);
        let c_type = find_col(t, &["Type"]);
        let c_sub = find_col(t, &["SubType"]);
        let c_civil = find_col(t, &["Civil"]);
        let c_exp = find_col(t, &["ExpertID1"]);
        let c_grade = find_col(t, &["Grade", "ItemGrade"]);
        let c_cash = find_col(t, &["IsCash"]);
        let c_lvl = find_col(t, &["LevelLim", "LvLim"]);

        let mut entries = Vec::with_capacity(t.count());
        let mut used_codes = HashSet::with_capacity(t.count() * 2);
        for r in 0..t.count() {
            let code = read_cell(t, r, c_code);
            if !code.is_empty() {
                used_codes.insert(code.to_ascii_lowercase());
            }
            entries.push(ServerMatchEntry {
                row: r,
                code,
                name: read_cell(t, r, c_name),
                wtype: read_cell(t, r, c_type),
                subtype: read_cell(t, r, c_sub),
                civil: read_cell(t, r, c_civil),
                expert1: read_cell(t, r, c_exp),
                grade: read_cell(t, r, c_grade),
                iscash: read_cell(t, r, c_cash),
                level: read_cell(t, r, c_lvl).parse::<i32>().unwrap_or(0),
            });
        }
        Self { entries, used_codes }
    }

    fn best_match(
        &self,
        wtype: &str,
        subtype: &str,
        civil: &str,
        expert1: &str,
        grade: &str,
        iscash: &str,
        level: i32,
    ) -> Option<&ServerMatchEntry> {
        self.entries
            .iter()
            .max_by_key(|e| {
                let mut score: i32 = 0;
                if !wtype.is_empty() && e.wtype == wtype {
                    score += 100;
                }
                if !subtype.is_empty() && e.subtype == subtype {
                    score += 60;
                }
                if !civil.is_empty() && e.civil == civil {
                    score += 40;
                }
                if !expert1.is_empty() && e.expert1 == expert1 {
                    score += 30;
                }
                if !grade.is_empty() && e.grade == grade {
                    score += 25;
                }
                if !iscash.is_empty() && e.iscash == iscash {
                    score += 20;
                }
                score += (20 - (e.level - level).abs()).max(0);
                score
            })
    }
}

fn make_unique_code(
    raw_code: &str,
    donor_row: usize,
    used_codes: &mut HashSet<String>,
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
        "ix".to_string()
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

fn sanitize_for_ascii_or_keep(src: &str, en_fallback: &str, table_name: &str, donor_row: usize, allow_utf8: bool) -> String {
    if !en_fallback.is_empty() && en_fallback.is_ascii() {
        return en_fallback.to_string();
    }
    if src.is_ascii() && !src.is_empty() {
        return src.to_string();
    }
    if allow_utf8 && !src.is_empty() {
        return src.to_string();
    }
    format!("RF455 {table_name} #{donor_row}")
}

struct DonorResourceRef {
    table_idx: usize,
    file_name: String,
    bbox_name: String,
    bone_id: String,
}

fn index_donor_resources(
    doc: &Document,
) -> (
    HashMap<String, Vec<DonorResourceRef>>,
    HashMap<(usize, String), bool>,
) {
    let mut by_id: HashMap<String, Vec<DonorResourceRef>> = HashMap::new();
    let mut has_file_by_tbl_id: HashMap<(usize, String), bool> = HashMap::new();

    for (ti, t) in doc.tables.iter().enumerate() {
        let Some(c_id) = find_col(t, &["Index", "ID", "Code", "MeshID", "BoneID"]) else {
            continue;
        };
        let c_file = find_col(t, &["FileName"]);
        let c_bbox = find_col(t, &["BBoxName"]);
        let c_bone = find_col(t, &["BoneID"]);

        for r in 0..t.count() {
            let id_val = read_cell(t, r, Some(c_id)).to_ascii_lowercase();
            if id_val.is_empty() || id_val == "0" || id_val == "00000000" {
                continue;
            }
            let file_name = read_cell(t, r, c_file);
            has_file_by_tbl_id.insert((ti, id_val.clone()), !file_name.is_empty());
            by_id.entry(id_val).or_default().push(DonorResourceRef {
                table_idx: ti,
                file_name,
                bbox_name: read_cell(t, r, c_bbox),
                bone_id: read_cell(t, r, c_bone),
            });
        }
    }

    (by_id, has_file_by_tbl_id)
}

fn resolve_case_insensitive_path(root: &Path, rel: &Path) -> Option<PathBuf> {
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

fn copy_asset_if_needed(src: &Path, dst: &Path) -> Result<bool, String> {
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

fn find_donor_texture_file(donor_tex_dir: &Path, tex_name: &str) -> Option<PathBuf> {
    let exact = resolve_case_insensitive_path(donor_tex_dir, Path::new(tex_name));
    if exact.as_ref().is_some_and(|p| p.is_file()) {
        return exact;
    }
    let stem = Path::new(tex_name).file_stem()?.to_str()?;
    for ext in [".dds", ".r3t", ".tga", ".bmp", ".tex"] {
        let cand_name = format!("{stem}{ext}");
        if let Some(p) = resolve_case_insensitive_path(donor_tex_dir, Path::new(&cand_name)) {
            if p.is_file() {
                return Some(p);
            }
        }
    }
    None
}

/// Scans `donor_dir` (e.g. TW 4.55 `DataTable`) against the open AoP 4.15
/// workspace and computes per-category diffs, unique codes, resource coverage,
/// sprite icon coverage, and nearest-neighbor AoP 4.15 Server donor matches.
pub fn scan_donor_diff(
    ws: &mut ParserWorkspace,
    donor_dir: &Path,
) -> Result<DonorScanResult, String> {
    let donor_item_path = donor_dir.join("Item.edf");
    if !donor_item_path.is_file() {
        return Err(format!("Donor Item.edf not found in {}", donor_dir.display()));
    }
    let donor_item = Document::open(&donor_item_path, &ws.reg)?;
    let donor_version = detect_item_version(&donor_item)
        .ok_or_else(|| "Selected donor file is not a valid Item.edf".to_string())?;

    let target_client_dir = ws
        .client_dir()
        .ok_or_else(|| "Target workspace has no Client DataTable directory".to_string())?;
    let target_item_path = target_client_dir.join("Item.edf");
    if !target_item_path.is_file() {
        return Err("Target AoP 4.15 workspace is missing Item.edf".into());
    }
    let target_item_np = ws.open_file(&target_item_path)?;

    let donor_nd = open_donor_nditem(donor_dir, &ws.locale, &ws.reg);
    let donor_nd_en = open_donor_en_nditem(donor_dir, &ws.reg);

    let donor_res_path = donor_dir.join("Resource.edf");
    let donor_has_resource_edf = donor_res_path.is_file();
    let (donor_res_by_id, donor_res_has_file) = if donor_has_resource_edf {
        Document::open(&donor_res_path, &ws.reg)
            .map(|d| index_donor_resources(&d))
            .unwrap_or_default()
    } else {
        (HashMap::new(), HashMap::new())
    };

    let target_res_path = target_client_dir.join("Resource.edf");
    let target_res_ids = if target_res_path.is_file() {
        ws.open_file(&target_res_path)
            .ok()
            .and_then(|p| ws.doc(&p))
            .map(collect_resource_ids)
            .unwrap_or_default()
    } else {
        HashSet::new()
    };

    let donor_client_root = resolve_client_root(donor_dir);
    let target_client_root = resolve_client_root(&target_client_dir);
    let donor_item_spr = donor_client_root.as_deref().and_then(find_item_spr);
    let target_item_spr = detect_default_base_item_spr(target_client_root.as_deref());

    let donor_spr_doc = donor_item_spr
        .as_deref()
        .and_then(|p| open_item_spr_lazy(p).ok());
    let target_spr_doc = target_item_spr
        .as_deref()
        .and_then(|p| open_item_spr_lazy(p).ok());

    let server_dir = ws.server_dir();
    let mut categories = Vec::new();
    let mut candidates = Vec::new();
    let mut new_icon_count = 0usize;
    let mut new_model_count = 0usize;

    for spec in TABLE_SPECS {
        let Some(dt) = donor_item.tables.get(spec.idx) else {
            continue;
        };
        let (target_rows, tt_name, mut fallback_codes) = {
            let Some(tt) = ws.doc(&target_item_np).and_then(|d| d.tables.get(spec.idx)) else {
                continue;
            };
            let tr = tt.count();
            let tname = tt.name.clone();
            let mut fc = HashSet::new();
            let c_tcode = find_col(tt, &["Code"]);
            for r in 0..tr {
                let c = read_cell(tt, r, c_tcode);
                if !c.is_empty() {
                    fc.insert(c.to_ascii_lowercase());
                }
            }
            (tr, tname, fc)
        };
        let donor_rows = dt.count();
        let new_count = donor_rows.saturating_sub(target_rows);

        let srv_path = server_dir
            .as_deref()
            .and_then(|sd| resolve_server_file(sd, spec.server_stem, ".dat"));
        let has_server_dat = srv_path.is_some();

        categories.push(DonorCategorySummary {
            table_idx: spec.idx,
            table_name: tt_name.clone(),
            target_rows,
            donor_rows,
            new_count,
            has_server_dat,
            advisory: spec.advisory.map(str::to_string),
        });

        if new_count == 0 {
            continue;
        }

        // Build Server donor index + used codes
        let mut srv_index = if let Some(ref sp) = srv_path {
            ws.open_file(sp)
                .ok()
                .and_then(|np| ws.doc(&np))
                .and_then(|d| d.tables.first())
                .map(ServerDonorIndex::from_table)
        } else {
            None
        };
        if let Some(ref mut idx) = srv_index {
            idx.used_codes.extend(fallback_codes.drain());
        }

        let c_code = find_col(dt, &["Code"]);
        let c_model = find_col(dt, &["Model"]);
        let c_icon = find_col(dt, &["Icon", "IconID"]);
        let c_lvl = find_col(dt, &["LevelLim", "LvLim"]);
        let c_grade = find_col(dt, &["Grade", "ItemGrade"]);
        let c_civil = find_col(dt, &["Civil"]);
        let c_type = find_col(dt, &["Type"]);
        let c_sub = find_col(dt, &["SubType"]);
        let c_exp = find_col(dt, &["ExpertID1"]);
        let c_cash = find_col(dt, &["IsCash"]);

        let nd_name_tbl = donor_nd.as_ref().and_then(|d| d.tables.get(spec.idx));
        let nd_en_tbl = donor_nd_en.as_ref().and_then(|d| d.tables.get(spec.idx));
        let desc_offset = if donor_version == ItemFormatVersion::Rf455 { 45 } else { 44 };
        let nd_desc_tbl = donor_nd.as_ref().and_then(|d| d.tables.get(desc_offset + spec.idx));

        for r in target_rows..donor_rows {
            let code = read_cell(dt, r, c_code);
            let used = match srv_index {
                Some(ref mut idx) => &mut idx.used_codes,
                None => &mut fallback_codes,
            };
            let suggested_code = make_unique_code(&code, r, used);
            let source_name = nd_name_tbl
                .filter(|nt| r < nt.count())
                .map(|nt| read_cell(nt, r, Some(0)))
                .unwrap_or_default();
            let en_name = nd_en_tbl
                .filter(|nt| r < nt.count())
                .map(|nt| read_cell(nt, r, Some(0)))
                .unwrap_or_default();
            let target_name = sanitize_for_ascii_or_keep(
                &source_name,
                &en_name,
                &tt_name,
                r,
                ws.force_utf8_nd,
            );
            let description = nd_desc_tbl
                .and_then(|dtbl| {
                    let c_txt = find_col(dtbl, &["Description"]);
                    if r < dtbl.count() {
                        Some(read_cell(dtbl, r, c_txt))
                    } else {
                        None
                    }
                })
                .unwrap_or_default();

            let model_hex = read_cell(dt, r, c_model);
            let model_norm = model_hex.to_ascii_lowercase();
            let model_in_target_resource = model_norm.is_empty()
                || model_norm == "00000000"
                || target_res_ids.is_empty()
                || target_res_ids.contains(&model_norm);
            if !model_in_target_resource {
                new_model_count += 1;
            }

            let mesh_asset_count = if !model_in_target_resource {
                donor_res_by_id
                    .get(&model_norm)
                    .map(|refs| {
                        refs.iter()
                            .map(|rref| {
                                let mut cnt = 0usize;
                                if !rref.file_name.is_empty() {
                                    cnt += 1;
                                }
                                if !rref.bbox_name.is_empty() {
                                    cnt += 1;
                                }
                                let bone = rref.bone_id.to_ascii_lowercase();
                                if !bone.is_empty()
                                    && bone != "0"
                                    && bone != "00000000"
                                    && rref.table_idx > 0
                                    && donor_res_has_file
                                        .get(&(rref.table_idx - 1, bone))
                                        .copied()
                                        .unwrap_or(false)
                                {
                                    cnt += 1;
                                }
                                cnt
                            })
                            .sum()
                    })
                    .unwrap_or(0)
            } else {
                0
            };

            let icon_id_str = read_cell(dt, r, c_icon);
            let (icon_sheet, icon_local_idx, icon_in_target_spr) =
                if let (Some(m), Some(ic)) = (
                    parse_model_hex(&model_hex),
                    icon_id_str.trim().parse::<u32>().ok(),
                ) {
                    let (sh, loc) = resolve_item_icon_sheet(m, ic)
                        .map(|(s, l)| (Some(s), Some(l)))
                        .unwrap_or((None, None));
                    let in_target = if let Some(ref d_spr) = donor_spr_doc {
                        if resolve_slot_in_doc(d_spr, m, ic, 64).is_some() {
                            target_spr_doc
                                .as_ref()
                                .is_some_and(|t_spr| compare_icon_slot_equal(d_spr, t_spr, m, ic, 64))
                        } else {
                            true
                        }
                    } else {
                        true
                    };
                    (sh, loc, in_target)
                } else {
                    (None, None, true)
                };
            if !icon_in_target_spr {
                new_icon_count += 1;
            }

            let lvl_str = read_cell(dt, r, c_lvl);
            let lvl_num = lvl_str.parse::<i32>().unwrap_or(0);
            let grade = read_cell(dt, r, c_grade);
            let civil = read_cell(dt, r, c_civil);
            let wtype = read_cell(dt, r, c_type);
            let subtype = read_cell(dt, r, c_sub);
            let expert1 = read_cell(dt, r, c_exp);
            let iscash = read_cell(dt, r, c_cash);

            let (auto_donor_row, auto_donor_label) = srv_index
                .as_ref()
                .and_then(|idx| idx.best_match(&wtype, &subtype, &civil, &expert1, &grade, &iscash, lvl_num))
                .map(|m| {
                    let lbl = if m.name.is_empty() {
                        format!("{} (row {})", m.code, m.row)
                    } else {
                        format!("{} · {}", m.code, m.name)
                    };
                    (Some(m.row), lbl)
                })
                .unwrap_or((None, "No Server .dat".to_string()));

            candidates.push(DonorItemCandidate {
                table_idx: spec.idx,
                donor_row: r,
                code,
                suggested_code,
                source_name,
                target_name,
                description,
                model_hex,
                icon_id: icon_id_str,
                level_lim: lvl_str,
                grade,
                civil,
                model_in_target_resource,
                auto_donor_row,
                auto_donor_label,
                icon_in_target_spr,
                icon_sheet,
                icon_local_idx,
                mesh_asset_count,
            });
        }
    }

    Ok(DonorScanResult {
        donor_dir: donor_dir.to_path_buf(),
        donor_version,
        categories,
        candidates,
        donor_has_resource_edf,
        donor_client_root,
        donor_item_spr,
        target_item_spr,
        new_icon_count,
        new_model_count,
    })
}

fn map_client_to_server_col(client_col: &str) -> Option<&'static str> {
    let l = client_col.to_ascii_lowercase();
    if matches!(
        l.as_str(),
        "name" | "listid" | "effnum" | "description" | "descripton" | "descript"
    ) || l.starts_with("reserved")
        || l.starts_with("none")
        || l.starts_with("hz")
        || l.starts_with("col")
    {
        return None;
    }
    Some(match l.as_str() {
        "icon" | "iconid" => "Icon|IconID",
        "lvlim" | "levellim" => "LevelLim|LvLim",
        "uplvlim" | "uplevellim" => "UpLevelLim|UpLvLim",
        "storeprice" | "storageprice" => "StorePrice|StoragePrice",
        "grade" | "itemgrade" => "Grade|ItemGrade",
        "fire" | "firetol" => "Fire|FireTol",
        "water" | "watertol" => "Water|WaterTol",
        "soil" | "soiltol" => "Soil|SoilTol",
        "wind" | "windtol" => "Wind|WindTol",
        "gold" => "GoldPoint|Gold",
        "proc" => "ProcPoint|Proc",
        "kill" => "KillPoint|Kill",
        "store" => "StorePrice|StoragePrice|Store",
        "excha" => "IsExchange",
        "sell" => "IsSell",
        "ground" => "IsGround",
        "store#2" => "IsStore",
        _ => "",
    })
}

/// Applies selected RF 4.55 donor items into the open AoP 4.15 workspace
/// (Client `Item.edf`, Client `<locale>/NDItem.edf`, Server `<Table>.dat` +
/// `*_str.dat`, and optionally `Resource.edf`) in memory.
pub fn apply_import(
    ws: &mut ParserWorkspace,
    donor_dir: &Path,
    selections: &[ImportSelection],
    merge_resource_edf: bool,
) -> Result<ImportApplyReport, String> {
    apply_import_with_options(
        ws,
        donor_dir,
        selections,
        &ImportOptions {
            merge_resource_edf,
            ..ImportOptions::default()
        },
    )
}

/// Applies selected RF 4.55 donor items into the open AoP 4.15 workspace
/// with full options for `Resource.edf` merging (including Bones & Animations),
/// physical 3D mesh/bone/bbox/texture copying, and `SpriteImage/item.spr` icon patching.
pub fn apply_import_with_options(
    ws: &mut ParserWorkspace,
    donor_dir: &Path,
    selections: &[ImportSelection],
    opts: &ImportOptions,
) -> Result<ImportApplyReport, String> {
    if selections.is_empty() {
        return Err("No items selected for import.".into());
    }

    let donor_item_path = donor_dir.join("Item.edf");
    let donor_item = Document::open(&donor_item_path, &ws.reg)?;
    let donor_version = detect_item_version(&donor_item)
        .ok_or_else(|| "Donor Item.edf could not be detected".to_string())?;
    let donor_nd = open_donor_nditem(donor_dir, &ws.locale, &ws.reg);
    let donor_nd_en = open_donor_en_nditem(donor_dir, &ws.reg);

    let target_client_dir = ws
        .client_dir()
        .ok_or_else(|| "Target workspace has no Client DataTable directory".to_string())?;
    let target_item_np = ws.open_file(&target_client_dir.join("Item.edf"))?;
    let target_nd_np = ws
        .locale_file("NDItem")
        .and_then(|p| ws.open_file(&p).ok());
    let server_dir = ws.server_dir();

    let mut report = ImportApplyReport::default();
    let mut by_table: HashMap<usize, Vec<&ImportSelection>> = HashMap::new();
    for sel in selections {
        by_table.entry(sel.table_idx).or_default().push(sel);
    }
    let mut table_indices: Vec<usize> = by_table.keys().copied().collect();
    table_indices.sort_unstable();

    let mut missing_models: HashSet<String> = HashSet::new();
    let mut icon_pairs: Vec<(u32, u32)> = Vec::new();
    let mut touched_server_files: HashSet<String> = HashSet::new();
    let mut code_remap: HashMap<String, String> = HashMap::new();
    let mut effect_codes: HashSet<String> = HashSet::new();

    for table_idx in table_indices {
        let sels = &by_table[&table_idx];
        let Some(spec) = table_spec(table_idx) else {
            report
                .warnings
                .push(format!("Skipped unsupported table index {table_idx}."));
            continue;
        };
        let Some(donor_tbl) = donor_item.tables.get(table_idx) else {
            continue;
        };

        let srv_dat_np = server_dir
            .as_deref()
            .and_then(|sd| resolve_server_file(sd, spec.server_stem, ".dat"))
            .and_then(|p| ws.open_file(&p).ok());
        let srv_str_np = server_dir
            .as_deref()
            .and_then(|sd| resolve_server_file(sd, spec.server_stem, "_str.dat"))
            .and_then(|p| ws.open_file(&p).ok());

        let mut used_codes = HashSet::new();
        if let Some(t) = ws.doc(&target_item_np).and_then(|d| d.tables.get(table_idx)) {
            let cc = find_col(t, &["Code"]);
            for r in 0..t.count() {
                let c = read_cell(t, r, cc);
                if !c.is_empty() {
                    used_codes.insert(c.to_ascii_lowercase());
                }
            }
        }
        if let Some(ref snp) = srv_dat_np {
            if let Some(st) = ws.doc(snp).and_then(|d| d.tables.first()) {
                let cc = find_col(st, &["Code"]);
                for r in 0..st.count() {
                    let c = read_cell(st, r, cc);
                    if !c.is_empty() {
                        used_codes.insert(c.to_ascii_lowercase());
                    }
                }
            }
        }

        let mut srv_index = srv_dat_np
            .as_ref()
            .and_then(|snp| ws.doc(snp))
            .and_then(|d| d.tables.first())
            .map(ServerDonorIndex::from_table);

        let desc_offset = if donor_version == ItemFormatVersion::Rf455 { 45 } else { 44 };
        let c_d_code = find_col(donor_tbl, &["Code"]);
        let c_d_model = find_col(donor_tbl, &["Model"]);
        let c_d_icon = find_col(donor_tbl, &["Icon", "IconID"]);
        let c_d_lvl = find_col(donor_tbl, &["LevelLim", "LvLim"]);
        let c_d_grade = find_col(donor_tbl, &["Grade", "ItemGrade"]);
        let c_d_civil = find_col(donor_tbl, &["Civil"]);
        let c_d_type = find_col(donor_tbl, &["Type"]);
        let c_d_sub = find_col(donor_tbl, &["SubType"]);
        let c_d_exp = find_col(donor_tbl, &["ExpertID1"]);
        let c_d_cash = find_col(donor_tbl, &["IsCash"]);
        let c_d_eff = if table_idx == 11 || table_idx == 13 {
            find_col(donor_tbl, &["EffCode", "EffectIndex"])
        } else {
            None
        };

        let mut client_updated_here = false;

        for sel in sels {
            if sel.donor_row >= donor_tbl.count() {
                continue;
            }
            if let Some(ce) = c_d_eff {
                let eff = read_cell(donor_tbl, sel.donor_row, Some(ce));
                let trimmed = eff.trim();
                if !trimmed.is_empty() && trimmed != "0" && trimmed != "-1" {
                    effect_codes.insert(trimmed.to_ascii_lowercase());
                }
            }
            let raw_code = read_cell(donor_tbl, sel.donor_row, c_d_code);
            let final_code = match sel.override_code.as_deref().map(str::trim) {
                Some(oc) if !oc.is_empty() && used_codes.insert(oc.to_ascii_lowercase()) => {
                    oc.to_string()
                }
                _ => make_unique_code(&raw_code, sel.donor_row, &mut used_codes),
            };
            if !raw_code.trim().is_empty() {
                code_remap.insert(raw_code.trim().to_ascii_lowercase(), final_code.clone());
            }
            code_remap.insert(final_code.to_ascii_lowercase(), final_code.clone());

            let src_name = donor_nd
                .as_ref()
                .and_then(|d| d.tables.get(table_idx))
                .filter(|t| sel.donor_row < t.count())
                .map(|t| read_cell(t, sel.donor_row, Some(0)))
                .unwrap_or_default();
            let en_name = donor_nd_en
                .as_ref()
                .and_then(|d| d.tables.get(table_idx))
                .filter(|t| sel.donor_row < t.count())
                .map(|t| read_cell(t, sel.donor_row, Some(0)))
                .unwrap_or_default();
            let tbl_name = ws
                .doc(&target_item_np)
                .and_then(|d| d.tables.get(table_idx))
                .map(|t| t.name.clone())
                .unwrap_or_else(|| spec.server_stem.to_string());
            let final_name = match sel.override_name.as_deref().map(str::trim) {
                Some(on) if !on.is_empty() => on.to_string(),
                _ => sanitize_for_ascii_or_keep(
                    &src_name,
                    &en_name,
                    &tbl_name,
                    sel.donor_row,
                    ws.force_utf8_nd,
                ),
            };

            let model_hex = read_cell(donor_tbl, sel.donor_row, c_d_model);
            if !model_hex.is_empty() && model_hex != "00000000" {
                missing_models.insert(model_hex.to_ascii_lowercase());
            }
            let icon_id_str = read_cell(donor_tbl, sel.donor_row, c_d_icon);
            if let (Some(m), Some(ic)) = (
                parse_model_hex(&model_hex),
                icon_id_str.trim().parse::<u32>().ok(),
            ) {
                icon_pairs.push((m, ic));
            }

            // 1. Client Item.edf: convert row to AoP 4.15 width and append
            let converted_row = convert_item_row_455_to_415(table_idx, donor_tbl.row(sel.donor_row));
            let new_client_row = {
                let doc = ws
                    .docs
                    .get_mut(&target_item_np)
                    .ok_or("Target Item.edf not open")?;
                let new_r = doc.append_raw_row(table_idx, converted_row)?;
                if let Some(c_code) = find_col(&doc.tables[table_idx], &["Code"]) {
                    let _ = doc.set_cell(table_idx, new_r, c_code, &final_code);
                }
                new_r
            };
            client_updated_here = true;

            // 2. Client NDItem.edf: append name + optional description
            if let Some(ref nd_np) = target_nd_np {
                if let Some(nd_doc) = ws.docs.get_mut(nd_np) {
                    if table_idx < nd_doc.tables.len() {
                        if nd_doc.insert_rows(table_idx, nd_doc.tables[table_idx].count(), 1, None).is_ok() {
                            let r_idx = nd_doc.tables[table_idx].count() - 1;
                            if nd_doc.set_cell(table_idx, r_idx, 0, &final_name).is_ok() {
                                report.nditem_names_added += 1;
                            }
                        }
                    }
                    let desc_text = donor_nd
                        .as_ref()
                        .and_then(|d| d.tables.get(desc_offset + table_idx))
                        .filter(|t| sel.donor_row < t.count())
                        .map(|t| {
                            let c = find_col(t, &["Description"]);
                            read_cell(t, sel.donor_row, c)
                        })
                        .unwrap_or_default();
                    let target_desc_tbl = 44 + table_idx;
                    if !desc_text.is_empty()
                        && (desc_text.is_ascii() || ws.force_utf8_nd)
                        && target_desc_tbl < nd_doc.tables.len()
                    {
                        if nd_doc
                            .insert_rows(target_desc_tbl, nd_doc.tables[target_desc_tbl].count(), 1, None)
                            .is_ok()
                        {
                            let dr = nd_doc.tables[target_desc_tbl].count() - 1;
                            let _ = nd_doc.set_cell(target_desc_tbl, dr, 0, &new_client_row.to_string());
                            let _ = nd_doc.set_cell(target_desc_tbl, dr, 2, &desc_text);
                            report.nditem_descs_added += 1;
                        }
                    }
                }
            }

            // 3. Server <Table>.dat + <Table>_str.dat: clone Auto-Donor + overwrite C+S columns
            if let Some(ref snp) = srv_dat_np {
                let donor_srv_row = sel.donor_server_row.or_else(|| {
                    let lvl = read_cell(donor_tbl, sel.donor_row, c_d_lvl)
                        .parse::<i32>()
                        .unwrap_or(0);
                    srv_index
                        .as_ref()
                        .and_then(|idx| {
                            idx.best_match(
                                &read_cell(donor_tbl, sel.donor_row, c_d_type),
                                &read_cell(donor_tbl, sel.donor_row, c_d_sub),
                                &read_cell(donor_tbl, sel.donor_row, c_d_civil),
                                &read_cell(donor_tbl, sel.donor_row, c_d_exp),
                                &read_cell(donor_tbl, sel.donor_row, c_d_grade),
                                &read_cell(donor_tbl, sel.donor_row, c_d_cash),
                                lvl,
                            )
                        })
                        .map(|m| m.row)
                });

                // Collect all client column (name, value) pairs from donor_tbl
                let mut cli_vals: Vec<(String, String)> = Vec::with_capacity(donor_tbl.cols.len());
                for c in 0..donor_tbl.cols.len() {
                    let cname = donor_tbl.cols[c].name.clone();
                    let val = read_cell(donor_tbl, sel.donor_row, Some(c));
                    cli_vals.push((cname, val));
                }

                if let Some(sdoc) = ws.docs.get_mut(snp) {
                    let s_count = sdoc.tables[0].count();
                    let tmpl = donor_srv_row.filter(|&r| r < s_count);
                    if sdoc.insert_rows(0, s_count, 1, tmpl).is_ok() {
                        let new_sr = sdoc.tables[0].count() - 1;
                        for (cname, val) in &cli_vals {
                            if val.is_empty() {
                                continue;
                            }
                            let Some(alias_list) = map_client_to_server_col(cname) else {
                                continue;
                            };
                            let target_col = if alias_list.is_empty() {
                                find_col(&sdoc.tables[0], &[cname.as_str()])
                            } else {
                                let opts: Vec<&str> = alias_list.split('|').collect();
                                find_col(&sdoc.tables[0], &opts)
                            };
                            if let Some(sc) = target_col {
                                let _ = sdoc.set_cell(0, new_sr, sc, val);
                            }
                        }
                        if let Some(sc) = find_col(&sdoc.tables[0], &["Code"]) {
                            let _ = sdoc.set_cell(0, new_sr, sc, &final_code);
                        }
                        if let Some(sc) = find_col(&sdoc.tables[0], &["ToolTip"]) {
                            let _ = sdoc.set_cell(0, new_sr, sc, &final_code);
                        }
                        if let Some(sc) = find_col(&sdoc.tables[0], &["Name"]) {
                            let _ = sdoc.set_cell(0, new_sr, sc, &final_name);
                        }
                        if table_idx == 11 || table_idx == 13 {
                            if let Some(sc) = find_col(&sdoc.tables[0], &["EffCode", "EffectIndex"]) {
                                let cur = read_cell(&sdoc.tables[0], new_sr, Some(sc));
                                let trimmed = cur.trim();
                                let fixed = if trimmed.eq_ignore_ascii_case("ffffffff") {
                                    Some("-1".to_string())
                                } else if trimmed.len() == 8
                                    && trimmed.bytes().all(|b| b.is_ascii_hexdigit())
                                {
                                    u32::from_str_radix(trimmed, 16)
                                        .ok()
                                        .map(|v| format!("{v:X}"))
                                } else {
                                    None
                                };
                                if let Some(val) = fixed {
                                    let _ = sdoc.set_cell(0, new_sr, sc, &val);
                                }
                            }
                        }
                        if table_idx == 17 {
                            let anc = find_col(&sdoc.tables[0], &["AncStdPrice"])
                                .map(|c| read_cell(&sdoc.tables[0], new_sr, Some(c)))
                                .filter(|v| !v.is_empty() && v != "0")
                                .unwrap_or_else(|| "1".to_string());
                            for col_name in ["AncStdPrice", "ExStdPrice", "MecaStdPrice"] {
                                if let Some(sc) = find_col(&sdoc.tables[0], &[col_name]) {
                                    let _ = sdoc.set_cell(0, new_sr, sc, &anc);
                                }
                            }
                        }
                        if let Some(fname) = snp.file_name().and_then(|n| n.to_str()) {
                            touched_server_files.insert(fname.to_string());
                        }
                    }
                }
                if let Some(ref str_np) = srv_str_np {
                    if let Some(str_doc) = ws.docs.get_mut(str_np) {
                        let st_cnt = str_doc.tables[0].count();
                        let tmpl = (st_cnt > 0).then_some(st_cnt - 1);
                        if str_doc.insert_rows(0, st_cnt, 1, tmpl).is_ok() {
                            let new_r = str_doc.tables[0].count() - 1;
                            let code_col = find_col(&str_doc.tables[0], &["Code"]);
                            if let Some(sc) = code_col {
                                let _ = str_doc.set_cell(0, new_r, sc, &final_code);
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
                                let _ = str_doc.set_cell(0, new_r, ci, &final_name);
                            }
                            if let Some(fname) = str_np.file_name().and_then(|n| n.to_str()) {
                                touched_server_files.insert(fname.to_string());
                            }
                        }
                    }
                }
            }

            let _ = &mut srv_index;
            report.imported_items += 1;
        }

        if client_updated_here {
            report.client_tables_updated += 1;
        }
    }

    // 4. Optional Resource.edf merge & physical 3D asset copy for missing models
    if (opts.merge_resource_edf || opts.copy_3d_assets) && !missing_models.is_empty() {
        let donor_res_path = donor_dir.join("Resource.edf");
        if donor_res_path.is_file() {
            if let Ok(d_res) = Document::open(&donor_res_path, &ws.reg) {
                if opts.merge_resource_edf {
                    let target_res_path = target_client_dir.join("Resource.edf");
                    if target_res_path.is_file() {
                        if let Ok(t_res_np) = ws.open_file(&target_res_path) {
                            merge_donor_resources(
                                ws,
                                &d_res,
                                &t_res_np,
                                &missing_models,
                                &mut report,
                            );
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
                            copy_3d_assets_for_models(
                                &d_res,
                                &d_root,
                                &t_root,
                                &missing_models,
                                &mut report,
                            );
                        }
                        _ => {
                            report.warnings.push(
                                "Skipped 3D asset copy: donor or target Client root directory not found."
                                    .into(),
                            );
                        }
                    }
                }
            }
        }
    }

    // 5. Optional SpriteImage/item.spr auto-patching
    if opts.patch_sprite_icons && !icon_pairs.is_empty() {
        patch_target_item_spr(
            donor_dir,
            &target_client_dir,
            opts,
            &icon_pairs,
            &mut report,
        )?;
    }

    // 6. Optional Set Effects, Combine Recipes, and Store / CashShop relations
    if opts.import_set_effects && !code_remap.is_empty() {
        import_related_set_effects(
            ws,
            donor_dir,
            &target_client_dir,
            server_dir.as_deref(),
            &code_remap,
            &mut touched_server_files,
            &mut report,
        );
    }
    if opts.import_combines && !code_remap.is_empty() {
        import_related_combines(
            ws,
            donor_dir,
            &target_client_dir,
            server_dir.as_deref(),
            &code_remap,
            &mut touched_server_files,
            &mut report,
        );
    }
    if opts.import_stores && !code_remap.is_empty() {
        import_related_stores(
            ws,
            donor_dir,
            &target_client_dir,
            server_dir.as_deref(),
            &code_remap,
            &mut touched_server_files,
            &mut report,
        );
    }

    if opts.import_timers || opts.import_effects || opts.import_make_data {
        let (timers_imported, effects_imported, make_data_imported) =
            crate::extended_importer::sync_linked_extended_for_items(
                ws,
                donor_dir,
                &code_remap,
                &effect_codes,
                opts.import_timers,
                opts.import_effects,
                opts.import_make_data,
            );
        report.timers_imported = timers_imported;
        report.effects_imported = effects_imported;
        report.make_data_imported = make_data_imported;
    }

    let mut srv_list: Vec<String> = touched_server_files.into_iter().collect();
    srv_list.sort();
    report.server_files_updated = srv_list;

    Ok(report)
}

fn merge_donor_resources(
    ws: &mut ParserWorkspace,
    d_res: &Document,
    t_res_np: &Path,
    missing_models: &HashSet<String>,
    report: &mut ImportApplyReport,
) {
    let existing_ids = ws
        .doc(t_res_np)
        .map(collect_resource_ids)
        .unwrap_or_default();
    let to_copy: HashSet<String> = missing_models
        .difference(&existing_ids)
        .cloned()
        .collect();
    if to_copy.is_empty() {
        return;
    }

    let Some(t_res) = ws.docs.get_mut(t_res_np) else {
        return;
    };

    let mut bone_ids_by_table: HashMap<usize, HashSet<String>> = HashMap::new();
    let mut ani_ids_by_table: HashMap<usize, (HashSet<String>, HashSet<String>)> = HashMap::new();
    let mut rows_by_table: HashMap<usize, Vec<Vec<u8>>> = HashMap::new();

    for (ti, dt) in d_res.tables.iter().enumerate() {
        let Some(tt) = t_res.tables.get(ti) else {
            continue;
        };
        if dt.row_size != tt.row_size {
            continue;
        }
        let c_id = find_col(dt, &["Index", "ID", "Code", "MeshID", "BoneID"]);
        let c_bone = find_col(dt, &["BoneID"]);

        for r in 0..dt.count() {
            let id_val = read_cell(dt, r, c_id).to_ascii_lowercase();
            if !to_copy.contains(&id_val) {
                continue;
            }
            rows_by_table.entry(ti).or_default().push(dt.row(r).to_vec());

            if let Some(cb) = c_bone {
                let bone_id = read_cell(dt, r, Some(cb)).to_ascii_lowercase();
                if ti > 0 && !bone_id.is_empty() && bone_id != "0" && bone_id != "00000000" {
                    bone_ids_by_table
                        .entry(ti - 1)
                        .or_default()
                        .insert(bone_id.clone());
                }
                if ti + 1 < d_res.tables.len() {
                    let entry = ani_ids_by_table.entry(ti + 1).or_default();
                    entry.0.insert(id_val);
                    if !bone_id.is_empty() && bone_id != "0" && bone_id != "00000000" {
                        entry.1.insert(bone_id);
                    }
                }
            }
        }
    }

    // Append matched primary/mesh rows
    let mut primary_tables: Vec<usize> = rows_by_table.keys().copied().collect();
    primary_tables.sort_unstable();
    for ti in primary_tables {
        if let Some(rows) = rows_by_table.remove(&ti) {
            for raw_row in rows {
                if t_res.append_raw_row(ti, raw_row).is_ok() {
                    report.resources_merged += 1;
                }
            }
        }
    }

    // Append missing Bone rows from ti - 1
    let mut bone_tables: Vec<usize> = bone_ids_by_table.keys().copied().collect();
    bone_tables.sort_unstable();
    for bone_ti in bone_tables {
        let Some(bone_ids) = bone_ids_by_table.get(&bone_ti) else {
            continue;
        };
        let (Some(dt), Some(tt)) = (d_res.tables.get(bone_ti), t_res.tables.get(bone_ti)) else {
            continue;
        };
        if dt.row_size != tt.row_size {
            continue;
        }
        let c_tid = find_col(tt, &["Index", "ID", "Code", "BoneID"]);
        let mut existing_bone_ids = HashSet::new();
        for r in 0..tt.count() {
            let v = read_cell(tt, r, c_tid).to_ascii_lowercase();
            if !v.is_empty() {
                existing_bone_ids.insert(v);
            }
        }
        let c_did = find_col(dt, &["Index", "ID", "Code", "BoneID"]);
        let mut to_append = Vec::new();
        for r in 0..dt.count() {
            let v = read_cell(dt, r, c_did).to_ascii_lowercase();
            if bone_ids.contains(&v) && existing_bone_ids.insert(v) {
                to_append.push(dt.row(r).to_vec());
            }
        }
        for raw_row in to_append {
            if t_res.append_raw_row(bone_ti, raw_row).is_ok() {
                report.bones_merged += 1;
                report.resources_merged += 1;
            }
        }
    }

    // Append missing Animation rows from ti + 1
    let mut ani_tables: Vec<usize> = ani_ids_by_table.keys().copied().collect();
    ani_tables.sort_unstable();
    for ani_ti in ani_tables {
        let Some((mesh_ids, bone_ids)) = ani_ids_by_table.get(&ani_ti) else {
            continue;
        };
        let (Some(dt), Some(tt)) = (d_res.tables.get(ani_ti), t_res.tables.get(ani_ti)) else {
            continue;
        };
        if dt.row_size != tt.row_size {
            continue;
        }
        let c_tid = find_col(tt, &["ID", "Index", "Code"]);
        let c_tnum = find_col(tt, &["Num", "BoneID"]);
        let mut existing_ani_keys = HashSet::new();
        for r in 0..tt.count() {
            let id_v = read_cell(tt, r, c_tid).to_ascii_lowercase();
            let num_v = read_cell(tt, r, c_tnum).to_ascii_lowercase();
            existing_ani_keys.insert((id_v, num_v));
        }

        let c_did = find_col(dt, &["ID", "Index", "Code"]);
        let c_dnum = find_col(dt, &["Num", "BoneID"]);
        let mut to_append = Vec::new();
        for r in 0..dt.count() {
            let id_v = read_cell(dt, r, c_did).to_ascii_lowercase();
            let num_v = read_cell(dt, r, c_dnum).to_ascii_lowercase();
            let matches_mesh = !id_v.is_empty() && mesh_ids.contains(&id_v);
            let matches_bone = !num_v.is_empty() && num_v != "0" && bone_ids.contains(&num_v);
            if (matches_mesh || matches_bone) && existing_ani_keys.insert((id_v, num_v)) {
                to_append.push(dt.row(r).to_vec());
            }
        }
        for raw_row in to_append {
            if t_res.append_raw_row(ani_ti, raw_row).is_ok() {
                report.animations_merged += 1;
                report.resources_merged += 1;
            }
        }
    }
}

fn copy_3d_assets_for_models(
    d_res: &Document,
    donor_root: &Path,
    target_root: &Path,
    missing_models: &HashSet<String>,
    report: &mut ImportApplyReport,
) {
    let mut asset_rows: HashSet<(usize, usize)> = HashSet::new();
    let mut bone_ids_by_table: HashMap<usize, HashSet<String>> = HashMap::new();
    let mut ani_ids_by_table: HashMap<usize, (HashSet<String>, HashSet<String>)> = HashMap::new();

    for (ti, dt) in d_res.tables.iter().enumerate() {
        let c_id = find_col(dt, &["Index", "ID", "Code", "MeshID", "BoneID"]);
        let c_bone = find_col(dt, &["BoneID"]);
        for r in 0..dt.count() {
            let id_val = read_cell(dt, r, c_id).to_ascii_lowercase();
            if !missing_models.contains(&id_val) {
                continue;
            }
            asset_rows.insert((ti, r));
            if let Some(cb) = c_bone {
                let bone_id = read_cell(dt, r, Some(cb)).to_ascii_lowercase();
                if ti > 0 && !bone_id.is_empty() && bone_id != "0" && bone_id != "00000000" {
                    bone_ids_by_table
                        .entry(ti - 1)
                        .or_default()
                        .insert(bone_id.clone());
                }
                if ti + 1 < d_res.tables.len() {
                    let entry = ani_ids_by_table.entry(ti + 1).or_default();
                    entry.0.insert(id_val);
                    if !bone_id.is_empty() && bone_id != "0" && bone_id != "00000000" {
                        entry.1.insert(bone_id);
                    }
                }
            }
        }
    }

    for (bone_ti, bone_ids) in bone_ids_by_table {
        if let Some(dt) = d_res.tables.get(bone_ti) {
            let c_id = find_col(dt, &["Index", "ID", "Code", "BoneID"]);
            for r in 0..dt.count() {
                let id_val = read_cell(dt, r, c_id).to_ascii_lowercase();
                if bone_ids.contains(&id_val) {
                    asset_rows.insert((bone_ti, r));
                }
            }
        }
    }

    for (ani_ti, (mesh_ids, bone_ids)) in ani_ids_by_table {
        if let Some(dt) = d_res.tables.get(ani_ti) {
            let c_id = find_col(dt, &["ID", "Index", "Code"]);
            let c_num = find_col(dt, &["Num", "BoneID"]);
            for r in 0..dt.count() {
                let id_v = read_cell(dt, r, c_id).to_ascii_lowercase();
                let num_v = read_cell(dt, r, c_num).to_ascii_lowercase();
                if (!id_v.is_empty() && mesh_ids.contains(&id_v))
                    || (!num_v.is_empty() && num_v != "0" && bone_ids.contains(&num_v))
                {
                    asset_rows.insert((ani_ti, r));
                }
            }
        }
    }

    let mut ordered_rows: Vec<(usize, usize)> = asset_rows.into_iter().collect();
    ordered_rows.sort_unstable();

    for (ti, r) in ordered_rows {
        let Some(dt) = d_res.tables.get(ti) else {
            continue;
        };
        let path_name = read_cell(dt, r, find_col(dt, &["PathName"]));
        let file_name = read_cell(dt, r, find_col(dt, &["FileName"]));
        let bbox_name = read_cell(dt, r, find_col(dt, &["BBoxName"]));
        let tex_path = read_cell(dt, r, find_col(dt, &["TexturePath"]));
        let rel_dir = normalize_rf_rel_path(&path_name);

        if !file_name.is_empty() {
            let rel_file = rel_dir.join(&file_name);
            if let Some(src_file) = resolve_case_insensitive_path(donor_root, &rel_file) {
                let dst_file = target_root.join(&rel_file);
                match copy_asset_if_needed(&src_file, &dst_file) {
                    Ok(true) => report.mesh_files_copied += 1,
                    Ok(false) => {}
                    Err(e) => report.warnings.push(e),
                }

                let lower_fn = file_name.to_ascii_lowercase();
                if lower_fn.ends_with(".msh") || lower_fn.ends_with(".r3m") {
                    if let Ok(bytes) = std::fs::read(&src_file) {
                        let tex_rel_dir = normalize_rf_rel_path(&tex_path);
                        let donor_tex_dir = resolve_case_insensitive_path(donor_root, &tex_rel_dir);
                        if let Some(ref d_tex_dir) = donor_tex_dir {
                            for tex_name in extract_texture_filenames_from_bytes(&bytes) {
                                if let Some(src_tex) = find_donor_texture_file(d_tex_dir, &tex_name) {
                                    let out_name = src_tex
                                        .file_name()
                                        .unwrap_or_else(|| std::ffi::OsStr::new(&tex_name));
                                    let dst_tex = target_root.join(&tex_rel_dir).join(out_name);
                                    match copy_asset_if_needed(&src_tex, &dst_tex) {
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
            if let Some(src_bbox) = resolve_case_insensitive_path(donor_root, &rel_bbox) {
                let dst_bbox = target_root.join(&rel_bbox);
                match copy_asset_if_needed(&src_bbox, &dst_bbox) {
                    Ok(true) => report.mesh_files_copied += 1,
                    Ok(false) => {}
                    Err(e) => report.warnings.push(e),
                }
            }
        }
    }
}

fn patch_target_item_spr(
    donor_dir: &Path,
    target_client_dir: &Path,
    opts: &ImportOptions,
    icon_pairs: &[(u32, u32)],
    report: &mut ImportApplyReport,
) -> Result<(), String> {
    let Some(donor_spr_path) = resolve_client_root(donor_dir).as_deref().and_then(find_item_spr)
    else {
        report
            .warnings
            .push("Donor SpriteImage/item.spr not found; skipping icon patching.".into());
        return Ok(());
    };
    let Some(target_root) = opts
        .target_client_root
        .clone()
        .or_else(|| resolve_client_root(target_client_dir))
    else {
        report
            .warnings
            .push("Target Client root not found; skipping icon patching.".into());
        return Ok(());
    };

    let target_spr_path = target_root
        .join("SpriteImage")
        .join("common")
        .join("item.spr");
    if !target_spr_path.is_file() {
        let base_spr = opts
            .base_target_item_spr
            .clone()
            .or_else(|| detect_default_base_item_spr(Some(&target_root)));
        let Some(base_path) = base_spr else {
            report.warnings.push(
                "Target SpriteImage/common/item.spr missing and no base item.spr found; skipping icon patching."
                    .into(),
            );
            return Ok(());
        };
        if let Some(parent) = target_spr_path.parent() {
            std::fs::create_dir_all(parent)
                .map_err(|e| format!("Failed to create {}: {e}", parent.display()))?;
        }
        std::fs::copy(&base_path, &target_spr_path).map_err(|e| {
            format!(
                "Failed to seed {} from {}: {e}",
                target_spr_path.display(),
                base_path.display()
            )
        })?;
    }

    let donor_spr = open_item_spr_lazy(&donor_spr_path)
        .map_err(|e| format!("Failed to open donor {}: {e}", donor_spr_path.display()))?;
    let mut target_spr = open_item_spr_lazy(&target_spr_path)
        .map_err(|e| format!("Failed to open target {}: {e}", target_spr_path.display()))?;

    let patch_res = patch_item_icons(&donor_spr, &mut target_spr, icon_pairs, 64)
        .map_err(|e| format!("Failed to patch item.spr icons: {e}"))?;

    report.icons_patched = patch_res.patched_slots;
    report.icon_sheets_expanded = patch_res.expanded_sheets;
    report.icon_sheets_appended = patch_res.appended_sheets;

    if patch_res.patched_slots > 0
        || patch_res.expanded_sheets > 0
        || patch_res.appended_sheets > 0
    {
        target_spr
            .save_to(&target_spr_path)
            .map_err(|e| format!("Failed to save {}: {e}", target_spr_path.display()))?;
        report.patched_spr_paths.push(target_spr_path.clone());

        for sibling in [
            target_root.join("SpriteImage").join("item.spr"),
            target_root.join("SpriteImage").join("en-ph").join("item.spr"),
        ] {
            if sibling.is_file() && sibling != target_spr_path {
                if std::fs::copy(&target_spr_path, &sibling).is_ok() {
                    report.patched_spr_paths.push(sibling);
                }
            }
        }
    }

    Ok(())
}

fn remap_code_val(val: &str, code_remap: &HashMap<String, String>) -> String {
    let trimmed = val.trim();
    code_remap
        .get(&trimmed.to_ascii_lowercase())
        .cloned()
        .unwrap_or_else(|| trimmed.to_string())
}

fn copy_named_fields(
    src_tbl: &Table,
    src_row: usize,
    dst_doc: &mut Document,
    dst_ti: usize,
    dst_row: usize,
    code_remap: &HashMap<String, String>,
    code_cols_only: bool,
) {
    for (sci, scol) in src_tbl.cols.iter().enumerate() {
        let Some(dci) = dst_doc.tables[dst_ti]
            .cols
            .iter()
            .position(|c| c.name.eq_ignore_ascii_case(&scol.name))
        else {
            continue;
        };
        let mut val = read_cell(src_tbl, src_row, Some(sci));
        if val.is_empty() {
            continue;
        }
        let lower = scol.name.to_ascii_lowercase();
        let is_code_slot = matches!(
            lower.as_str(),
            "head"
                | "upper"
                | "lower"
                | "shoes"
                | "gauntlet"
                | "weapon"
                | "shield"
                | "amul1"
                | "amul2"
                | "ring1"
                | "ring2"
                | "cloak"
                | "resultitem"
                | "resultitem#2"
                | "material"
                | "material#2"
                | "material#3"
                | "material#4"
                | "material#5"
                | "cashcode"
        );
        if is_code_slot {
            val = remap_code_val(&val, code_remap);
        } else if code_cols_only {
            continue;
        }
        let _ = dst_doc.set_cell(dst_ti, dst_row, dci, &val);
    }
}

fn import_related_set_effects(
    ws: &mut ParserWorkspace,
    donor_dir: &Path,
    target_client_dir: &Path,
    server_dir: Option<&Path>,
    code_remap: &HashMap<String, String>,
    touched_server_files: &mut HashSet<String>,
    report: &mut ImportApplyReport,
) {
    let donor_p = donor_dir.join("ItemSetEffect.edf");
    let target_p = target_client_dir.join("ItemSetEffect.edf");
    if !donor_p.is_file() || !target_p.is_file() {
        return;
    }
    let (Ok(d_doc), Ok(t_np)) = (Document::open(&donor_p, &ws.reg), ws.open_file(&target_p)) else {
        return;
    };
    let Some(dt) = d_doc.tables.first() else { return };
    let slot_cols: Vec<usize> = dt
        .cols
        .iter()
        .enumerate()
        .filter(|(_, c)| {
            matches!(
                c.name.to_ascii_lowercase().as_str(),
                "head" | "upper" | "lower" | "shoes" | "gauntlet" | "weapon" | "shield" | "amul1" | "amul2" | "ring1" | "ring2" | "cloak"
            )
        })
        .map(|(i, _)| i)
        .collect();
    if slot_cols.is_empty() {
        return;
    }

    let c_code = find_col(dt, &["Code"]);
    let mut existing_codes = HashSet::new();
    if let Some(tt) = ws.doc(&t_np).and_then(|d| d.tables.first()) {
        let tc = find_col(tt, &["Code"]);
        for r in 0..tt.count() {
            let c = read_cell(tt, r, tc).to_ascii_lowercase();
            if !c.is_empty() {
                existing_codes.insert(c);
            }
        }
    }

    let mut matched_rows = Vec::new();
    for r in 0..dt.count() {
        let set_code = read_cell(dt, r, c_code);
        if set_code.is_empty() || existing_codes.contains(&set_code.to_ascii_lowercase()) {
            continue;
        }
        let refs_imported = slot_cols.iter().any(|&ci| {
            let v = read_cell(dt, r, Some(ci)).to_ascii_lowercase();
            !v.is_empty() && code_remap.contains_key(&v)
        });
        if refs_imported {
            existing_codes.insert(set_code.to_ascii_lowercase());
            matched_rows.push(r);
        }
    }
    if matched_rows.is_empty() {
        return;
    }

    let srv_np = server_dir
        .and_then(|sd| resolve_server_file(sd, "SetItemEff", ".dat"))
        .and_then(|p| ws.open_file(&p).ok());

    for r in matched_rows {
        if let Some(tdoc) = ws.docs.get_mut(&t_np) {
            if dt.row_size == tdoc.tables[0].row_size {
                if let Ok(nr) = tdoc.append_raw_row(0, dt.row(r).to_vec()) {
                    copy_named_fields(dt, r, tdoc, 0, nr, code_remap, true);
                    report.set_effects_imported += 1;
                }
            } else {
                let cnt = tdoc.tables[0].count();
                let tmpl = (cnt > 0).then_some(cnt - 1);
                if tdoc.insert_rows(0, cnt, 1, tmpl).is_ok() {
                    let nr = tdoc.tables[0].count() - 1;
                    copy_named_fields(dt, r, tdoc, 0, nr, code_remap, false);
                    report.set_effects_imported += 1;
                }
            }
        }
        if let Some(ref snp) = srv_np {
            if let Some(sdoc) = ws.docs.get_mut(snp) {
                let set_code = read_cell(dt, r, c_code).to_ascii_lowercase();
                let sc_col = find_col(&sdoc.tables[0], &["Code"]);
                let already = (0..sdoc.tables[0].count())
                    .any(|sr| read_cell(&sdoc.tables[0], sr, sc_col).to_ascii_lowercase() == set_code);
                if !already {
                    let cnt = sdoc.tables[0].count();
                    let tmpl = (cnt > 0).then_some(cnt - 1);
                    if sdoc.insert_rows(0, cnt, 1, tmpl).is_ok() {
                        let nr = sdoc.tables[0].count() - 1;
                        copy_named_fields(dt, r, sdoc, 0, nr, code_remap, false);
                        if let Some(fn_str) = snp.file_name().and_then(|n| n.to_str()) {
                            touched_server_files.insert(fn_str.to_string());
                        }
                    }
                }
            }
        }
    }
}

fn import_related_combines(
    ws: &mut ParserWorkspace,
    donor_dir: &Path,
    target_client_dir: &Path,
    server_dir: Option<&Path>,
    code_remap: &HashMap<String, String>,
    touched_server_files: &mut HashSet<String>,
    report: &mut ImportApplyReport,
) {
    let donor_p = donor_dir.join("ItemCombine.edf");
    let target_p = target_client_dir.join("ItemCombine.edf");
    if !donor_p.is_file() || !target_p.is_file() {
        return;
    }
    let (Ok(d_doc), Ok(t_np)) = (Document::open(&donor_p, &ws.reg), ws.open_file(&target_p)) else {
        return;
    };
    let Some(dt) = d_doc.tables.first() else { return };
    let ref_cols: Vec<usize> = dt
        .cols
        .iter()
        .enumerate()
        .filter(|(_, c)| {
            let l = c.name.to_ascii_lowercase();
            l.starts_with("resultitem") || l.starts_with("material")
        })
        .map(|(i, _)| i)
        .collect();
    if ref_cols.is_empty() {
        return;
    }

    let sig_of = |tbl: &Table, row: usize| -> (String, String, String) {
        let r1 = read_cell(tbl, row, find_col(tbl, &["ResultItem"])).to_ascii_lowercase();
        let m1 = read_cell(tbl, row, find_col(tbl, &["Material"])).to_ascii_lowercase();
        let m2 = read_cell(tbl, row, find_col(tbl, &["Material#2"])).to_ascii_lowercase();
        (r1, m1, m2)
    };

    let mut existing_sigs = HashSet::new();
    if let Some(tt) = ws.doc(&t_np).and_then(|d| d.tables.first()) {
        for r in 0..tt.count() {
            existing_sigs.insert(sig_of(tt, r));
        }
    }

    let mut matched_rows = Vec::new();
    for r in 0..dt.count() {
        let refs_imported = ref_cols.iter().any(|&ci| {
            let v = read_cell(dt, r, Some(ci)).to_ascii_lowercase();
            !v.is_empty() && code_remap.contains_key(&v)
        });
        if !refs_imported {
            continue;
        }
        let sig = (
            remap_code_val(&read_cell(dt, r, find_col(dt, &["ResultItem"])), code_remap).to_ascii_lowercase(),
            remap_code_val(&read_cell(dt, r, find_col(dt, &["Material"])), code_remap).to_ascii_lowercase(),
            remap_code_val(&read_cell(dt, r, find_col(dt, &["Material#2"])), code_remap).to_ascii_lowercase(),
        );
        if existing_sigs.insert(sig) {
            matched_rows.push(r);
        }
    }
    if matched_rows.is_empty() {
        return;
    }

    let srv_np = server_dir
        .and_then(|sd| resolve_server_file(sd, "CombineTable", ".dat"))
        .and_then(|p| ws.open_file(&p).ok());

    for r in matched_rows {
        if let Some(tdoc) = ws.docs.get_mut(&t_np) {
            if dt.row_size == tdoc.tables[0].row_size {
                if let Ok(nr) = tdoc.append_raw_row(0, dt.row(r).to_vec()) {
                    copy_named_fields(dt, r, tdoc, 0, nr, code_remap, true);
                    report.combines_imported += 1;
                }
            } else {
                let cnt = tdoc.tables[0].count();
                let tmpl = (cnt > 0).then_some(cnt - 1);
                if tdoc.insert_rows(0, cnt, 1, tmpl).is_ok() {
                    let nr = tdoc.tables[0].count() - 1;
                    copy_named_fields(dt, r, tdoc, 0, nr, code_remap, false);
                    report.combines_imported += 1;
                }
            }
        }
        if let Some(ref snp) = srv_np {
            if let Some(sdoc) = ws.docs.get_mut(snp) {
                let cnt = sdoc.tables[0].count();
                let tmpl = (cnt > 0).then_some(cnt - 1);
                if sdoc.insert_rows(0, cnt, 1, tmpl).is_ok() {
                    let nr = sdoc.tables[0].count() - 1;
                    copy_named_fields(dt, r, sdoc, 0, nr, code_remap, false);
                    let res1 = remap_code_val(&read_cell(dt, r, find_col(dt, &["ResultItem"])), code_remap);
                    if let Some(oc) = find_col(&sdoc.tables[0], &["Out"]) {
                        let _ = sdoc.set_cell(0, nr, oc, &res1);
                    }
                    if let Some(fn_str) = snp.file_name().and_then(|n| n.to_str()) {
                        touched_server_files.insert(fn_str.to_string());
                    }
                }
            }
        }
    }
}

fn import_related_stores(
    ws: &mut ParserWorkspace,
    donor_dir: &Path,
    target_client_dir: &Path,
    server_dir: Option<&Path>,
    code_remap: &HashMap<String, String>,
    touched_server_files: &mut HashSet<String>,
    report: &mut ImportApplyReport,
) {
    // 1. ItemCash.edf
    let d_cash_p = donor_dir.join("ItemCash.edf");
    let t_cash_p = target_client_dir.join("ItemCash.edf");
    if d_cash_p.is_file() && t_cash_p.is_file() {
        if let (Ok(d_cash), Ok(t_cash_np)) = (Document::open(&d_cash_p, &ws.reg), ws.open_file(&t_cash_p)) {
            if let Some(dt) = d_cash.tables.first() {
                let c_cc = find_col(dt, &["CashCode"]);
                let mut existing = HashSet::new();
                if let Some(tt) = ws.doc(&t_cash_np).and_then(|d| d.tables.first()) {
                    let tc = find_col(tt, &["CashCode"]);
                    for r in 0..tt.count() {
                        let v = read_cell(tt, r, tc).to_ascii_lowercase();
                        if !v.is_empty() {
                            existing.insert(v);
                        }
                    }
                }
                for r in 0..dt.count() {
                    let raw = read_cell(dt, r, c_cc);
                    if !code_remap.contains_key(&raw.to_ascii_lowercase()) {
                        continue;
                    }
                    let mapped = remap_code_val(&raw, code_remap);
                    if !existing.insert(mapped.to_ascii_lowercase()) {
                        continue;
                    }
                    if let Some(tdoc) = ws.docs.get_mut(&t_cash_np) {
                        if dt.row_size == tdoc.tables[0].row_size {
                            if let Ok(nr) = tdoc.append_raw_row(0, dt.row(r).to_vec()) {
                                copy_named_fields(dt, r, tdoc, 0, nr, code_remap, true);
                                report.store_entries_added += 1;
                            }
                        }
                    }
                }
            }
        }
    }

    // 2. Store.edf + StoreList.dat
    let d_store_p = donor_dir.join("Store.edf");
    let t_store_p = target_client_dir.join("Store.edf");
    if !d_store_p.is_file() || !t_store_p.is_file() {
        return;
    }
    let (Ok(d_store), Ok(t_store_np)) = (Document::open(&d_store_p, &ws.reg), ws.open_file(&t_store_p)) else {
        return;
    };
    let Some(dt) = d_store.tables.first() else { return };
    let c_d_npc = find_col(dt, &["NPCCode"]);
    let d_item_cols: Vec<usize> = dt
        .cols
        .iter()
        .enumerate()
        .filter(|(_, c)| c.name.to_ascii_lowercase().starts_with("item"))
        .map(|(i, _)| i)
        .collect();
    if d_item_cols.is_empty() {
        return;
    }

    let mut npc_additions: Vec<(String, Vec<String>)> = Vec::new();
    for r in 0..dt.count() {
        let npc = read_cell(dt, r, c_d_npc);
        if npc.is_empty() {
            continue;
        }
        let mut items = Vec::new();
        for &ci in &d_item_cols {
            let v = read_cell(dt, r, Some(ci));
            if !v.is_empty() && code_remap.contains_key(&v.to_ascii_lowercase()) {
                items.push(remap_code_val(&v, code_remap));
            }
        }
        if !items.is_empty() {
            npc_additions.push((npc, items));
        }
    }
    if npc_additions.is_empty() {
        return;
    }

    let srv_store_np = server_dir
        .and_then(|sd| resolve_server_file(sd, "StoreList", ".dat"))
        .and_then(|p| ws.open_file(&p).ok());

    let append_to_store_table = |doc: &mut Document, npc: &str, items: &[String]| -> usize {
        let tbl = &doc.tables[0];
        let c_npc = find_col(tbl, &["NPCCode", "Code"]);
        let Some(target_row) = (0..tbl.count())
            .find(|&r| read_cell(tbl, r, c_npc).eq_ignore_ascii_case(npc))
        else {
            return 0;
        };
        let item_cols: Vec<usize> = tbl
            .cols
            .iter()
            .enumerate()
            .filter(|(_, c)| c.name.to_ascii_lowercase().starts_with("item"))
            .map(|(i, _)| i)
            .collect();
        let mut present = HashSet::new();
        let mut empty_slots = Vec::new();
        for &ci in &item_cols {
            let v = read_cell(tbl, target_row, Some(ci));
            if v.is_empty() || v == "-1" || v == "0" {
                empty_slots.push(ci);
            } else {
                present.insert(v.to_ascii_lowercase());
            }
        }
        let mut added = 0usize;
        for it in items {
            if present.contains(&it.to_ascii_lowercase()) {
                continue;
            }
            if added >= empty_slots.len() {
                break;
            }
            let _ = doc.set_cell(0, target_row, empty_slots[added], it);
            present.insert(it.to_ascii_lowercase());
            added += 1;
        }
        if added > 0 {
            if let Some(lc) = find_col(&doc.tables[0], &["ListCount"]) {
                let cur = read_cell(&doc.tables[0], target_row, Some(lc))
                    .parse::<usize>()
                    .unwrap_or(0);
                let _ = doc.set_cell(0, target_row, lc, &(cur + added).to_string());
            }
        }
        added
    };

    for (npc, items) in &npc_additions {
        if let Some(tdoc) = ws.docs.get_mut(&t_store_np) {
            report.store_entries_added += append_to_store_table(tdoc, npc, items);
        }
        if let Some(ref snp) = srv_store_np {
            if let Some(sdoc) = ws.docs.get_mut(snp) {
                if append_to_store_table(sdoc, npc, items) > 0 {
                    if let Some(fn_str) = snp.file_name().and_then(|n| n.to_str()) {
                        touched_server_files.insert(fn_str.to_string());
                    }
                }
            }
        }
    }
}
