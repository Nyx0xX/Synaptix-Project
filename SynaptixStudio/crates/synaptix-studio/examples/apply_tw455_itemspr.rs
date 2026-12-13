use std::path::Path;

use image::{imageops::FilterType, ImageBuffer, Rgba, RgbaImage};
use synaptix_parser::doc::Document;
use synaptix_parser::schema::Registry;
use synaptix_sprite::codec::patch_subrect_rgba;
use synaptix_sprite::item_atlas::{
    compare_icon_slot_equal, extract_icon_rgba, open_item_spr_lazy, parse_model_hex,
    patch_item_icons,
};

const TW_SPR: &str = r"D:\Games\RF Online TW 455\CCRPLAY\RFOnline\SpriteImage\common\item.spr";
const BAK_SPR: &str = r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\_synaptix_backup_455\20261128_090123\Client\SpriteImage\common\item.spr";
const PNG_DIR: &str = r"D:\Coding Zone\Synaptix_Project\Synaptix SpriteStudio\dist\Synaptix SpriteStudio\output";
const MANTA_PNG: &str = r"D:\Coding Zone\Synaptix_Project\.aether\Specs\Assets\Assets Features\Planned - Custom Creature Mounts\images\Manta_Mount_Icon_512.png";

const DST_SPRS: [&str; 3] = [
    r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Client\SpriteImage\item.spr",
    r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Client\SpriteImage\common\item.spr",
    r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Client\SpriteImage\en-ph\item.spr",
];

const STUDIO_IN_ITEM: &str = r"D:\Coding Zone\Synaptix_Project\Synaptix Studio\dist\Synaptix Studio\4.15\Parser\input\Client\DataTable\Item.edf";
const STUDIO_OUT_ITEM: &str = r"D:\Coding Zone\Synaptix_Project\Synaptix Studio\dist\Synaptix Studio\4.15\Parser\output\Client\DataTable\Item.edf";
const LIVE_ITEM: &str = r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Client\DataTable\Item.edf";

const CONTACT_SHEET_OUT: &str = r"C:\Users\ASUS\.gemini\antigravity\brain\7370fb8d-d3aa-4634-94ff-49db8092959c\verify_tw455_dimensional_icons.png";

fn find_col(t: &synaptix_parser::doc::Table, names: &[&str]) -> Option<usize> {
    for &n in names {
        if let Some(i) = t.cols.iter().position(|c| c.name.eq_ignore_ascii_case(n)) {
            return Some(i);
        }
    }
    None
}

fn read_cell(t: &synaptix_parser::doc::Table, r: usize, c: usize) -> String {
    let mut s = String::new();
    t.cell_text(r, c, &mut s);
    s.trim().to_string()
}

fn load_png_64(path: &Path) -> Vec<u8> {
    let img = image::open(path)
        .unwrap_or_else(|e| panic!("Failed to open PNG {}: {e}", path.display()))
        .to_rgba8();
    if img.width() == 64 && img.height() == 64 {
        img.into_raw()
    } else {
        image::imageops::resize(&img, 64, 64, FilterType::Lanczos3).into_raw()
    }
}

fn blit_cell(canvas: &mut RgbaImage, gx: u32, gy: u32, rgba: &[u8]) {
    let src = ImageBuffer::<Rgba<u8>, _>::from_raw(64, 64, rgba)
        .expect("64x64 RGBA buffer");
    let x0 = gx * 64;
    let y0 = gy * 64;
    for y in 0..64 {
        for x in 0..64 {
            canvas.put_pixel(x0 + x, y0 + y, *src.get_pixel(x, y));
        }
    }
}

