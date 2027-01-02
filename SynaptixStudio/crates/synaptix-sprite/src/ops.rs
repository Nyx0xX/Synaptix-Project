use crate::autodetect::GridLayout;
use crate::codec::{decode_rgba, encode_full};
use crate::format::{D3dFormat, SpriteDocument, SpriteEntry, SpriteError, MAX_TEXTURE_DIM};
use image::imageops::FilterType;
use image::RgbaImage;
use rayon::prelude::*;
use std::fs;
use std::path::Path;

pub fn build_dds_header(
    format: D3dFormat,
    width: u32,
    height: u32,
    linear_or_pitch: u32,
) -> Result<[u8; 128], SpriteError> {
    let mut hdr = [0u8; 128];
    hdr[0..4].copy_from_slice(b"DDS ");
    hdr[4..8].copy_from_slice(&124u32.to_le_bytes()); // dwSize
    // DDSD_CAPS | DDSD_HEIGHT | DDSD_WIDTH | DDSD_PIXELFORMAT | DDSD_LINEARSIZE / PITCH
    let (flags, pitch_or_linear_size): (u32, u32) = if format.block_size().is_some() {
        (0x0008_1007, linear_or_pitch)
    } else {
        let bpp = format
            .bytes_per_pixel()
            .ok_or_else(|| SpriteError::UnsupportedD3dFormat(format.label()))?;
        let pitch = width
            .checked_mul(bpp as u32)
            .ok_or(SpriteError::InvalidDimensions(width, height))?;
        (0x0000_100F, pitch)
    };
    hdr[8..12].copy_from_slice(&flags.to_le_bytes());
    hdr[12..16].copy_from_slice(&height.to_le_bytes());
    hdr[16..20].copy_from_slice(&width.to_le_bytes());
    hdr[20..24].copy_from_slice(&pitch_or_linear_size.to_le_bytes());
    hdr[76..80].copy_from_slice(&32u32.to_le_bytes()); // ddspf.dwSize

    match format {
        D3dFormat::Dxt1 | D3dFormat::Dxt2 | D3dFormat::Dxt3 | D3dFormat::Dxt4 | D3dFormat::Dxt5 => {
            hdr[80..84].copy_from_slice(&0x4u32.to_le_bytes()); // DDPF_FOURCC
            hdr[84..88].copy_from_slice(&format.to_u32().to_le_bytes());
        }
        D3dFormat::A8R8G8B8 => {
            hdr[80..84].copy_from_slice(&0x41u32.to_le_bytes()); // DDPF_RGB | DDPF_ALPHAPIXELS
            hdr[88..92].copy_from_slice(&32u32.to_le_bytes());
            hdr[92..96].copy_from_slice(&0x00FF_0000u32.to_le_bytes());
            hdr[96..100].copy_from_slice(&0x0000_FF00u32.to_le_bytes());
            hdr[100..104].copy_from_slice(&0x0000_00FFu32.to_le_bytes());
            hdr[104..108].copy_from_slice(&0xFF00_0000u32.to_le_bytes());
        }
        D3dFormat::X8R8G8B8 => {
            hdr[80..84].copy_from_slice(&0x40u32.to_le_bytes()); // DDPF_RGB
            hdr[88..92].copy_from_slice(&32u32.to_le_bytes());
            hdr[92..96].copy_from_slice(&0x00FF_0000u32.to_le_bytes());
            hdr[96..100].copy_from_slice(&0x0000_FF00u32.to_le_bytes());
            hdr[100..104].copy_from_slice(&0x0000_00FFu32.to_le_bytes());
        }
        D3dFormat::R8G8B8 => {
            hdr[80..84].copy_from_slice(&0x40u32.to_le_bytes());
            hdr[88..92].copy_from_slice(&24u32.to_le_bytes());
            hdr[92..96].copy_from_slice(&0x00FF_0000u32.to_le_bytes());
            hdr[96..100].copy_from_slice(&0x0000_FF00u32.to_le_bytes());
            hdr[100..104].copy_from_slice(&0x0000_00FFu32.to_le_bytes());
        }
        D3dFormat::R5G6B5 => {
            hdr[80..84].copy_from_slice(&0x40u32.to_le_bytes());
            hdr[88..92].copy_from_slice(&16u32.to_le_bytes());
            hdr[92..96].copy_from_slice(&0xF800u32.to_le_bytes());
            hdr[96..100].copy_from_slice(&0x07E0u32.to_le_bytes());
            hdr[100..104].copy_from_slice(&0x001Fu32.to_le_bytes());
        }
        D3dFormat::A1R5G5B5 => {
            hdr[80..84].copy_from_slice(&0x41u32.to_le_bytes());
            hdr[88..92].copy_from_slice(&16u32.to_le_bytes());
            hdr[92..96].copy_from_slice(&0x7C00u32.to_le_bytes());
            hdr[96..100].copy_from_slice(&0x03E0u32.to_le_bytes());
            hdr[100..104].copy_from_slice(&0x001Fu32.to_le_bytes());
            hdr[104..108].copy_from_slice(&0x8000u32.to_le_bytes());
        }
        D3dFormat::A4R4G4B4 => {
            hdr[80..84].copy_from_slice(&0x41u32.to_le_bytes());
            hdr[88..92].copy_from_slice(&16u32.to_le_bytes());
            hdr[92..96].copy_from_slice(&0x0F00u32.to_le_bytes());
            hdr[96..100].copy_from_slice(&0x00F0u32.to_le_bytes());
            hdr[100..104].copy_from_slice(&0x000Fu32.to_le_bytes());
            hdr[104..108].copy_from_slice(&0xF000u32.to_le_bytes());
        }
        D3dFormat::Unknown(_) => return Err(SpriteError::UnsupportedD3dFormat(format.label())),
    }
    hdr[108..112].copy_from_slice(&0x1000u32.to_le_bytes()); // DDSCAPS_TEXTURE
    Ok(hdr)
}

