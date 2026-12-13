use std::path::Path;
use synaptix_parser::doc::Document;
use synaptix_parser::item_version::{convert_document, detect_item_version, ItemFormatVersion};
use synaptix_parser::joins;
use synaptix_parser::schema::Registry;
use synaptix_parser::workspace::ParserWorkspace;

const AOP_CLIENT: &str = r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Client\DataTable";
const TW_CLIENT: &str = r"D:\Games\RF Online TW 455\CCRPLAY\RFOnline\DataTable";

#[test]
fn aop_415_item_and_nditem_roundtrip_via_rf455() {
    let item_path = Path::new(AOP_CLIENT).join("Item.edf");
    let nd_path = Path::new(AOP_CLIENT).join("en-ph").join("NDItem.edf");
    if !item_path.is_file() || !nd_path.is_file() {
        return;
    }

    let (reg, errs) = Registry::load_embedded();
    assert!(errs.is_empty(), "schema errors: {errs:?}");

    // Item.edf round-trip: AoP 4.15 -> RF 4.55 -> AoP 4.15
    let orig_item_bytes = std::fs::read(&item_path).unwrap();
    let doc_item = Document::open(&item_path, &reg).unwrap();
    if detect_item_version(&doc_item) == Some(ItemFormatVersion::Aop415) {
        assert_eq!(doc_item.tables.len(), 46);

        let (as_455, rep_up) = convert_document(&doc_item, ItemFormatVersion::Rf455, &reg).unwrap();
        assert_eq!(detect_item_version(&as_455), Some(ItemFormatVersion::Rf455));
        assert_eq!(as_455.tables.len(), 47);
        assert_eq!(rep_up.added_blocks, 1);

        let (back_415, rep_dn) = convert_document(&as_455, ItemFormatVersion::Aop415, &reg).unwrap();
        assert_eq!(detect_item_version(&back_415), Some(ItemFormatVersion::Aop415));
        assert_eq!(back_415.tables.len(), 46);
        assert_eq!(rep_dn.dropped_blocks, 1);
        assert_eq!(
            back_415.to_bytes(),
            orig_item_bytes,
            "AoP 4.15 Item.edf must round-trip byte-for-byte via RF 4.55"
        );
    }

    // NDItem.edf round-trip: AoP 4.15 -> RF 4.55 -> AoP 4.15
    let orig_nd_bytes = std::fs::read(&nd_path).unwrap();
    let doc_nd = Document::open(&nd_path, &reg).unwrap();
    if detect_item_version(&doc_nd) == Some(ItemFormatVersion::Aop415) {
        assert_eq!(doc_nd.tables.len(), 91);

        let (nd_455, nd_up) = convert_document(&doc_nd, ItemFormatVersion::Rf455, &reg).unwrap();
        assert_eq!(detect_item_version(&nd_455), Some(ItemFormatVersion::Rf455));
        assert_eq!(nd_455.tables.len(), 93);
        assert_eq!(nd_up.added_blocks, 2);

        let (nd_back, nd_dn) = convert_document(&nd_455, ItemFormatVersion::Aop415, &reg).unwrap();
        assert_eq!(detect_item_version(&nd_back), Some(ItemFormatVersion::Aop415));
        assert_eq!(nd_back.tables.len(), 91);
        assert_eq!(nd_dn.dropped_blocks, 2);
        assert_eq!(
            nd_back.to_bytes(),
            orig_nd_bytes,
            "AoP 4.15 NDItem.edf must round-trip byte-for-byte via RF 4.55"
        );
    }
}

