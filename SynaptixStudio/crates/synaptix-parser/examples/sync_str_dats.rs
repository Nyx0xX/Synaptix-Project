use std::collections::HashMap;
use std::path::Path;

use synaptix_parser::codec::Kind;
use synaptix_parser::doc::Document;
use synaptix_parser::workspace::ParserWorkspace;

const STUDIO_INPUT: &str =
    r"D:\Coding Zone\Synaptix_Project\Synaptix Studio\dist\Synaptix Studio\4.15\Parser\input";
const VANILLA_BACKUP: &str =
    r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\_synaptix_backup_455\20261128_090123\Studio_415_input";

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

fn sync_str_file(
    ws: &mut ParserWorkspace,
    srv_dir: &Path,
    vanilla_srv_dir: &Path,
    stem: &str,
    code_to_name: &HashMap<String, String>,
) -> usize {
    let Some(str_p) = resolve_ci_file(srv_dir, &format!("{stem}_str.dat")) else {
        return 0;
    };
    let vanilla_rows = resolve_ci_file(vanilla_srv_dir, &format!("{stem}_str.dat"))
        .and_then(|vp| Document::open(&vp, &ws.reg).ok())
        .and_then(|d| d.tables.first().map(|t| t.count()))
        .unwrap_or(0);

    let Ok(np) = ws.open_file(&str_p) else {
        return 0;
    };
    let Some(doc) = ws.docs.get_mut(&np) else {
        return 0;
    };
    let cnt = doc.tables[0].count();
    if cnt <= vanilla_rows {
        return 0;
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

    let mut updated = 0usize;
    for r in vanilla_rows..cnt {
        let mut code = String::new();
        if let Some(cc) = code_col {
            doc.tables[0].cell_text(r, cc, &mut code);
        }
        let Some(name) = code_to_name.get(&code.trim().to_ascii_lowercase()) else {
            continue;
        };
        for &ci in &text_cols {
            let _ = doc.set_cell(0, r, ci, name);
        }
        updated += 1;
    }
    updated
}

fn build_code_map(cli_tbl: &synaptix_parser::doc::Table, nd_tbl: &synaptix_parser::doc::Table) -> HashMap<String, String> {
    let mut map = HashMap::new();
    let Some(cc) = cli_tbl.cols.iter().position(|c| c.name.eq_ignore_ascii_case("Code")) else {
        return map;
    };
    for r in 0..cli_tbl.count().min(nd_tbl.count()) {
        let mut code = String::new();
        let mut name = String::new();
        cli_tbl.cell_text(r, cc, &mut code);
        nd_tbl.cell_text(r, 0, &mut name);
        let c = code.trim().to_ascii_lowercase();
        let n = name.trim().to_string();
        if !c.is_empty() && !n.is_empty() {
            map.insert(c, n);
        }
    }
    map
}

fn main() {
    let input_root = Path::new(STUDIO_INPUT);
    let vanilla_srv = Path::new(VANILLA_BACKUP).join("Server").join("Script");
    let srv_dir = input_root.join("Server").join("Script");

    let mut ws = ParserWorkspace::new();
    ws.open_folder(input_root).expect("open Studio input");

    let item_doc = Document::open(&input_root.join(r"Client\DataTable\Item.edf"), &ws.reg).unwrap();
    let nd_item = Document::open(&input_root.join(r"Client\DataTable\en-ph\NDItem.edf"), &ws.reg).unwrap();
    let sf_doc = Document::open(&input_root.join(r"Client\DataTable\SkillForce.edf"), &ws.reg).unwrap();
    let nd_sf = Document::open(&input_root.join(r"Client\DataTable\en-ph\NDSkillForce.edf"), &ws.reg).unwrap();
    let ch_doc = Document::open(&input_root.join(r"Client\DataTable\Character.edf"), &ws.reg).unwrap();
    let nd_ch = Document::open(&input_root.join(r"Client\DataTable\en-ph\NDCharacter.edf"), &ws.reg).unwrap();

    let mut total_rows = 0usize;
    for &(ti, stem) in ITEM_STEMS {
        if let (Some(ct), Some(nt)) = (item_doc.tables.get(ti), nd_item.tables.get(ti)) {
            let map = build_code_map(ct, nt);
            total_rows += sync_str_file(&mut ws, &srv_dir, &vanilla_srv, stem, &map);
        }
    }
    for (ti, stem) in [(4, "PotionItemEffect"), (3, "BulletItemEffect"), (1, "Skill")] {
        if let (Some(ct), Some(nt)) = (sf_doc.tables.get(ti), nd_sf.tables.get(ti)) {
            let map = build_code_map(ct, nt);
            total_rows += sync_str_file(&mut ws, &srv_dir, &vanilla_srv, stem, &map);
        }
    }
    if let (Some(ct), Some(nt)) = (ch_doc.tables.get(2), nd_ch.tables.get(2)) {
        let map = build_code_map(ct, nt);
        total_rows += sync_str_file(&mut ws, &srv_dir, &vanilla_srv, "MonsterCharacter", &map);
    }

    let saved = ws.save_all().expect("save_all");
    println!("Synced {total_rows} rows across {} *_str.dat files.", saved.len());
}