/// Expands `entry.actual_height` (and `entry.height_rf`) while preserving `width_rf` & `actual_width`,
/// keeping column stride intact so existing `Item.edf` icon IDs stay unchanged and adding new bottom rows.
/// Existing `raw_data` bytes are copied verbatim (zero re-compression loss).
pub fn expand_atlas_height(entry: &mut SpriteEntry, new_height: u32) -> Result<(), SpriteError> {
    if new_height <= entry.actual_height {
        return Err(SpriteError::InvalidOperation(format!(
            "New height {} must exceed current actual height {}",
            new_height, entry.actual_height
        )));
    }
    if entry.format.block_size().is_some() && !new_height.is_multiple_of(4) {
        return Err(SpriteError::InvalidOperation(format!(
            "DXT texture height {} must be divisible by 4",
            new_height
        )));
    }

    let new_len = entry
        .format
        .expected_payload_len(entry.actual_width, new_height)
        .ok_or_else(|| SpriteError::UnsupportedD3dFormat(entry.format.label()))?;
    let old_len = entry
        .format
        .expected_payload_len(entry.actual_width, entry.actual_height)
        .unwrap_or(entry.raw_data.len())
        .min(entry.raw_data.len());

    let mut new_raw = vec![0u8; new_len];
    new_raw[..old_len].copy_from_slice(&entry.raw_data[..old_len]);

    // For DXT1/DXT3/DXT5, fill newly appended blocks with zeroed/transparent black blocks (`encode_full` on 4x4 zeros -> clean transparent block).
    if entry.format.block_size().is_some() {
        let zero_block = encode_full(entry.format, 4, 4, &[0u8; 4 * 4 * 4])?;
        for chunk in new_raw[old_len..].chunks_exact_mut(zero_block.len()) {
            chunk.copy_from_slice(&zero_block);
        }
    }

    if entry.height_rf == entry.actual_height {
        entry.height_rf = new_height;
    } else {
        let delta = new_height - entry.actual_height;
        entry.height_rf += delta;
    }
    entry.actual_height = new_height;
    entry.raw_data = new_raw;
    entry.rgba_cache = None;
    entry.ensure_decoded()?;
    entry.dirty = true;
    Ok(())
}

