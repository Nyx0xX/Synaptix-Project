use std::path::Path;
use synaptix_parser::codec::Kind;
use synaptix_parser::doc::Document;
use synaptix_parser::schema::Registry;

const LIVE_CLIENT_DT: &str = r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Client\DataTable";
const LIVE_ZONE_SCRIPT: &str = r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Server\Zoneserver\RF_Bin\script";
const LIVE_CSP_SCRIPT: &str = r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Server\CSP\RF_Bin\script";
const STUDIO_INPUT: &str = r"D:\Coding Zone\Synaptix_Project\SynaptixStudio\dist\Synaptix Studio\4.15\Parser\input";
const STUDIO_OUTPUT: &str = r"D:\Coding Zone\Synaptix_Project\SynaptixStudio\dist\Synaptix Studio\4.15\Parser\output";
const BACKUP_CLIENT_DT: &str = r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\_synaptix_backup_455\20261128_090123\Client\DataTable";
const BACKUP_SRV_SCRIPT: &str = r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\_synaptix_backup_455\20261128_090123\Server_Zoneserver_script";

fn is_bad(s: &str) -> bool {
    let t = s.trim();
    t.is_empty() || !t.is_ascii() || t.contains('?') || t.contains("RF455") || t.contains("[]") || t.contains("()")
}

fn main() {
    let (reg, _) = Registry::load_embedded();
    let live_item = Document::open(&Path::new(LIVE_CLIENT_DT).join("Item.edf"), &reg).unwrap();
    let bak_item = Document::open(&Path::new(BACKUP_CLIENT_DT).join("Item.edf"), &reg).unwrap();
    let live_nd = Document::open(&Path::new(LIVE_CLIENT_DT).join("en-ph").join("NDItem.edf"), &reg).unwrap();
    let bak_nd = Document::open(&Path::new(BACKUP_CLIENT_DT).join("en-ph").join("NDItem.edf"), &reg).unwrap();

    let mut item_bad = 0usize;
    let mut nd_bad = 0usize;
    for ti in 0..44.min(live_item.tables.len()) {
        let bt = bak_item.tables.get(ti).map(|t| t.count()).unwrap_or(0);
        let bnt = bak_nd.tables.get(ti).map(|t| t.count()).unwrap_or(0);
        if let Some(nc) = live_item.tables[ti].cols.iter().position(|c| c.name == "Name") {
            for r in bt..live_item.tables[ti].count() {
                let mut s = String::new();
                live_item.tables[ti].cell_text(r, nc, &mut s);
                if is_bad(&s) { item_bad += 1; }
            }
        }
        for r in bnt..live_nd.tables[ti].count() {
            let mut s = String::new();
            live_nd.tables[ti].cell_text(r, 0, &mut s);
            if is_bad(&s) { nd_bad += 1; }
        }
    }

    let mut str_bad = 0usize;
    let mut str_checked = 0usize;
    for e in std::fs::read_dir(LIVE_ZONE_SCRIPT).unwrap().flatten() {
        let p = e.path();
        if !p.is_file() || !p.file_name().and_then(|n| n.to_str()).is_some_and(|n| n.to_ascii_lowercase().ends_with("_str.dat")) {
            continue;
        }
        str_checked += 1;
        let fname = p.file_name().unwrap();
        let bak_cnt = Document::open(&Path::new(BACKUP_SRV_SCRIPT).join(fname), &reg)
            .ok().and_then(|d| d.tables.first().map(|t| t.count())).unwrap_or(0);
        let doc = Document::open(&p, &reg).unwrap();
        let t = &doc.tables[0];
        let cc = t.cols.iter().position(|c| c.name.eq_ignore_ascii_case("Code"));
        for r in bak_cnt..t.count() {
            for (ci, col) in t.cols.iter().enumerate() {
                if Some(ci) != cc && matches!(col.ty.kind, Kind::Str | Kind::Text) {
                    let mut s = String::new();
                    t.cell_text(r, ci, &mut s);
                    if is_bad(&s) { str_bad += 1; }
                }
            }
        }
        // Byte parity check
        let b_zone = std::fs::read(&p).unwrap();
        assert_eq!(b_zone, std::fs::read(Path::new(LIVE_CSP_SCRIPT).join(fname)).unwrap(), "CSP mismatch {fname:?}");
        assert_eq!(b_zone, std::fs::read(Path::new(STUDIO_INPUT).join("Server").join("Script").join(fname)).unwrap(), "Studio input mismatch {fname:?}");
        assert_eq!(b_zone, std::fs::read(Path::new(STUDIO_OUTPUT).join("Server").join("Script").join(fname)).unwrap(), "Studio output mismatch {fname:?}");
    }

    let b_item = std::fs::read(Path::new(LIVE_CLIENT_DT).join("Item.edf")).unwrap();
    let b_nd = std::fs::read(Path::new(LIVE_CLIENT_DT).join("en-ph").join("NDItem.edf")).unwrap();
    for base in [STUDIO_INPUT, STUDIO_OUTPUT] {
        assert_eq!(b_item, std::fs::read(Path::new(base).join("Client").join("DataTable").join("Item.edf")).unwrap());
        assert_eq!(b_nd, std::fs::read(Path::new(base).join("Client").join("DataTable").join("en-ph").join("NDItem.edf")).unwrap());
    }
    let nd_lang_sz = std::fs::metadata(Path::new(LIVE_CLIENT_DT).join("en-ph").join("NDLanguage.edf")).unwrap().len();
    assert_eq!(nd_lang_sz, 234507);

    println!("VERIFY PASS: Item.edf bad={item_bad}, NDItem.edf bad={nd_bad}, *_str.dat checked={str_checked} bad={str_bad}, NDLanguage.edf={nd_lang_sz} B, 100% byte-parity across all 4 trees.");
}
