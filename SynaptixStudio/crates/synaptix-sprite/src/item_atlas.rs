use crate::codec::{decode_rgba, patch_subrect_rgba};
use crate::format::{SprSection, SpriteDocument, SpriteEntry, SpriteError, MAX_TEXTURE_DIM};
use crate::ops::{create_blank_sprite, expand_atlas_height};
use std::collections::HashSet;
use std::fs;
use std::path::Path;

/// Resolved atlas slot coordinates for an RF Online item icon.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct ItemIconSlot {
    pub sheet_idx: usize,
    pub local_icon: u32,
    pub col: u32,
    pub row: u32,
    pub x: u32,
    pub y: u32,
    pub cell_size: u32,
}

/// Summary statistics returned by [`patch_item_icons`].
#[derive(Debug, Clone, Copy, Default, PartialEq, Eq)]
pub struct IconPatchResult {
    pub patched_slots: usize,
    pub skipped_identical: usize,
    pub expanded_sheets: usize,
    pub appended_sheets: usize,
}

/// Parses a hex model ID string (trims whitespace, strips optional `0x`/`0X`, parses base-16 `u32`).
pub fn parse_model_hex(model_hex: &str) -> Option<u32> {
    let s = model_hex.trim();
    let s = s
        .strip_prefix("0x")
        .or_else(|| s.strip_prefix("0X"))
        .unwrap_or(s);
    if s.is_empty() {
        return None;
    }
    u32::from_str_radix(s, 16).ok()
}

/// Resolves `(sheet_idx, local_icon_idx)` matching `RF_Online_415.bin.c` `sub_747400`.
pub fn resolve_item_icon_sheet(model_id: u32, icon_id: u32) -> Option<(usize, u32)> {
    let top = (model_id >> 28) & 0xF;
    let sub16 = (model_id & 0xF0000) >> 16;
    let sub8 = (model_id & 0xFF00) >> 8;
    let mut local_icon = icon_id;

    let sheet = match top {
        0 => match sub16 {
            0 => {
                const TABLE: [usize; 10] = [13, 13, 14, 15, 16, 17, 19, 18, 19, 19];
                *TABLE.get(sub8 as usize)?
            }
            1 => {
                if matches!(sub8, 29..=31) {
                    30
                } else {
                    0
                }
            }
            2 => match sub8 {
                3 | 4 | 14 => 4,
                13 => 34,
                _ => 5,
            },
            3 => {
                const TABLE: [usize; 30] = [
                    7, 8, 12, 8, 9, 6, 10, 11, 11, 11, 11, 20, 21, 22, 25, 29, 31, 0, 33, 30, 30,
                    30, 35, 36, 37, 8, 8, 8, 8, 8,
                ];
                let mut s = *TABLE.get(sub8 as usize)?;
                if s == 12 && local_icon > 0x3FF {
                    s = 37;
                    local_icon -= 1024;
                }
                s
            }
            4 => {
                if sub8 <= 5 {
                    3
                } else {
                    23
                }
            }
            _ => return None,
        },
        1 => 1,
        2 => 26,
        3 => 2,
        4 => 24,
        6 => 27,
        7 => 28,
        8 => 32,
        _ => return None,
    };

    Some((sheet, local_icon))
}

/// Resolves the pixel coordinates of an item icon inside `doc.sections[0]`.
pub fn resolve_slot_in_doc(
    doc: &SpriteDocument,
    model_id: u32,
    icon_id: u32,
    cell_size: u32,
) -> Option<ItemIconSlot> {
    if cell_size == 0 {
        return None;
    }
    let (sheet_idx, local_icon) = resolve_item_icon_sheet(model_id, icon_id)?;
    let entry = doc.sections.first()?.images.get(sheet_idx)?;
    let cols = entry.actual_width / cell_size;
    if cols == 0 {
        return None;
    }
    let col = local_icon % cols;
    let row = local_icon / cols;
    let x = col * cell_size;
    let y = row * cell_size;

    Some(ItemIconSlot {
        sheet_idx,
        local_icon,
        col,
        row,
        x,
        y,
        cell_size,
    })
}