pub fn create_blank_sprite(
    format: D3dFormat,
    width_rf: u32,
    height_rf: u32,
    actual_width: u32,
    actual_height: u32,
) -> Result<SpriteEntry, SpriteError> {
    if width_rf == 0
        || height_rf == 0
        || actual_width < width_rf
        || actual_height < height_rf
        || actual_width > MAX_TEXTURE_DIM
        || actual_height > MAX_TEXTURE_DIM
    {
        return Err(SpriteError::InvalidDimensions(actual_width, actual_height));
    }
    let rgba_len = (actual_width as usize)
        .checked_mul(actual_height as usize)
        .and_then(|px| px.checked_mul(4))
        .ok_or(SpriteError::InvalidDimensions(actual_width, actual_height))?;
    let rgba = vec![0u8; rgba_len];
    let raw_data = encode_full(format, actual_width, actual_height, &rgba)?;
    let layout = if width_rf >= 64 && height_rf >= 64 && width_rf == actual_width && height_rf == actual_height {
        GridLayout::UniformCell {
            cell_w: 64,
            cell_h: 64,
        }
    } else {
        GridLayout::SingleLogical
    };
    Ok(SpriteEntry {
        format,
        width_rf,
        height_rf,
        actual_width,
        actual_height,
        raw_data,
        rgba_cache: Some(rgba),
        dirty: true,
        detected_layout: layout,
        layout_override: None,
    })
}

pub fn import_png_resized(path: &Path, target_w: u32, target_h: u32) -> Result<Vec<u8>, SpriteError> {
    let img = image::open(path)?;
    let rgba = img.to_rgba8();
    if rgba.width() == target_w && rgba.height() == target_h {
        return Ok(rgba.into_raw());
    }
    let resized = image::imageops::resize(&rgba, target_w, target_h, FilterType::Lanczos3);
    Ok(resized.into_raw())
}

pub fn export_png(
    path: &Path,
    tex_w: u32,
    rgba_buf: &[u8],
    rect: (u32, u32, u32, u32),
) -> Result<(), SpriteError> {
    let (rx, ry, rw, rh) = rect;
    if rw == 0 || rh == 0 || rw > MAX_TEXTURE_DIM || rh > MAX_TEXTURE_DIM || tex_w > MAX_TEXTURE_DIM {
        return Err(SpriteError::InvalidDimensions(rw, rh));
    }
    let end_x = rx.checked_add(rw).ok_or(SpriteError::InvalidDimensions(rw, rh))?;
    let end_y = ry.checked_add(rh).ok_or(SpriteError::InvalidDimensions(rw, rh))?;
    if end_x > tex_w {
        return Err(SpriteError::InvalidDimensions(rw, rh));
    }
    let sub_len = (rw as usize)
        .checked_mul(rh as usize)
        .and_then(|px| px.checked_mul(4))
        .ok_or(SpriteError::InvalidDimensions(rw, rh))?;
    let row_bytes = (rw as usize) * 4;
    let mut sub = Vec::with_capacity(sub_len);
    for row in ry..end_y {
        let start = (row as usize)
            .checked_mul(tex_w as usize)
            .and_then(|px| px.checked_add(rx as usize))
            .and_then(|px| px.checked_mul(4))
            .ok_or(SpriteError::InvalidDimensions(rw, rh))?;
        let end = start
            .checked_add(row_bytes)
            .ok_or(SpriteError::InvalidDimensions(rw, rh))?;
        if end > rgba_buf.len() {
            return Err(SpriteError::TruncatedPayload {
                expected: end,
                actual: rgba_buf.len(),
            });
        }
        sub.extend_from_slice(&rgba_buf[start..end]);
    }
    let img = RgbaImage::from_raw(rw, rh, sub).ok_or_else(|| SpriteError::InvalidDimensions(rw, rh))?;
    if let Some(parent) = path.parent() {
        fs::create_dir_all(parent)?;
    }
    img.save_with_format(path, image::ImageFormat::Png)?;
    Ok(())
}

