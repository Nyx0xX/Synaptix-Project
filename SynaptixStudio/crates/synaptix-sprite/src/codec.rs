use crate::format::{D3dFormat, SpriteEntry, SpriteError, MAX_TEXTURE_DIM};
use rayon::prelude::*;
use texpresso::{Algorithm, Format as TexFormat, Params, COLOUR_WEIGHTS_PERCEPTUAL};

fn to_texpresso(format: D3dFormat) -> Option<TexFormat> {
    match format {
        D3dFormat::Dxt1 => Some(TexFormat::Bc1),
        D3dFormat::Dxt2 | D3dFormat::Dxt3 => Some(TexFormat::Bc2),
        D3dFormat::Dxt4 | D3dFormat::Dxt5 => Some(TexFormat::Bc3),
        _ => None,
    }
}

fn dxt_params() -> Params {
    Params {
        algorithm: Algorithm::IterativeClusterFit,
        weights: COLOUR_WEIGHTS_PERCEPTUAL,
        weigh_colour_by_alpha: false,
    }
}

pub fn decode_rgba(
    format: D3dFormat,
    width: u32,
    height: u32,
    raw_data: &[u8],
) -> Result<Vec<u8>, SpriteError> {
    if width == 0 || height == 0 || width > MAX_TEXTURE_DIM || height > MAX_TEXTURE_DIM {
        return Err(SpriteError::InvalidDimensions(width, height));
    }
    let w = width as usize;
    let h = height as usize;
    let rgba_len = w
        .checked_mul(h)
        .and_then(|px| px.checked_mul(4))
        .ok_or(SpriteError::InvalidDimensions(width, height))?;
    let expected = format
        .expected_payload_len(width, height)
        .ok_or_else(|| SpriteError::UnsupportedD3dFormat(format.label()))?;
    if raw_data.len() < expected {
        return Err(SpriteError::TruncatedPayload {
            expected,
            actual: raw_data.len(),
        });
    }

    let mut rgba = vec![0u8; rgba_len];
    if let Some(tf) = to_texpresso(format) {
        tf.decompress(raw_data, w, h, &mut rgba);
        return Ok(rgba);
    }

    match format {
        D3dFormat::A8R8G8B8 => {
            for (src, dst) in raw_data[..w * h * 4].chunks_exact(4).zip(rgba.chunks_exact_mut(4)) {
                dst[0] = src[2];
                dst[1] = src[1];
                dst[2] = src[0];
                dst[3] = src[3];
            }
        }
        D3dFormat::X8R8G8B8 => {
            for (src, dst) in raw_data[..w * h * 4].chunks_exact(4).zip(rgba.chunks_exact_mut(4)) {
                dst[0] = src[2];
                dst[1] = src[1];
                dst[2] = src[0];
                dst[3] = 255;
            }
        }
        D3dFormat::R8G8B8 => {
            for (src, dst) in raw_data[..w * h * 3].chunks_exact(3).zip(rgba.chunks_exact_mut(4)) {
                dst[0] = src[2];
                dst[1] = src[1];
                dst[2] = src[0];
                dst[3] = 255;
            }
        }
        D3dFormat::R5G6B5 => {
            for (src, dst) in raw_data[..w * h * 2].chunks_exact(2).zip(rgba.chunks_exact_mut(4)) {
                let v = u16::from_le_bytes([src[0], src[1]]);
                let r5 = ((v >> 11) & 0x1F) as u8;
                let g6 = ((v >> 5) & 0x3F) as u8;
                let b5 = (v & 0x1F) as u8;
                dst[0] = (r5 << 3) | (r5 >> 2);
                dst[1] = (g6 << 2) | (g6 >> 4);
                dst[2] = (b5 << 3) | (b5 >> 2);
                dst[3] = 255;
            }
        }
        D3dFormat::A1R5G5B5 => {
            for (src, dst) in raw_data[..w * h * 2].chunks_exact(2).zip(rgba.chunks_exact_mut(4)) {
                let v = u16::from_le_bytes([src[0], src[1]]);
                let a = if (v & 0x8000) != 0 { 255 } else { 0 };
                let r5 = ((v >> 10) & 0x1F) as u8;
                let g5 = ((v >> 5) & 0x1F) as u8;
                let b5 = (v & 0x1F) as u8;
                dst[0] = (r5 << 3) | (r5 >> 2);
                dst[1] = (g5 << 3) | (g5 >> 2);
                dst[2] = (b5 << 3) | (b5 >> 2);
                dst[3] = a;
            }
        }
        D3dFormat::A4R4G4B4 => {
            for (src, dst) in raw_data[..w * h * 2].chunks_exact(2).zip(rgba.chunks_exact_mut(4)) {
                let v = u16::from_le_bytes([src[0], src[1]]);
                dst[0] = (((v >> 8) & 0x0F) * 17) as u8;
                dst[1] = (((v >> 4) & 0x0F) * 17) as u8;
                dst[2] = ((v & 0x0F) * 17) as u8;
                dst[3] = (((v >> 12) & 0x0F) * 17) as u8;
            }
        }
        _ => return Err(SpriteError::UnsupportedD3dFormat(format.label())),
    }

    Ok(rgba)
}