#[test]
fn tw_455_item_and_nditem_open_typed_and_convert_to_415() {
    let item_path = Path::new(TW_CLIENT).join("Item.edf");
    let nd_path = Path::new(TW_CLIENT).join("zh-tw").join("NDItem.edf");
    if !item_path.is_file() || !nd_path.is_file() {
        return;
    }

    let (reg, errs) = Registry::load_embedded();
    assert!(errs.is_empty(), "schema errors: {errs:?}");

    let doc_item = Document::open(&item_path, &reg).unwrap();
    assert_eq!(detect_item_version(&doc_item), Some(ItemFormatVersion::Rf455));
    assert_eq!(doc_item.tables.len(), 47);
    let generic_tables: Vec<&str> = doc_item
        .tables
        .iter()
        .filter(|t| t.generic)
        .map(|t| t.name.as_str())
        .collect();
    assert!(
        generic_tables.is_empty(),
        "All 47 RF 4.55 Item.edf tables must be typed, generic found: {generic_tables:?}"
    );
    assert_eq!(doc_item.tables[1].row_size, 244);
    assert_eq!(doc_item.tables[8].row_size, 248);
    assert_eq!(doc_item.tables[11].row_size, 240);
    assert_eq!(doc_item.tables[35].row_size, 212);
    assert_eq!(doc_item.tables[43].row_size, 252);
    assert_eq!(doc_item.tables[46].name, "MountItem");
    assert_eq!(doc_item.tables[46].count(), 105);

    let doc_nd = Document::open(&nd_path, &reg).unwrap();
    assert_eq!(detect_item_version(&doc_nd), Some(ItemFormatVersion::Rf455));
    assert_eq!(doc_nd.tables.len(), 93);
    assert_eq!(doc_nd.tables[6].count(), 11_614);
    assert_eq!(doc_nd.tables[44].name, "MountItem Names");
    assert_eq!(doc_nd.tables[44].count(), 105);

    // Convert TW 4.55 Item.edf -> AoP 4.15 and verify preserved fields
    let (conv_item, rep) = convert_document(&doc_item, ItemFormatVersion::Aop415, &reg).unwrap();
    assert_eq!(detect_item_version(&conv_item), Some(ItemFormatVersion::Aop415));
    assert_eq!(conv_item.tables.len(), 46);
    assert_eq!(rep.dropped_blocks, 1);
    assert_eq!(conv_item.tables[1].row_size, 240);
    assert_eq!(conv_item.tables[8].row_size, 244);
    assert_eq!(conv_item.tables[11].row_size, 232);
    assert_eq!(conv_item.tables[35].row_size, 180);
    assert_eq!(conv_item.tables[43].row_size, 240);

    // Verify CloakItem BoostSpd preserved at row 0
    let cloak_boost_idx = doc_item.tables[8]
        .cols
        .iter()
        .position(|c| c.name == "BoostSpd")
        .unwrap();
    let conv_boost_idx = conv_item.tables[8]
        .cols
        .iter()
        .position(|c| c.name == "BoostSpd")
        .unwrap();
    let mut orig_s = String::new();
    let mut conv_s = String::new();
    doc_item.tables[8].cell_text(0, cloak_boost_idx, &mut orig_s);
    conv_item.tables[8].cell_text(0, conv_boost_idx, &mut conv_s);
    assert_eq!(orig_s, conv_s, "CloakItem BoostSpd must survive 4.55 -> 4.15");

    // Convert TW 4.55 NDItem.edf -> AoP 4.15
    let (conv_nd, nd_rep) = convert_document(&doc_nd, ItemFormatVersion::Aop415, &reg).unwrap();
    assert_eq!(detect_item_version(&conv_nd), Some(ItemFormatVersion::Aop415));
    assert_eq!(conv_nd.tables.len(), 91);
    assert_eq!(nd_rep.dropped_blocks, 2);

    // Verify sibling NDItem join when opening external TW 4.55 Item.edf in an AoP workspace
    let aop_dir = Path::new(AOP_CLIENT);
    if aop_dir.is_dir() {
        let mut ws = ParserWorkspace::new();
        ws.open_folder(aop_dir).unwrap();
        let tw_np = ws.open_file(&item_path).unwrap();
        let metas = joins::apply_joins(&mut ws, &tw_np, 6).unwrap();
        assert!(!metas.is_empty(), "TW 4.55 WeaponItem should join sibling zh-tw/NDItem.edf");
        let w_tbl = &ws.doc(&tw_np).unwrap().tables[6];
        assert!(!w_tbl.extra.is_empty());
        assert_eq!(w_tbl.extra[0].values.len(), 11_614);
    }
}

fn build_synthetic_chain(blocks: &[(usize, usize, &[u8])]) -> Vec<u8> {
    let mut out = Vec::new();
    for &(count, row_size, rows) in blocks {
        assert_eq!(rows.len(), count * row_size);
        out.extend_from_slice(&(count as u32).to_le_bytes());
        out.extend_from_slice(&(row_size as u32).to_le_bytes());
        out.extend_from_slice(rows);
    }
    out
}