/// Exports all sections and sprites (or individual icons) of a document into `out_dir` in parallel.
pub fn batch_export_cells(
    doc: &SpriteDocument,
    spr_stem: &str,
    out_dir: &Path,
    split_cells: bool,
) -> Result<usize, SpriteError> {
    fs::create_dir_all(out_dir)?;

    type CellExportTask = (String, u32, Vec<u8>, (u32, u32, u32, u32));
    let mut tasks: Vec<CellExportTask> = Vec::new();
    for (sec_idx, sec) in doc.sections.iter().enumerate() {
        for (img_idx, img) in sec.images.iter().enumerate() {
            let rgba = match &img.rgba_cache {
                Some(buf) => buf.clone(),
                None => decode_rgba(img.format, img.actual_width, img.actual_height, &img.raw_data)?,
            };
            if split_cells {
                let rects = img.cell_rects();
                for (cell_idx, rect) in rects.into_iter().enumerate() {
                    let fname = format!("{}_s{}_m{}_idx{}.png", spr_stem, sec_idx, img_idx, cell_idx);
                    tasks.push((fname, img.actual_width, rgba.clone(), rect));
                }
            } else {
                let fname = format!("{}_s{}_m{}.png", spr_stem, sec_idx, img_idx);
                let rw = img.width_rf.max(1).min(img.actual_width);
                let rh = img.height_rf.max(1).min(img.actual_height);
                tasks.push((fname, img.actual_width, rgba, (0, 0, rw, rh)));
            }
        }
    }

    let count = tasks.len();
    tasks.into_par_iter().try_for_each(|(fname, tex_w, rgba, rect)| {
        export_png(&out_dir.join(fname), tex_w, &rgba, rect)
    })?;

    Ok(count)
}