pub fn encode_full(
    format: D3dFormat,
    width: u32,
    height: u32,
    rgba: &[u8],
) -> Result<Vec<u8>, SpriteError> {
    if width == 0 || height == 0 || width > MAX_TEXTURE_DIM || height > MAX_TEXTURE_DIM {
        return Err(SpriteError::InvalidDimensions(width, height));
    }
    let w = width as usize;
    let h = height as usize;
    let expected_rgba = w
        .checked_mul(h)
        .and_then(|px| px.checked_mul(4))
        .ok_or(SpriteError::InvalidDimensions(width, height))?;
    if rgba.len() != expected_rgba {
        return Err(SpriteError::InvalidOperation(format!(
            "Expected {} RGBA bytes, got {}",
            expected_rgba,
            rgba.len()
        )));
    }

    if let Some(tf) = to_texpresso(format) {
        let mut out = vec![0u8; tf.compressed_size(w, h)];
        tf.compress(rgba, w, h, dxt_params(), &mut out);
        return Ok(out);
    }

    let bpp = format
        .bytes_per_pixel()
        .ok_or_else(|| SpriteError::UnsupportedD3dFormat(format.label()))?;
    let out_len = w
        .checked_mul(h)
        .and_then(|px| px.checked_mul(bpp))
        .ok_or(SpriteError::InvalidDimensions(width, height))?;
    let mut out = vec![0u8; out_len];
    for (i, px) in rgba.chunks_exact(4).enumerate() {
        pack_pixel(format, px, &mut out[i * bpp..(i + 1) * bpp])?;
    }
    Ok(out)
}

fn pack_pixel(format: D3dFormat, rgba: &[u8], dst: &mut [u8]) -> Result<(), SpriteError> {
    let (r, g, b, a) = (rgba[0], rgba[1], rgba[2], rgba[3]);
    match format {
        D3dFormat::A8R8G8B8 => {
            dst[0] = b;
            dst[1] = g;
            dst[2] = r;
            dst[3] = a;
        }
        D3dFormat::X8R8G8B8 => {
            dst[0] = b;
            dst[1] = g;
            dst[2] = r;
            dst[3] = 255;
        }
        D3dFormat::R8G8B8 => {
            dst[0] = b;
            dst[1] = g;
            dst[2] = r;
        }
        D3dFormat::R5G6B5 => {
            let v: u16 = ((u16::from(r >> 3)) << 11) | ((u16::from(g >> 2)) << 5) | u16::from(b >> 3);
            dst.copy_from_slice(&v.to_le_bytes());
        }
        D3dFormat::A1R5G5B5 => {
            let a1 = if a >= 128 { 1u16 } else { 0u16 };
            let v: u16 = (a1 << 15)
                | (u16::from(r >> 3) << 10)
                | (u16::from(g >> 3) << 5)
                | u16::from(b >> 3);
            dst.copy_from_slice(&v.to_le_bytes());
        }
        D3dFormat::A4R4G4B4 => {
            let v: u16 = (u16::from(a >> 4) << 12)
                | (u16::from(r >> 4) << 8)
                | (u16::from(g >> 4) << 4)
                | u16::from(b >> 4);
            dst.copy_from_slice(&v.to_le_bytes());
        }
        _ => return Err(SpriteError::UnsupportedD3dFormat(format.label())),
    }
    Ok(())
}

