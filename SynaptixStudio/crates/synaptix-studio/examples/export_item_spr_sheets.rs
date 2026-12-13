use std::fmt::Write;
use std::path::Path;

use synaptix_sprite::item_atlas::open_item_spr_lazy;
use synaptix_sprite::ops::batch_export_cells;

const SRC_SPR: &str =
    r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Client\SpriteImage\common\item.spr";
const OUT_DIR: &str =
    r"D:\Coding Zone\Synaptix_Project\Synaptix Studio\dist\Synaptix Studio\4.15\Sprite\output\item_sheets";

fn main() {
    let doc = open_item_spr_lazy(Path::new(SRC_SPR)).expect("open live item.spr");
    let out_dir = Path::new(OUT_DIR);
    let count = batch_export_cells(&doc, "item", out_dir, false).expect("batch export sheets");

    let mut json = String::from("{\n  \"source\": \"RFO_AoP_415/Client/SpriteImage/common/item.spr\",\n  \"cell_size\": 64,\n  \"sheets\": [\n");
    let imgs = &doc.sections[0].images;
    for (idx, img) in imgs.iter().enumerate() {
        let w = img.width_rf.max(1).min(img.actual_width);
        let h = img.height_rf.max(1).min(img.actual_height);
        let cols = w / 64;
        let rows = h / 64;
        let comma = if idx + 1 < imgs.len() { "," } else { "" };
        let _ = writeln!(
            json,
            "    {{\"sheet\": {idx}, \"file\": \"item_s0_m{idx}.png\", \"width\": {w}, \"height\": {h}, \"cols\": {cols}, \"rows\": {rows}, \"format\": \"{}\"}}{comma}",
            img.format.short_label()
        );
    }
    json.push_str("  ]\n}\n");
    std::fs::write(out_dir.join("manifest.json"), json).expect("write manifest.json");
    println!("Exported {count} sheet PNGs + manifest.json to {OUT_DIR}");
}