/// Opens a `.spr` file without pre-decoding all atlas sheets into RGBA.
pub fn open_item_spr_lazy(path: &Path) -> Result<SpriteDocument, SpriteError> {
    let bytes = fs::read(path)?;
    let ext = path
        .extension()
        .and_then(|s| s.to_str())
        .unwrap_or("")
        .to_ascii_lowercase();
    SpriteDocument::from_bytes(path.to_path_buf(), &ext, &bytes)
}

fn is_block_aligned(entry: &SpriteEntry, x: u32, y: u32, cell_size: u32) -> Option<usize> {
    let bs = entry.format.block_size()?;
    if x.is_multiple_of(4) && y.is_multiple_of(4) && cell_size.is_multiple_of(4) {
        Some(bs)
    } else {
        None
    }
}

fn copy_rgba_subrect(
    full_rgba: &[u8],
    tex_w: u32,
    x: u32,
    y: u32,
    w: u32,
    h: u32,
) -> Vec<u8> {
    let row_bytes = (w as usize) * 4;
    let stride = (tex_w as usize) * 4;
    let mut out = Vec::with_capacity(row_bytes * (h as usize));
    for row in 0..h as usize {
        let off = ((y as usize + row) * stride) + (x as usize) * 4;
        out.extend_from_slice(&full_rgba[off..off + row_bytes]);
    }
    out
}

fn extract_entry_cell_rgba_readonly(
    entry: &SpriteEntry,
    x: u32,
    y: u32,
    cell_size: u32,
) -> Result<Vec<u8>, SpriteError> {
    if let Some(bs) = is_block_aligned(entry, x, y, cell_size) {
        let blocks_wide = (entry.actual_width as usize).div_ceil(4);
        let blocks_tall = (entry.actual_height as usize).div_ceil(4);
        let expected_len = blocks_wide * blocks_tall * bs;
        if entry.raw_data.len() < expected_len {
            return Err(SpriteError::TruncatedPayload {
                expected: expected_len,
                actual: entry.raw_data.len(),
            });
        }
        let cell_blocks_w = (cell_size as usize) / 4;
        let cell_blocks_h = (cell_size as usize) / 4;
        let bx0 = (x as usize) / 4;
        let by0 = (y as usize) / 4;
        let mut sub_blocks = Vec::with_capacity(cell_blocks_w * cell_blocks_h * bs);
        for by in by0..(by0 + cell_blocks_h) {
            let start = (by * blocks_wide + bx0) * bs;
            let end = start + cell_blocks_w * bs;
            sub_blocks.extend_from_slice(&entry.raw_data[start..end]);
        }
        return decode_rgba(entry.format, cell_size, cell_size, &sub_blocks);
    }

    if let Some(cached) = entry.rgba_cache.as_deref() {
        return Ok(copy_rgba_subrect(
            cached,
            entry.actual_width,
            x,
            y,
            cell_size,
            cell_size,
        ));
    }

    let full_rgba = decode_rgba(
        entry.format,
        entry.actual_width,
        entry.actual_height,
        &entry.raw_data,
    )?;
    Ok(copy_rgba_subrect(
        &full_rgba,
        entry.actual_width,
        x,
        y,
        cell_size,
        cell_size,
    ))
}

/// Extracted single-slot RGBA payload `(width, height, rgba_bytes)`.
pub type ExtractedIconRgba = (u32, u32, Vec<u8>);