/// Exports all sections and frames of a `SpriteDocument` into a single composite contact-sheet PNG
/// (similar to `journal_415_sheet.png`), cropped to each frame's logical `width_rf x height_rf`.
pub fn export_contact_sheet_png(doc: &SpriteDocument, path: &Path) -> Result<(u32, u32), SpriteError> {
    struct SheetItem {
        global_idx: usize,
        wrf: u32,
        hrf: u32,
        tex_w: u32,
        rgba: Vec<u8>,
        box_x: u32,
        box_y: u32,
        box_w: u32,
        box_h: u32,
        label: String,
    }
    struct GroupHeader {
        x: u32,
        y: u32,
        text: String,
    }

    let max_row_w = 920u32;
    let pad = 16u32;
    let gap_x = 12u32;
    let gap_y = 12u32;
    let header_h = 18u32;
    let label_h = 14u32;
    let box_pad = 2u32;

    let mut headers = Vec::new();
    let mut items = Vec::new();
    let mut cur_y = pad;
    let mut max_w = 400u32;
    let mut global_idx = 0usize;

    for (sec_idx, sec) in doc.sections.iter().enumerate() {
        if sec.images.is_empty() {
            continue;
        }
        headers.push(GroupHeader {
            x: pad,
            y: cur_y,
            text: format!("GROUP {} ({} FRAMES)", sec_idx, sec.images.len()),
        });
        cur_y += header_h;

        let mut row_x = pad;
        let mut row_h = 0u32;

        for img in &sec.images {
            let rgba = match &img.rgba_cache {
                Some(buf) => buf.clone(),
                None => decode_rgba(img.format, img.actual_width, img.actual_height, &img.raw_data)?,
            };
            let wrf = img.width_rf.max(1).min(img.actual_width.max(1));
            let hrf = img.height_rf.max(1).min(img.actual_height.max(1));
            let box_w = wrf + box_pad * 2;
            let box_h = hrf + box_pad * 2;
            let label = format!("#{}_{}X{}", global_idx, wrf, hrf);
            let min_slot_w = ((label.len() as u32) * 6).max(box_w);

            if row_x > pad && row_x + min_slot_w > pad + max_row_w {
                cur_y += row_h + gap_y;
                row_x = pad;
                row_h = 0;
            }

            items.push(SheetItem {
                global_idx,
                wrf,
                hrf,
                tex_w: img.actual_width.max(1),
                rgba,
                box_x: row_x,
                box_y: cur_y,
                box_w,
                box_h,
                label,
            });

            row_x += min_slot_w + gap_x;
            max_w = max_w.max(row_x + pad);
            row_h = row_h.max(box_h + label_h);
            global_idx += 1;
        }

        cur_y += row_h + gap_y;
    }

    let sheet_w = max_w.max(1);
    let sheet_h = (cur_y + pad).max(1);
    let mut canvas = vec![0u8; (sheet_w as usize) * (sheet_h as usize) * 4];

    // Background #12161d
    for px in canvas.chunks_exact_mut(4) {
        px[0] = 0x12;
        px[1] = 0x16;
        px[2] = 0x1d;
        px[3] = 0xff;
    }

    // Group headers in amber (#ffb800)
    for h in &headers {
        draw_ascii_text(&mut canvas, sheet_w, sheet_h, h.x, h.y, &h.text, [0xff, 0xb8, 0x00, 0xff]);
    }

    // Frames + borders + captions
    for it in &items {
        let _ = it.global_idx;
        // Fill frame box #080a0d
        for y in it.box_y..(it.box_y + it.box_h).min(sheet_h) {
            for x in it.box_x..(it.box_x + it.box_w).min(sheet_w) {
                let off = ((y * sheet_w + x) * 4) as usize;
                canvas[off] = 0x08;
                canvas[off + 1] = 0x0a;
                canvas[off + 2] = 0x0d;
                canvas[off + 3] = 0xff;
            }
        }

        // Alpha-composite cropped logical region
        let img_x = it.box_x + box_pad;
        let img_y = it.box_y + box_pad;
        for sy in 0..it.hrf {
            let dy = img_y + sy;
            if dy >= sheet_h {
                break;
            }
            for sx in 0..it.wrf {
                let dx = img_x + sx;
                if dx >= sheet_w {
                    break;
                }
                let src_off = ((sy * it.tex_w + sx) * 4) as usize;
                if src_off + 3 >= it.rgba.len() {
                    continue;
                }
                let sa = it.rgba[src_off + 3] as u32;
                if sa == 0 {
                    continue;
                }
                let dst_off = ((dy * sheet_w + dx) * 4) as usize;
                let inv = 255 - sa;
                canvas[dst_off] = ((it.rgba[src_off] as u32 * sa + canvas[dst_off] as u32 * inv) / 255) as u8;
                canvas[dst_off + 1] = ((it.rgba[src_off + 1] as u32 * sa + canvas[dst_off + 1] as u32 * inv) / 255) as u8;
                canvas[dst_off + 2] = ((it.rgba[src_off + 2] as u32 * sa + canvas[dst_off + 2] as u32 * inv) / 255) as u8;
                canvas[dst_off + 3] = 0xff;
            }
        }

        // 1px border #363c46
        let bd = [0x36u8, 0x3c, 0x46, 0xff];
        for x in it.box_x..(it.box_x + it.box_w).min(sheet_w) {
            set_px(&mut canvas, sheet_w, sheet_h, x, it.box_y, bd);
            set_px(&mut canvas, sheet_w, sheet_h, x, it.box_y + it.box_h - 1, bd);
        }
        for y in it.box_y..(it.box_y + it.box_h).min(sheet_h) {
            set_px(&mut canvas, sheet_w, sheet_h, it.box_x, y, bd);
            set_px(&mut canvas, sheet_w, sheet_h, it.box_x + it.box_w - 1, y, bd);
        }

        // Caption #a0aab8 below box
        draw_ascii_text(
            &mut canvas,
            sheet_w,
            sheet_h,
            it.box_x,
            it.box_y + it.box_h + 3,
            &it.label,
            [0xa0, 0xaa, 0xb8, 0xff],
        );
    }

    let out_img = RgbaImage::from_raw(sheet_w, sheet_h, canvas)
        .ok_or_else(|| SpriteError::InvalidDimensions(sheet_w, sheet_h))?;
    if let Some(parent) = path.parent() {
        fs::create_dir_all(parent)?;
    }
    out_img.save_with_format(path, image::ImageFormat::Png)?;
    Ok((sheet_w, sheet_h))
}