#[test]
fn itemcombine_128_and_124_roundtrip() {
    let (reg, errs) = Registry::load_embedded();
    assert!(errs.is_empty(), "schema errors: {errs:?}");

    let aop_schema = reg
        .candidates("itemcombine.edf", "chain")
        .find(|s| s.name == "ItemCombine (AoP)")
        .expect("AoP ItemCombine schema must be embedded");
    let rf455_schema = reg
        .candidates("itemcombine.edf", "chain")
        .find(|s| s.name == "ItemCombine (RF 4.55)")
        .expect("RF 4.55 ItemCombine schema must be embedded");

    assert_eq!(aop_schema.tables[0].width(), Some(124));
    assert_eq!(rf455_schema.tables[0].width(), Some(128));
    let block1_width = aop_schema.tables[1].width().unwrap();
    assert_eq!(rf455_schema.tables[1].width(), Some(block1_width));

    // Build synthetic 124B AoP ItemCombine.edf (2 rows in block 0, 1 row in block 1)
    let mut b0_124 = vec![0u8; 2 * 124];
    for (r, row) in b0_124.chunks_exact_mut(124).enumerate() {
        for (i, b) in row.iter_mut().enumerate() {
            *b = ((r * 37 + i + 1) & 0xFF) as u8;
        }
    }
    let mut b1 = vec![0u8; block1_width];
    for (i, b) in b1.iter_mut().enumerate() {
        *b = ((i * 13 + 7) & 0xFF) as u8;
    }

    let orig_124_bytes = build_synthetic_chain(&[(2, 124, &b0_124), (1, block1_width, &b1)]);
    let doc_124 = Document::open_bytes(Path::new("ItemCombine.edf"), orig_124_bytes.clone(), &reg).unwrap();
    assert_eq!(detect_item_version(&doc_124), Some(ItemFormatVersion::Aop415));
    assert_eq!(doc_124.tables.len(), 2);
    assert_eq!(doc_124.tables[0].row_size, 124);
    assert!(!doc_124.tables[0].generic);
    assert!(!doc_124.tables[1].generic);

    // 124B AoP -> 128B RF 4.55
    let (doc_455, rep_up) = convert_document(&doc_124, ItemFormatVersion::Rf455, &reg).unwrap();
    assert_eq!(detect_item_version(&doc_455), Some(ItemFormatVersion::Rf455));
    assert_eq!(doc_455.tables.len(), 2);
    assert_eq!(doc_455.tables[0].row_size, 128);
    assert!(!doc_455.tables[0].generic);
    assert_eq!(rep_up.resized_tables, vec![("Combine".to_string(), 124, 128)]);
    for r in 0..2 {
        let src = &b0_124[r * 124..(r + 1) * 124];
        let dst = doc_455.tables[0].row(r);
        assert_eq!(&dst[..8], &src[..8]);
        assert_eq!(&dst[8..12], &[0u8; 4]);
        assert_eq!(&dst[12..128], &src[8..124]);
    }
    assert_eq!(doc_455.tables[1].rows, b1);

    // 128B RF 4.55 -> 124B AoP (byte-for-byte round-trip)
    let (doc_back, rep_dn) = convert_document(&doc_455, ItemFormatVersion::Aop415, &reg).unwrap();
    assert_eq!(detect_item_version(&doc_back), Some(ItemFormatVersion::Aop415));
    assert_eq!(doc_back.tables[0].row_size, 124);
    assert_eq!(rep_dn.resized_tables, vec![("Combine".to_string(), 128, 124)]);
    assert_eq!(doc_back.to_bytes(), orig_124_bytes);

    // Also test 128B with non-zero Unknown_8 at +8 -> 124B -> 128B
    let mut b0_128 = vec![0u8; 128];
    b0_128[..8].copy_from_slice(&[1, 2, 3, 4, 5, 6, 7, 8]);
    b0_128[8..12].copy_from_slice(&[0xAA, 0xBB, 0xCC, 0xDD]);
    b0_128[12..128].fill(0x5A);
    let raw_128 = build_synthetic_chain(&[(1, 128, &b0_128), (1, block1_width, &b1)]);
    let doc_128 = Document::open_bytes(Path::new("ItemCombine.edf"), raw_128, &reg).unwrap();
    assert_eq!(detect_item_version(&doc_128), Some(ItemFormatVersion::Rf455));
    let (conv_124, _) = convert_document(&doc_128, ItemFormatVersion::Aop415, &reg).unwrap();
    assert_eq!(&conv_124.tables[0].row(0)[..8], &[1, 2, 3, 4, 5, 6, 7, 8]);
    assert!(conv_124.tables[0].row(0)[8..124].iter().all(|&b| b == 0x5A));
    assert_eq!(conv_124.tables[1].rows, b1);
}

#[test]
fn rf455_mount_item_schema_layout() {
    let (reg, errs) = Registry::load_embedded();
    assert!(errs.is_empty(), "schema errors: {errs:?}");

    let rf455_item = reg
        .candidates("item.edf", "f1")
        .find(|s| s.name == "Item (RF 4.55)")
        .expect("Item (RF 4.55) schema must be embedded");
    let mount = rf455_item
        .tables
        .iter()
        .find(|t| t.name == "MountItem")
        .expect("MountItem table must exist in Item (RF 4.55)");

    assert_eq!(mount.key, 47);
    assert_eq!(mount.width(), Some(204));

    let fields = mount.resolve().unwrap();
    let names: Vec<&str> = fields.iter().map(|(n, _)| n.as_str()).collect();
    for expected in [
        "EffFlag", "Eff1", "Eff2", "Eff3", "Eff4", "Eff5", "EffPad",
        "Eff1Unit", "Eff2Unit", "Eff3Unit", "Eff4Unit", "Eff5Unit",
    ] {
        assert!(names.contains(&expected), "MountItem missing field {expected}");
    }
    for old in ["Param6", "Param7", "Param8", "Param9", "Param10", "Param11", "Param12"] {
        assert!(!names.contains(&old), "MountItem still has opaque field {old}");
    }
}