/// Losslessly patches a sub-rectangle `(rx, ry, rw, rh)` inside `entry`.
/// For BC1/BC2/BC3 formats, ONLY the 4x4 blocks overlapping the sub-rectangle are re-encoded;
/// all surrounding blocks remain bit-for-bit identical to the original binary data.
pub fn patch_subrect_rgba(
    entry: &mut SpriteEntry,
    rx: u32,
    ry: u32,
    rw: u32,
    rh: u32,
    patch_rgba: &[u8],
) -> Result<(), SpriteError> {
    if rw == 0 || rh == 0 {
        return Ok(());
    }
    if entry.actual_width == 0
        || entry.actual_height == 0
        || entry.actual_width > MAX_TEXTURE_DIM
        || entry.actual_height > MAX_TEXTURE_DIM
    {
        return Err(SpriteError::InvalidDimensions(
            entry.actual_width,
            entry.actual_height,
        ));
    }
    let end_x = rx.checked_add(rw).ok_or_else(|| {
        SpriteError::InvalidOperation(format!(
            "Patch rect ({},{} {}x{}) overflows texture bounds ({}x{})",
            rx, ry, rw, rh, entry.actual_width, entry.actual_height
        ))
    })?;
    let end_y = ry.checked_add(rh).ok_or_else(|| {
        SpriteError::InvalidOperation(format!(
            "Patch rect ({},{} {}x{}) overflows texture bounds ({}x{})",
            rx, ry, rw, rh, entry.actual_width, entry.actual_height
        ))
    })?;
    if end_x > entry.actual_width || end_y > entry.actual_height {
        return Err(SpriteError::InvalidOperation(format!(
            "Patch rect ({},{} {}x{}) exceeds texture bounds ({}x{})",
            rx, ry, rw, rh, entry.actual_width, entry.actual_height
        )));
    }
    let expected_patch = (rw as usize)
        .checked_mul(rh as usize)
        .and_then(|px| px.checked_mul(4))
        .ok_or(SpriteError::InvalidDimensions(rw, rh))?;
    if patch_rgba.len() != expected_patch {
        return Err(SpriteError::InvalidOperation(format!(
            "Patch RGBA buffer mismatch: expected {}, got {}",
            expected_patch,
            patch_rgba.len()
        )));
    }

    entry.ensure_decoded()?;
    let tex_w = entry.actual_width as usize;
    let tex_h = entry.actual_height as usize;

    {
        let cache = entry.rgba_cache.as_mut().unwrap();
        for row in 0..rh as usize {
            let dst_off = ((ry as usize + row) * tex_w + rx as usize) * 4;
            let src_off = row * (rw as usize) * 4;
            cache[dst_off..dst_off + (rw as usize) * 4]
                .copy_from_slice(&patch_rgba[src_off..src_off + (rw as usize) * 4]);
        }
    }

    if let Some(tf) = to_texpresso(entry.format) {
        let blocks_wide = tex_w.div_ceil(4);
        let block_bytes = tf.block_size();
        let bx_start = (rx as usize) / 4;
        let bx_end = (rx as usize + rw as usize).div_ceil(4);
        let by_start = (ry as usize) / 4;
        let by_end = (ry as usize + rh as usize).div_ceil(4);

        let expected_raw_len = blocks_wide * tex_h.div_ceil(4) * block_bytes;
        if entry.raw_data.len() < expected_raw_len {
            return Err(SpriteError::TruncatedPayload {
                expected: expected_raw_len,
                actual: entry.raw_data.len(),
            });
        }

        let cache_snapshot = entry.rgba_cache.as_deref().unwrap();
        let params = dxt_params();

        let mut coords = Vec::with_capacity((bx_end - bx_start) * (by_end - by_start));
        for by in by_start..by_end {
            for bx in bx_start..bx_end {
                coords.push((bx, by));
            }
        }

        let encoded_blocks: Vec<(usize, [u8; 16])> = coords
            .into_par_iter()
            .map(|(bx, by)| {
                let mut block_rgba = [[0u8; 4]; 16];
                let mut mask = 0u32;
                for py in 0..4 {
                    for px in 0..4 {
                        let sx = bx * 4 + px;
                        let sy = by * 4 + py;
                        let idx = py * 4 + px;
                        if sx < tex_w && sy < tex_h {
                            let off = (sy * tex_w + sx) * 4;
                            block_rgba[idx].copy_from_slice(&cache_snapshot[off..off + 4]);
                            mask |= 1 << idx;
                        }
                    }
                }
                let mut out_blk = [0u8; 16];
                tf.compress_block_masked(block_rgba, mask, params, &mut out_blk[..block_bytes]);
                let bidx = (by * blocks_wide + bx) * block_bytes;
                (bidx, out_blk)
            })
            .collect();

        // Write updated compressed blocks & reflect exact DXT quantized pixels back into rgba_cache
        let cache = entry.rgba_cache.as_mut().unwrap();
        for (bidx, out_blk) in encoded_blocks {
            entry.raw_data[bidx..bidx + block_bytes].copy_from_slice(&out_blk[..block_bytes]);
            let block_num = bidx / block_bytes;
            let bx = block_num % blocks_wide;
            let by = block_num / blocks_wide;
            let dec = tf.decompress_block(&out_blk[..block_bytes]);
            for py in 0..4 {
                for px in 0..4 {
                    let sx = bx * 4 + px;
                    let sy = by * 4 + py;
                    if sx < tex_w && sy < tex_h {
                        let off = (sy * tex_w + sx) * 4;
                        cache[off..off + 4].copy_from_slice(&dec[py * 4 + px]);
                    }
                }
            }
        }
    } else if let Some(bpp) = entry.format.bytes_per_pixel() {
        let cache = entry.rgba_cache.as_deref().unwrap();
        for row in ry as usize..(ry as usize + rh as usize) {
            for col in rx as usize..(rx as usize + rw as usize) {
                let p_idx = row * tex_w + col;
                let src = &cache[p_idx * 4..p_idx * 4 + 4];
                let dst = &mut entry.raw_data[p_idx * bpp..(p_idx + 1) * bpp];
                pack_pixel(entry.format, src, dst)?;
            }
        }
    } else {
        return Err(SpriteError::UnsupportedD3dFormat(entry.format.label()));
    }

    entry.dirty = true;
    Ok(())
}