#[inline]
fn set_px(buf: &mut [u8], w: u32, h: u32, x: u32, y: u32, col: [u8; 4]) {
    if x < w && y < h {
        let off = ((y * w + x) * 4) as usize;
        buf[off..off + 4].copy_from_slice(&col);
    }
}

fn draw_ascii_text(buf: &mut [u8], w: u32, h: u32, x: u32, y: u32, text: &str, col: [u8; 4]) {
    let mut cx = x;
    for ch in text.chars() {
        let rows = glyph_5x7(ch.to_ascii_uppercase());
        for (ry, bits) in rows.iter().enumerate() {
            for rx in 0..5u32 {
                if (bits >> (4 - rx)) & 1 != 0 {
                    set_px(buf, w, h, cx + rx, y + ry as u32, col);
                }
            }
        }
        cx += 6;
    }
}

fn glyph_5x7(ch: char) -> [u8; 7] {
    match ch {
        '0' => [0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E],
        '1' => [0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E],
        '2' => [0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F],
        '3' => [0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E],
        '4' => [0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02],
        '5' => [0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E],
        '6' => [0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E],
        '7' => [0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08],
        '8' => [0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E],
        '9' => [0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C],
        'A' => [0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11],
        'E' => [0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F],
        'F' => [0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10],
        'G' => [0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F],
        'M' => [0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11],
        'O' => [0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E],
        'P' => [0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10],
        'R' => [0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11],
        'S' => [0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E],
        'U' => [0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E],
        'X' => [0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11],
        '#' => [0x0A, 0x0A, 0x1F, 0x0A, 0x1F, 0x0A, 0x0A],
        '_' => [0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F],
        '(' => [0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02],
        ')' => [0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08],
        _ => [0x00; 7],
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn test_uncompressed_dds_header_flags_and_pitch() {
        let hdr_argb = build_dds_header(D3dFormat::A8R8G8B8, 64, 32, 9999).unwrap();
        assert_eq!(u32::from_le_bytes(hdr_argb[8..12].try_into().unwrap()), 0x0000_100F);
        assert_eq!(u32::from_le_bytes(hdr_argb[20..24].try_into().unwrap()), 64 * 4);

        let hdr_rgb = build_dds_header(D3dFormat::R8G8B8, 17, 10, 0).unwrap();
        assert_eq!(u32::from_le_bytes(hdr_rgb[8..12].try_into().unwrap()), 0x0000_100F);
        assert_eq!(u32::from_le_bytes(hdr_rgb[20..24].try_into().unwrap()), 17 * 3);

        let hdr_565 = build_dds_header(D3dFormat::R5G6B5, 32, 32, 0).unwrap();
        assert_eq!(u32::from_le_bytes(hdr_565[8..12].try_into().unwrap()), 0x0000_100F);
        assert_eq!(u32::from_le_bytes(hdr_565[20..24].try_into().unwrap()), 32 * 2);

        let hdr_dxt1 = build_dds_header(D3dFormat::Dxt1, 64, 64, 2048).unwrap();
        assert_eq!(u32::from_le_bytes(hdr_dxt1[8..12].try_into().unwrap()), 0x0008_1007);
        assert_eq!(u32::from_le_bytes(hdr_dxt1[20..24].try_into().unwrap()), 2048);
    }
}