/// Extracts a single `(cell_size, cell_size, rgba)` icon without decoding the entire atlas sheet
/// when the sheet uses a 4x4 block-compressed format (`DXT1`/`DXT3`/`DXT5`) aligned to 4px.
pub fn extract_icon_rgba(
    doc: &mut SpriteDocument,
    model_id: u32,
    icon_id: u32,
    cell_size: u32,
) -> Result<Option<ExtractedIconRgba>, SpriteError> {
    let Some(slot) = resolve_slot_in_doc(doc, model_id, icon_id, cell_size) else {
        return Ok(None);
    };
    let entry = &mut doc.sections[0].images[slot.sheet_idx];
    if slot.x + cell_size > entry.actual_width || slot.y + cell_size > entry.actual_height {
        return Ok(None);
    }

    if is_block_aligned(entry, slot.x, slot.y, cell_size).is_some() {
        let rgba = extract_entry_cell_rgba_readonly(entry, slot.x, slot.y, cell_size)?;
        return Ok(Some((cell_size, cell_size, rgba)));
    }

    let tex_w = entry.actual_width;
    let full_rgba = entry.ensure_decoded()?;
    let rgba = copy_rgba_subrect(
        full_rgba,
        tex_w,
        slot.x,
        slot.y,
        cell_size,
        cell_size,
    );
    Ok(Some((cell_size, cell_size, rgba)))
}

/// Compares an icon slot between `donor_spr` and `target_spr`.
/// Uses zero-decode raw block comparison when both sheets share the same 4px-aligned DXT format.
pub fn compare_icon_slot_equal(
    donor_spr: &SpriteDocument,
    target_spr: &SpriteDocument,
    model_id: u32,
    icon_id: u32,
    cell_size: u32,
) -> bool {
    let (Some(d_slot), Some(t_slot)) = (
        resolve_slot_in_doc(donor_spr, model_id, icon_id, cell_size),
        resolve_slot_in_doc(target_spr, model_id, icon_id, cell_size),
    ) else {
        return false;
    };

    let d_entry = &donor_spr.sections[0].images[d_slot.sheet_idx];
    let t_entry = &target_spr.sections[0].images[t_slot.sheet_idx];

    if d_slot.x + cell_size > d_entry.actual_width
        || d_slot.y + cell_size > d_entry.actual_height
        || t_slot.x + cell_size > t_entry.actual_width
        || t_slot.y + cell_size > t_entry.actual_height
    {
        return false;
    }

    if d_entry.format == t_entry.format {
        if let Some(bs) = is_block_aligned(d_entry, d_slot.x, d_slot.y, cell_size)
            .filter(|_| is_block_aligned(t_entry, t_slot.x, t_slot.y, cell_size).is_some())
        {
            let d_bw = (d_entry.actual_width as usize).div_ceil(4);
            let t_bw = (t_entry.actual_width as usize).div_ceil(4);
            let d_needed = d_bw * (d_entry.actual_height as usize).div_ceil(4) * bs;
            let t_needed = t_bw * (t_entry.actual_height as usize).div_ceil(4) * bs;
            if d_entry.raw_data.len() < d_needed || t_entry.raw_data.len() < t_needed {
                return false;
            }
            let cell_bw = (cell_size as usize) / 4;
            let cell_bh = (cell_size as usize) / 4;
            let d_bx0 = (d_slot.x as usize) / 4;
            let d_by0 = (d_slot.y as usize) / 4;
            let t_bx0 = (t_slot.x as usize) / 4;
            let t_by0 = (t_slot.y as usize) / 4;

            for row in 0..cell_bh {
                let d_start = ((d_by0 + row) * d_bw + d_bx0) * bs;
                let t_start = ((t_by0 + row) * t_bw + t_bx0) * bs;
                let row_len = cell_bw * bs;
                if d_entry.raw_data[d_start..d_start + row_len]
                    != t_entry.raw_data[t_start..t_start + row_len]
                {
                    return false;
                }
            }
            return true;
        }
    }

    let Ok(d_rgba) = extract_entry_cell_rgba_readonly(d_entry, d_slot.x, d_slot.y, cell_size)
    else {
        return false;
    };
    let Ok(t_rgba) = extract_entry_cell_rgba_readonly(t_entry, t_slot.x, t_slot.y, cell_size)
    else {
        return false;
    };
    d_rgba == t_rgba
}