fn main() {
    let mut tw_spr = open_item_spr_lazy(Path::new(TW_SPR)).expect("open TW 4.55 item.spr");
    let bak_spr = open_item_spr_lazy(Path::new(BAK_SPR)).expect("open Backup 4.15 item.spr");
    println!(
        "Loaded TW 4.55 item.spr: {} sheets",
        tw_spr.sections[0].images.len()
    );

    // 1. Patch all 18 Dimensional Armor + Wing PNGs into slots 500 (Cora), 501 (Bellato), 502 (Accretia)
    let png_mappings: [(usize, u32, &str); 18] = [
        (13, 500, "icon_sheet_13_idx_384.png"),
        (13, 501, "icon_sheet_13_idx_385.png"),
        (13, 502, "icon_sheet_13_idx_386.png"),
        (14, 500, "icon_sheet_14_idx_384.png"),
        (14, 501, "icon_sheet_14_idx_385.png"),
        (14, 502, "icon_sheet_14_idx_386.png"),
        (15, 500, "icon_sheet_15_idx_384.png"),
        (15, 501, "icon_sheet_15_idx_385.png"),
        (15, 502, "icon_sheet_15_idx_386.png"),
        (16, 500, "icon_sheet_16_idx_384.png"),
        (16, 501, "icon_sheet_16_idx_385.png"),
        (16, 502, "icon_sheet_16_idx_386.png"),
        (17, 500, "icon_sheet_17_idx_384.png"),
        (17, 501, "icon_sheet_17_idx_385.png"),
        (17, 502, "icon_sheet_17_idx_386.png"),
        (19, 500, "icon_sheet_19_idx_350.png"),
        (19, 501, "icon_sheet_19_idx_351.png"),
        (19, 502, "icon_sheet_19_idx_352.png"),
    ];

    for (sheet_idx, slot, png_name) in png_mappings {
        let entry = &mut tw_spr.sections[0].images[sheet_idx];
        let cols = entry.actual_width / 64;
        let x = (slot % cols) * 64;
        let y = (slot / cols) * 64;
        let rgba = load_png_64(&Path::new(PNG_DIR).join(png_name));
        patch_subrect_rgba(entry, x, y, 64, 64, &rgba)
            .unwrap_or_else(|e| panic!("patch sheet {sheet_idx} slot {slot}: {e}"));
    }
    // Also patch Manta Mount icon into Sheet 38 slot 18
    {
        let entry = &mut tw_spr.sections[0].images[38];
        let cols = entry.actual_width / 64;
        let x = (18 % cols) * 64;
        let y = (18 / cols) * 64;
        let rgba = load_png_64(Path::new(MANTA_PNG));
        patch_subrect_rgba(entry, x, y, 64, 64, &rgba).expect("patch Manta sh38:18");
    }
    println!("Patched 18 Dimensional PNGs (500/501/502) + Manta Mount PNG (sh38:18).");

    // 2. Open Item.edf, check ResourceItem 624..627 against Backup vs TW 4.55, and update 18 Dimensional IconIDs
    let (reg, errs) = Registry::load_embedded();
    assert!(errs.is_empty(), "Schema errors: {errs:?}");
    let mut item_doc = Document::open(Path::new(STUDIO_IN_ITEM), &reg).expect("open Item.edf");

    {
        let res_t = &item_doc.tables[17];
        let c_m = find_col(res_t, &["Model"]).unwrap();
        let c_i = find_col(res_t, &["IconID", "IconIdx", "Icon"]).unwrap();
        let mut to_copy = Vec::new();
        for r in 624..=627 {
            if let (Some(m), Ok(i)) = (
                parse_model_hex(&read_cell(res_t, r, c_m)),
                read_cell(res_t, r, c_i).parse::<u32>(),
            ) {
                let eq = compare_icon_slot_equal(&bak_spr, &tw_spr, m, i, 64);
                println!("ResourceItem r={r} model=0x{m:08x} icon={i} identical_in_tw455={eq}");
                if !eq {
                    to_copy.push((m, i));
                }
            }
        }
        if !to_copy.is_empty() {
            let rep = patch_item_icons(&bak_spr, &mut tw_spr, &to_copy, 64)
                .expect("copy ResourceItem custom icons");
            println!("Copied ResourceItem custom icons from backup: {rep:?}");
        }
    }

    // Save patched TW 4.55 item.spr to all 3 Client paths
    for dst in DST_SPRS {
        tw_spr
            .save_to(Path::new(dst))
            .unwrap_or_else(|e| panic!("save {dst}: {e}"));
        println!("Saved {dst}");
    }

    // Update 18 Dimensional items (A=500, B=501, C=502) + Manta Mount (ikevu01 -> 18)
    let edf_updates: [(usize, usize, &str, &str); 19] = [
        (5, 7993, "ihawq01", "500"),
        (5, 7991, "ihbwq01", "501"),
        (5, 7992, "ihcwq01", "502"),
        (1, 7462, "iuawq01", "500"),
        (1, 7460, "iubwq01", "501"),
        (1, 7461, "iucwq01", "502"),
        (2, 7462, "ilawq01", "500"),
        (2, 7460, "ilbwq01", "501"),
        (2, 7461, "ilcwq01", "502"),
        (3, 7462, "igawq01", "500"),
        (3, 7460, "igbwq01", "501"),
        (3, 7461, "igcwq01", "502"),
        (4, 7462, "isawq01", "500"),
        (4, 7460, "isbwq01", "501"),
        (4, 7461, "iscwq01", "502"),
        (8, 2039, "#c010ffff", "500"),
        (8, 2037, "#c110ffff", "501"),
        (8, 2038, "#c210ffff", "502"),
        (8, 2070, "ikevu01", "18"),
    ];
    for (ti, row, expected_code, new_icon) in edf_updates {
        let t = &item_doc.tables[ti];
        let c_code = find_col(t, &["Code"]).unwrap();
        let c_icon = find_col(t, &["IconID", "IconIdx", "Icon"]).unwrap();
        let got_code = read_cell(t, row, c_code);
        assert!(
            got_code.eq_ignore_ascii_case(expected_code),
            "T{ti} row {row}: expected {expected_code}, got {got_code}"
        );
        item_doc
            .set_cell(ti, row, c_icon, new_icon)
            .expect("set IconID");
    }
    item_doc.save(None, false).expect("save Item.edf");
    std::fs::copy(STUDIO_IN_ITEM, STUDIO_OUT_ITEM).expect("copy Item.edf to Studio output");
    std::fs::copy(STUDIO_IN_ITEM, LIVE_ITEM).expect("copy Item.edf to Live Client");
    println!("Updated 18 Dimensional IconIDs in Item.edf and deployed to Studio output & Live Client.");

    // 3. Re-open saved common/item.spr and generate 3x7 verification contact sheet PNG
    let mut verify_spr = open_item_spr_lazy(Path::new(DST_SPRS[1])).expect("re-open saved item.spr");
    let mut canvas = RgbaImage::new(3 * 64, 7 * 64);

    let mut row_items: Vec<(u32, u32)> = Vec::new();
    for &(ti, row, _, _) in &edf_updates[..18] {
        let t = &item_doc.tables[ti];
        let c_m = find_col(t, &["Model"]).unwrap();
        let c_i = find_col(t, &["IconID", "IconIdx", "Icon"]).unwrap();
        let m = parse_model_hex(&read_cell(t, row, c_m)).unwrap();
        let i = read_cell(t, row, c_i).parse::<u32>().unwrap();
        row_items.push((m, i));
    }
    for (idx, (m, i)) in row_items.into_iter().enumerate() {
        let (_, _, rgba) = extract_icon_rgba(&mut verify_spr, m, i, 64)
            .unwrap()
            .unwrap_or_else(|| panic!("missing icon for idx {idx}"));
        blit_cell(&mut canvas, (idx % 3) as u32, (idx / 3) as u32, &rgba);
    }

    // Row 6: [0]=iwswm75, [1]=TW455 Helmet r=8344 (sh13:384), [2]=Mount sh38:1
    for (gx, (ti, row)) in [(0u32, (6usize, 11095usize)), (1u32, (5usize, 8344usize))] {
        let t = &item_doc.tables[ti];
        let c_m = find_col(t, &["Model"]).unwrap();
        let c_i = find_col(t, &["IconID", "IconIdx", "Icon"]).unwrap();
        let m = parse_model_hex(&read_cell(t, row, c_m)).unwrap();
        let i = read_cell(t, row, c_i).parse::<u32>().unwrap();
        let (_, _, rgba) = extract_icon_rgba(&mut verify_spr, m, i, 64)
            .unwrap()
            .unwrap_or_else(|| panic!("missing row 6 icon {gx}"));
        blit_cell(&mut canvas, gx, 6, &rgba);
    }
    {
        let sh38 = &mut verify_spr.sections[0].images[38];
        let tex_w = sh38.actual_width as usize;
        let full = sh38.ensure_decoded().expect("decode sh38");
        let mut cell = Vec::with_capacity(64 * 64 * 4);
        for y in 0..64usize {
            let off = (y * tex_w + 18 * 64) * 4;
            cell.extend_from_slice(&full[off..off + 64 * 4]);
        }
        blit_cell(&mut canvas, 2, 6, &cell);
    }

    canvas
        .save(CONTACT_SHEET_OUT)
        .expect("save verification contact sheet");
    println!("Saved contact sheet to {CONTACT_SHEET_OUT}");
}
