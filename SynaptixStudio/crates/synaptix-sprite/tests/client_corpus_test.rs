use std::fs;
use std::path::{Path, PathBuf};
use synaptix_sprite::{
    detect_layout, expand_atlas_height, export_contact_sheet_png, patch_subrect_rgba, GridLayout,
    SpriteDocument,
};

const CLIENT_SPRITE_ROOT: &str = r"D:\Coding Zone\Synaptix_Project\RFO_AoP_415\Client\SpriteImage";

fn collect_files(root: &Path, ext_filter: &str, out: &mut Vec<PathBuf>) {
    if let Ok(entries) = fs::read_dir(root) {
        for entry in entries.flatten() {
            let p = entry.path();
            if p.is_dir() {
                collect_files(&p, ext_filter, out);
            } else if p
                .extension()
                .and_then(|s| s.to_str())
                .map(|s| s.eq_ignore_ascii_case(ext_filter))
                .unwrap_or(false)
            {
                out.push(p);
            }
        }
    }
}

#[test]
fn test_full_client_corpus_spr_dds_bmp_and_byte_exact_rebuild() {
    let root = Path::new(CLIENT_SPRITE_ROOT);
    if !root.exists() {
        eprintln!("Skipping client corpus test; folder missing: {}", CLIENT_SPRITE_ROOT);
        return;
    }

    let mut spr_files = Vec::new();
    let mut dds_files = Vec::new();
    let mut bmp_files = Vec::new();
    collect_files(root, "spr", &mut spr_files);
    collect_files(root, "dds", &mut dds_files);
    collect_files(root, "bmp", &mut bmp_files);

    assert!(spr_files.len() >= 307, "Expected at least 307 .spr files, got {}", spr_files.len());
    assert!(dds_files.len() >= 307, "Expected at least 307 .dds files, got {}", dds_files.len());

    let mut total_spr_images = 0usize;
    for fp in &spr_files {
        let orig_bytes = fs::read(fp).expect("read .spr");
        let mut doc = SpriteDocument::open(fp).unwrap_or_else(|e| {
            panic!("Failed to open {}: {}", fp.display(), e);
        });
        let stem = fp
            .file_stem()
            .and_then(|s| s.to_str())
            .unwrap_or("")
            .to_ascii_lowercase();

        for (sec_idx, sec) in doc.sections.iter_mut().enumerate() {
            for (img_idx, img) in sec.images.iter_mut().enumerate() {
                let aw = img.actual_width;
                let ah = img.actual_height;
                img.ensure_decoded().unwrap_or_else(|e| {
                    panic!("Failed to decode {} S{} #{}: {}", fp.display(), sec_idx, img_idx, e);
                });
                let rgba = img.rgba_cache.as_deref().unwrap();
                assert_eq!(rgba.len(), (aw * ah * 4) as usize);
                let _layout = detect_layout(&stem, sec_idx, img_idx, img, rgba);
                total_spr_images += 1;
            }
        }

        let rebuilt = doc.to_spr_bytes().expect("rebuild .spr");
        assert_eq!(
            rebuilt,
            orig_bytes,
            "Round-trip byte mismatch for {}",
            fp.display()
        );
    }
    assert!(
        total_spr_images >= 4795,
        "Expected at least 4,795 embedded .spr textures, got {}",
        total_spr_images
    );
    println!(
        "Verified {} .spr ({} textures, byte-exact roundtrip), {} .dds, {} .bmp",
        spr_files.len(),
        total_spr_images,
        dds_files.len(),
        bmp_files.len()
    );

    for fp in &dds_files {
        let mut doc = SpriteDocument::open(fp).unwrap_or_else(|e| {
            panic!("Failed to open DDS {}: {}", fp.display(), e);
        });
        let img = &mut doc.sections[0].images[0];
        let expected_len = (img.actual_width * img.actual_height * 4) as usize;
        let rgba = img.ensure_decoded().unwrap_or_else(|e| {
            panic!("Failed to decode DDS {}: {}", fp.display(), e);
        });
        assert_eq!(rgba.len(), expected_len);
    }

    for fp in &bmp_files {
        let mut doc = SpriteDocument::open(fp).unwrap_or_else(|e| {
            panic!("Failed to open BMP {}: {}", fp.display(), e);
        });
        let img = &mut doc.sections[0].images[0];
        let expected_len = (img.actual_width * img.actual_height * 4) as usize;
        let rgba = img.ensure_decoded().unwrap();
        assert_eq!(rgba.len(), expected_len);
    }
}