/// Patches a batch of `(model_id, icon_id)` slots from `donor_spr` into `target_spr`.
/// Appends missing sheets, expands atlas heights (power-of-two) when needed, and copies
/// raw compressed blocks directly when formats and 4px alignment match.
pub fn patch_item_icons(
    donor_spr: &SpriteDocument,
    target_spr: &mut SpriteDocument,
    items: &[(u32, u32)],
    cell_size: u32,
) -> Result<IconPatchResult, SpriteError> {
    if cell_size == 0 {
        return Err(SpriteError::InvalidDimensions(cell_size, cell_size));
    }
    if donor_spr.sections.is_empty() {
        return Ok(IconPatchResult::default());
    }
    if target_spr.sections.is_empty() {
        target_spr.sections.push(SprSection { images: Vec::new() });
    }

    let mut seen = HashSet::with_capacity(items.len());
    let mut result = IconPatchResult::default();

    for &(model_id, icon_id) in items {
        if !seen.insert((model_id, icon_id)) {
            continue;
        }

        let Some(d_slot) = resolve_slot_in_doc(donor_spr, model_id, icon_id, cell_size) else {
            continue;
        };
        let d_entry = &donor_spr.sections[0].images[d_slot.sheet_idx];
        let d_end_x = match d_slot.x.checked_add(cell_size) {
            Some(v) => v,
            None => continue,
        };
        let d_end_y = match d_slot.y.checked_add(cell_size) {
            Some(v) => v,
            None => continue,
        };
        if d_end_x > d_entry.actual_width || d_end_y > d_entry.actual_height {
            continue;
        }

        while target_spr.sections[0].images.len() <= d_slot.sheet_idx {
            let next_idx = target_spr.sections[0].images.len();
            let tmpl = donor_spr.sections[0]
                .images
                .get(next_idx)
                .unwrap_or(d_entry);
            let blank = create_blank_sprite(
                tmpl.format,
                tmpl.width_rf,
                tmpl.height_rf,
                tmpl.actual_width,
                tmpl.actual_height,
            )?;
            target_spr.sections[0].images.push(blank);
            result.appended_sheets += 1;
        }

        let Some(t_slot) = resolve_slot_in_doc(target_spr, model_id, icon_id, cell_size) else {
            continue;
        };
        let t_entry = &mut target_spr.sections[0].images[d_slot.sheet_idx];

        let t_end_x = t_slot.x.checked_add(cell_size).ok_or_else(|| {
            SpriteError::InvalidOperation(format!(
                "Icon slot x={} + cell_size={} overflows u32",
                t_slot.x, cell_size
            ))
        })?;
        if t_end_x > t_entry.actual_width {
            return Err(SpriteError::InvalidOperation(format!(
                "Icon slot x={} + cell_size={} exceeds target sheet {} width {}",
                t_slot.x, cell_size, d_slot.sheet_idx, t_entry.actual_width
            )));
        }

        let needed_h = t_slot.y.checked_add(cell_size).ok_or_else(|| {
            SpriteError::InvalidOperation(format!(
                "Icon slot y={} + cell_size={} overflows u32",
                t_slot.y, cell_size
            ))
        })?;
        if needed_h > t_entry.actual_height {
            let new_h = needed_h
                .checked_next_power_of_two()
                .filter(|&h| h <= MAX_TEXTURE_DIM)
                .ok_or(SpriteError::InvalidDimensions(t_entry.actual_width, needed_h))?;
            expand_atlas_height(t_entry, new_h)?;
            result.expanded_sheets += 1;
        }

        if d_entry.format == t_entry.format {
            if let Some(bs) = is_block_aligned(d_entry, d_slot.x, d_slot.y, cell_size)
                .filter(|_| is_block_aligned(t_entry, t_slot.x, t_slot.y, cell_size).is_some())
            {
                let d_bw = (d_entry.actual_width as usize).div_ceil(4);
                let t_bw = (t_entry.actual_width as usize).div_ceil(4);
                let d_needed = d_bw * (d_entry.actual_height as usize).div_ceil(4) * bs;
                let t_needed = t_bw * (t_entry.actual_height as usize).div_ceil(4) * bs;
                if d_entry.raw_data.len() < d_needed {
                    return Err(SpriteError::TruncatedPayload {
                        expected: d_needed,
                        actual: d_entry.raw_data.len(),
                    });
                }
                if t_entry.raw_data.len() < t_needed {
                    return Err(SpriteError::TruncatedPayload {
                        expected: t_needed,
                        actual: t_entry.raw_data.len(),
                    });
                }

                let cell_bw = (cell_size as usize) / 4;
                let cell_bh = (cell_size as usize) / 4;
                let d_bx0 = (d_slot.x as usize) / 4;
                let d_by0 = (d_slot.y as usize) / 4;
                let t_bx0 = (t_slot.x as usize) / 4;
                let t_by0 = (t_slot.y as usize) / 4;
                let row_len = cell_bw * bs;

                let mut identical = true;
                for row in 0..cell_bh {
                    let d_start = ((d_by0 + row) * d_bw + d_bx0) * bs;
                    let t_start = ((t_by0 + row) * t_bw + t_bx0) * bs;
                    if d_entry.raw_data[d_start..d_start + row_len]
                        != t_entry.raw_data[t_start..t_start + row_len]
                    {
                        identical = false;
                        break;
                    }
                }

                if identical {
                    result.skipped_identical += 1;
                    continue;
                }

                for row in 0..cell_bh {
                    let d_start = ((d_by0 + row) * d_bw + d_bx0) * bs;
                    let t_start = ((t_by0 + row) * t_bw + t_bx0) * bs;
                    t_entry.raw_data[t_start..t_start + row_len]
                        .copy_from_slice(&d_entry.raw_data[d_start..d_start + row_len]);
                }
                t_entry.rgba_cache = None;
                t_entry.dirty = true;
                result.patched_slots += 1;
                continue;
            }
        }

        let donor_rgba = extract_entry_cell_rgba_readonly(d_entry, d_slot.x, d_slot.y, cell_size)?;
        let target_rgba = extract_entry_cell_rgba_readonly(t_entry, t_slot.x, t_slot.y, cell_size)?;
        if donor_rgba == target_rgba {
            result.skipped_identical += 1;
            continue;
        }

        patch_subrect_rgba(
            t_entry,
            t_slot.x,
            t_slot.y,
            cell_size,
            cell_size,
            &donor_rgba,
        )?;
        t_entry.rgba_cache = None;
        t_entry.dirty = true;
        result.patched_slots += 1;
    }

    Ok(result)
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::format::{ContainerKind, D3dFormat, SPR_MAGIC};
    use std::path::PathBuf;

    fn make_doc(images: Vec<SpriteEntry>) -> SpriteDocument {
        SpriteDocument {
            path: PathBuf::from("Item.spr"),
            kind: ContainerKind::Spr { magic: SPR_MAGIC },
            sections: vec![SprSection { images }],
        }
    }

    #[test]
    fn test_parse_model_hex() {
        assert_eq!(parse_model_hex("0x00030200"), Some(0x0003_0200));
        assert_eq!(parse_model_hex("  0X80000001  "), Some(0x8000_0001));
        assert_eq!(parse_model_hex("10000000"), Some(0x1000_0000));
        assert_eq!(parse_model_hex(""), None);
        assert_eq!(parse_model_hex("0xZZ"), None);
    }

    #[test]
    fn test_resolve_item_icon_sheet_and_overflow() {
        // top=0, sub16=0, sub8=0..9
        assert_eq!(resolve_item_icon_sheet(0x0000_0000, 5), Some((13, 5)));
        assert_eq!(resolve_item_icon_sheet(0x0000_0900, 1), Some((19, 1)));
        assert_eq!(resolve_item_icon_sheet(0x0000_0A00, 1), None);

        // top=0, sub16=1
        assert_eq!(resolve_item_icon_sheet(0x0001_1D00, 3), Some((30, 3))); // sub8=29
        assert_eq!(resolve_item_icon_sheet(0x0001_0000, 3), Some((0, 3)));

        // top=0, sub16=2
        assert_eq!(resolve_item_icon_sheet(0x0002_0300, 7), Some((4, 7)));
        assert_eq!(resolve_item_icon_sheet(0x0002_0D00, 7), Some((34, 7)));
        assert_eq!(resolve_item_icon_sheet(0x0002_0000, 7), Some((5, 7)));

        // top=0, sub16=3, sub8=2 -> sheet 12, with overflow > 0x3FF -> sheet 37, local - 1024
        assert_eq!(resolve_item_icon_sheet(0x0003_0200, 1023), Some((12, 1023)));
        assert_eq!(resolve_item_icon_sheet(0x0003_0200, 1024), Some((37, 0)));
        assert_eq!(resolve_item_icon_sheet(0x0003_0200, 1030), Some((37, 6)));
        assert_eq!(resolve_item_icon_sheet(0x0003_1E00, 0), None); // sub8=30

        // top=0, sub16=4
        assert_eq!(resolve_item_icon_sheet(0x0004_0500, 2), Some((3, 2)));
        assert_eq!(resolve_item_icon_sheet(0x0004_0600, 2), Some((23, 2)));

        // top=1..8
        assert_eq!(resolve_item_icon_sheet(0x1000_0000, 9), Some((1, 9)));
        assert_eq!(resolve_item_icon_sheet(0x2000_0000, 9), Some((26, 9)));
        assert_eq!(resolve_item_icon_sheet(0x3000_0000, 9), Some((2, 9)));
        assert_eq!(resolve_item_icon_sheet(0x4000_0000, 9), Some((24, 9)));
        assert_eq!(resolve_item_icon_sheet(0x5000_0000, 9), None);
        assert_eq!(resolve_item_icon_sheet(0x6000_0000, 9), Some((27, 9)));
        assert_eq!(resolve_item_icon_sheet(0x7000_0000, 9), Some((28, 9)));
        assert_eq!(resolve_item_icon_sheet(0x8000_0000, 9), Some((32, 9)));
    }

    #[test]
    fn test_extract_icon_rgba_single_cell_dxt1_without_full_decode() {
        // Sheet 1 (top=1) 128x128 DXT1, 2x2 grid of 64x64 cells.
        let mut sheet0 = create_blank_sprite(D3dFormat::Dxt1, 64, 64, 64, 64).unwrap();
        let mut sheet1 = create_blank_sprite(D3dFormat::Dxt1, 128, 128, 128, 128).unwrap();
        sheet0.rgba_cache = None;
        sheet1.rgba_cache = None;

        // Paint cell (col=1, row=1) -> icon_id=3 at (64, 64) with solid red.
        let red_cell = [255u8, 0, 0, 255].repeat(64 * 64);
        patch_subrect_rgba(&mut sheet1, 64, 64, 64, 64, &red_cell).unwrap();
        sheet1.rgba_cache = None; // Ensure cache is empty before extraction.

        let mut doc = make_doc(vec![sheet0, sheet1]);
        let extracted = extract_icon_rgba(&mut doc, 0x1000_0000, 3, 64)
            .unwrap()
            .expect("slot should extract");

        assert_eq!(extracted.0, 64);
        assert_eq!(extracted.1, 64);
        assert_eq!(extracted.2.len(), 64 * 64 * 4);
        // Verify red pixel (DXT1 quantized red is ~255,0,0,255)
        assert!(extracted.2[0] > 240);
        assert!(extracted.2[1] < 16);
        assert!(extracted.2[2] < 16);
        // Fast path must NOT populate full sheet rgba_cache.
        assert!(doc.sections[0].images[1].rgba_cache.is_none());
    }

    #[test]
    fn test_compare_icon_slot_equal_raw_blocks() {
        let mut donor_s0 = create_blank_sprite(D3dFormat::Dxt1, 128, 128, 128, 128).unwrap();
        let mut target_s0 = create_blank_sprite(D3dFormat::Dxt1, 128, 128, 128, 128).unwrap();

        let blue_cell = [0u8, 0, 255, 255].repeat(64 * 64);
        patch_subrect_rgba(&mut donor_s0, 64, 0, 64, 64, &blue_cell).unwrap();
        patch_subrect_rgba(&mut target_s0, 64, 0, 64, 64, &blue_cell).unwrap();
        donor_s0.rgba_cache = None;
        target_s0.rgba_cache = None;

        let donor = make_doc(vec![donor_s0]);
        let target = make_doc(vec![target_s0]);

        // top=0, sub16=1, sub8=0 -> sheet 0
        assert!(compare_icon_slot_equal(&donor, &target, 0x0001_0000, 1, 64));
        // icon 0 in donor is blank vs blank in target -> equal
        assert!(compare_icon_slot_equal(&donor, &target, 0x0001_0000, 0, 64));

        // Corrupt 1 byte in target's slot (64,0)
        let mut target_diff = target.clone();
        let blocks_wide = 128 / 4;
        let bx = 64 / 4;
        target_diff.sections[0].images[0].raw_data[bx * 8] ^= 0xFF;
        assert!(!compare_icon_slot_equal(
            &donor,
            &target_diff,
            0x0001_0000,
            1,
            64
        ));
        let _ = blocks_wide;
    }

    #[test]
    fn test_patch_item_icons_expands_and_appends_sheets() {
        // Donor has 2 sheets:
        // sheet 0: 128x256 DXT1 (2 cols x 4 rows of 64x64)
        // sheet 1: 128x128 DXT1 (2 cols x 2 rows of 64x64)
        let mut d0 = create_blank_sprite(D3dFormat::Dxt1, 128, 256, 128, 256).unwrap();
        let mut d1 = create_blank_sprite(D3dFormat::Dxt1, 128, 128, 128, 128).unwrap();
        let green = [0u8, 255, 0, 255].repeat(64 * 64);
        let red = [255u8, 0, 0, 255].repeat(64 * 64);
        // icon 5 on sheet 0 -> col=1, row=2 -> (64, 128)
        patch_subrect_rgba(&mut d0, 64, 128, 64, 64, &green).unwrap();
        // icon 2 on sheet 1 -> col=0, row=1 -> (0, 64)
        patch_subrect_rgba(&mut d1, 0, 64, 64, 64, &red).unwrap();
        let donor = make_doc(vec![d0, d1]);

        // Target has only sheet 0 at 128x128 (so icon 5 at y=128 needs expansion to 256,
        // and sheet 1 needs to be appended).
        let t0 = create_blank_sprite(D3dFormat::Dxt1, 128, 128, 128, 128).unwrap();
        let mut target = make_doc(vec![t0]);

        let items = [
            (0x0001_0000, 5), // sheet 0, icon 5 (needs expand 128 -> 256)
            (0x0001_0000, 5), // duplicate, should be deduped
            (0x0001_0000, 0), // sheet 0, icon 0 (identical blank)
            (0x1000_0000, 2), // sheet 1, icon 2 (needs sheet append)
        ];

        let res = patch_item_icons(&donor, &mut target, &items, 64).unwrap();
        assert_eq!(res.appended_sheets, 1);
        assert_eq!(res.expanded_sheets, 1);
        assert_eq!(res.skipped_identical, 1);
        assert_eq!(res.patched_slots, 2);

        assert_eq!(target.sections[0].images.len(), 2);
        assert_eq!(target.sections[0].images[0].actual_height, 256);
        assert!(target.sections[0].images[0].dirty);
        assert!(target.sections[0].images[0].rgba_cache.is_none());
        assert!(compare_icon_slot_equal(&donor, &target, 0x0001_0000, 5, 64));
        assert!(compare_icon_slot_equal(&donor, &target, 0x1000_0000, 2, 64));
    }
}