#[test]
fn test_lossless_dxt_block_patching_on_item_spr() {
    let item_path = Path::new(CLIENT_SPRITE_ROOT).join("en-ph").join("item.spr");
    if !item_path.exists() {
        return;
    }

    let mut doc = SpriteDocument::open(&item_path).expect("open item.spr");
    let sheet0 = &mut doc.sections[0].images[0];
    assert_eq!(sheet0.actual_width, 2048);
    assert_eq!(sheet0.actual_height, 2048);
    assert_eq!(
        sheet0.detected_layout,
        GridLayout::UniformCell {
            cell_w: 64,
            cell_h: 64
        }
    );

    let orig_raw = sheet0.raw_data.clone();
    // Patch cell #5 -> col=5, row=0 -> (320, 0, 64, 64)
    let mut patch = vec![0u8; 64 * 64 * 4];
    for px in patch.chunks_exact_mut(4) {
        px[0] = 0x1B;
        px[1] = 0xB8;
        px[2] = 0xBC;
        px[3] = 0xFF;
    }
    patch_subrect_rgba(sheet0, 320, 0, 64, 64, &patch).expect("patch cell #5");
    assert!(sheet0.dirty);

    let blocks_wide = (sheet0.actual_width / 4) as usize;
    let blocks_high = (sheet0.actual_height / 4) as usize;
    assert_eq!(sheet0.raw_data.len(), blocks_wide * blocks_high * 8);

    // Every 8-byte BC1 block outside x in 80..96, y in 0..16 MUST be bit-for-bit identical!
    let mut touched = 0usize;
    for by in 0..blocks_high {
        for bx in 0..blocks_wide {
            let off = (by * blocks_wide + bx) * 8;
            let in_patch = (80..96).contains(&bx) && (0..16).contains(&by);
            if in_patch {
                touched += 1;
            } else {
                assert_eq!(
                    &sheet0.raw_data[off..off + 8],
                    &orig_raw[off..off + 8],
                    "Surrounding block ({},{}) was unexpectedly modified!",
                    bx,
                    by
                );
            }
        }
    }
    assert_eq!(touched, 16 * 16);
}

#[test]
fn test_expand_atlas_height_preserves_item_ids_and_bytes() {
    let item_path = Path::new(CLIENT_SPRITE_ROOT).join("en-ph").join("item.spr");
    if !item_path.exists() {
        return;
    }

    let mut doc = SpriteDocument::open(&item_path).expect("open item.spr");
    let sheet2 = &mut doc.sections[0].images[2];
    assert_eq!(sheet2.width_rf, 1024);
    assert_eq!(sheet2.height_rf, 512);
    assert_eq!(sheet2.raw_data.len(), 262_144);
    let orig_prefix = sheet2.raw_data.clone();

    expand_atlas_height(sheet2, 1024).expect("expand sheet #2 height to 1024");
    assert_eq!(sheet2.width_rf, 1024);
    assert_eq!(sheet2.height_rf, 1024);
    assert_eq!(sheet2.actual_width, 1024);
    assert_eq!(sheet2.actual_height, 1024);
    assert_eq!(sheet2.raw_data.len(), 524_288);
    assert_eq!(&sheet2.raw_data[..262_144], &orig_prefix[..]);
    let (cols, rows, _, _) = sheet2
        .effective_layout()
        .dimensions(sheet2.width_rf, sheet2.height_rf, sheet2.actual_width, sheet2.actual_height);
    assert_eq!(cols, 16);
    assert_eq!(rows, 16);
}

#[test]
fn test_export_contact_sheet_png_on_journal_spr() {
    let journal_path = Path::new(CLIENT_SPRITE_ROOT).join("en-ph").join("journal.spr");
    if !journal_path.exists() {
        return;
    }

    let doc = SpriteDocument::open(&journal_path).expect("open journal.spr");
    let out_png = std::env::temp_dir().join("synaptix_journal_contact_sheet_test.png");
    let _ = fs::remove_file(&out_png);

    let (w, h) = export_contact_sheet_png(&doc, &out_png).expect("export contact sheet png");
    assert!(w >= 800 && h >= 600, "Unexpected contact sheet size {}x{}", w, h);

    let loaded = image::open(&out_png).expect("read exported png");
    assert_eq!(loaded.width(), w);
    assert_eq!(loaded.height(), h);
    let _ = fs::remove_file(&out_png);
}
