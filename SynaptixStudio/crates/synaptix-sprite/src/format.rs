use crate::autodetect::{detect_layout, GridLayout};
use crate::codec::decode_rgba;
use crate::ops::build_dds_header;
use byteorder::{LittleEndian, ReadBytesExt, WriteBytesExt};
use std::fs;
use std::io::{Cursor, Read};
use std::path::{Path, PathBuf};
use thiserror::Error;

pub const SPR_MAGIC: [u8; 4] = [0xCD, 0xCC, 0x8C, 0x3F]; // 1.1f LE (0x3F8CCCCD)
pub const MAX_TEXTURE_DIM: u32 = 16_384;

#[derive(Debug, Error)]
pub enum SpriteError {
    #[error("I/O error: {0}")]
    Io(#[from] std::io::Error),
    #[error("Invalid file header or unsupported container: {0}")]
    InvalidFormat(String),
    #[error("Unsupported D3DFORMAT: {0}")]
    UnsupportedD3dFormat(String),
    #[error("Truncated image payload: expected at least {expected} bytes, got {actual}")]
    TruncatedPayload { expected: usize, actual: usize },
    #[error("Invalid dimensions: {0}x{1}")]
    InvalidDimensions(u32, u32),
    #[error("Image codec error: {0}")]
    Image(#[from] image::ImageError),
    #[error("Operation invalid: {0}")]
    InvalidOperation(String),
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum D3dFormat {
    Dxt1,
    Dxt2,
    Dxt3,
    Dxt4,
    Dxt5,
    R8G8B8,
    A8R8G8B8,
    X8R8G8B8,
    R5G6B5,
    A1R5G5B5,
    A4R4G4B4,
    Unknown(u32),
}

impl D3dFormat {
    pub fn from_u32(val: u32) -> Self {
        match val {
            0x3154_5844 => Self::Dxt1,
            0x3254_5844 => Self::Dxt2,
            0x3354_5844 => Self::Dxt3,
            0x3454_5844 => Self::Dxt4,
            0x3554_5844 => Self::Dxt5,
            20 => Self::R8G8B8,
            21 => Self::A8R8G8B8,
            22 => Self::X8R8G8B8,
            23 => Self::R5G6B5,
            25 => Self::A1R5G5B5,
            26 => Self::A4R4G4B4,
            other => Self::Unknown(other),
        }
    }

    pub fn to_u32(self) -> u32 {
        match self {
            Self::Dxt1 => 0x3154_5844,
            Self::Dxt2 => 0x3254_5844,
            Self::Dxt3 => 0x3354_5844,
            Self::Dxt4 => 0x3454_5844,
            Self::Dxt5 => 0x3554_5844,
            Self::R8G8B8 => 20,
            Self::A8R8G8B8 => 21,
            Self::X8R8G8B8 => 22,
            Self::R5G6B5 => 23,
            Self::A1R5G5B5 => 25,
            Self::A4R4G4B4 => 26,
            Self::Unknown(v) => v,
        }
    }

    pub fn label(self) -> String {
        match self {
            Self::Dxt1 => "DXT1".into(),
            Self::Dxt2 => "DXT2".into(),
            Self::Dxt3 => "DXT3".into(),
            Self::Dxt4 => "DXT4".into(),
            Self::Dxt5 => "DXT5".into(),
            Self::R8G8B8 => "R8G8B8 (20)".into(),
            Self::A8R8G8B8 => "A8R8G8B8 (21)".into(),
            Self::X8R8G8B8 => "X8R8G8B8 (22)".into(),
            Self::R5G6B5 => "R5G6B5 (23)".into(),
            Self::A1R5G5B5 => "A1R5G5B5 (25)".into(),
            Self::A4R4G4B4 => "A4R4G4B4 (26)".into(),
            Self::Unknown(v) => format!("FMT({:#x})", v),
        }
    }

    pub fn short_label(self) -> String {
        match self {
            Self::Dxt1 => "DXT1".into(),
            Self::Dxt2 => "DXT2".into(),
            Self::Dxt3 => "DXT3".into(),
            Self::Dxt4 => "DXT4".into(),
            Self::Dxt5 => "DXT5".into(),
            Self::R8G8B8 => "RGB24".into(),
            Self::A8R8G8B8 => "ARGB32".into(),
            Self::X8R8G8B8 => "XRGB32".into(),
            Self::R5G6B5 => "RGB565".into(),
            Self::A1R5G5B5 => "ARGB1555".into(),
            Self::A4R4G4B4 => "ARGB4444".into(),
            Self::Unknown(v) => format!("FMT{}", v),
        }
    }

    pub fn block_size(self) -> Option<usize> {
        match self {
            Self::Dxt1 => Some(8),
            Self::Dxt2 | Self::Dxt3 | Self::Dxt4 | Self::Dxt5 => Some(16),
            _ => None,
        }
    }

    pub fn bytes_per_pixel(self) -> Option<usize> {
        match self {
            Self::R8G8B8 => Some(3),
            Self::A8R8G8B8 | Self::X8R8G8B8 => Some(4),
            Self::R5G6B5 | Self::A1R5G5B5 | Self::A4R4G4B4 => Some(2),
            _ => None,
        }
    }

    pub fn expected_payload_len(self, width: u32, height: u32) -> Option<usize> {
        if width == 0 || height == 0 || width > MAX_TEXTURE_DIM || height > MAX_TEXTURE_DIM {
            return None;
        }
        if let Some(bs) = self.block_size() {
            let bw = (width as usize).div_ceil(4);
            let bh = (height as usize).div_ceil(4);
            bw.checked_mul(bh)?.checked_mul(bs)
        } else {
            let bpp = self.bytes_per_pixel()?;
            (width as usize).checked_mul(height as usize)?.checked_mul(bpp)
        }
    }

    pub fn is_dxt1(self) -> bool {
        matches!(self, Self::Dxt1)
    }

    pub fn is_supported(self) -> bool {
        self.block_size().is_some() || self.bytes_per_pixel().is_some()
    }
}

#[derive(Debug, Clone)]
pub enum ContainerKind {
    Spr { magic: [u8; 4] },
    StandaloneDds { header: [u8; 128], trailing_mips: Vec<u8> },
    StandaloneBmp,
}

#[derive(Debug, Clone)]
pub struct SpriteEntry {
    pub format: D3dFormat,
    pub width_rf: u32,
    pub height_rf: u32,
    pub actual_width: u32,
    pub actual_height: u32,
    pub raw_data: Vec<u8>,
    pub rgba_cache: Option<Vec<u8>>,
    pub dirty: bool,
    pub detected_layout: GridLayout,
    pub layout_override: Option<GridLayout>,
}

impl SpriteEntry {
    pub fn effective_layout(&self) -> GridLayout {
        self.layout_override.unwrap_or(self.detected_layout)
    }

    pub fn ensure_decoded(&mut self) -> Result<&[u8], SpriteError> {
        if self.rgba_cache.is_none() {
            let rgba = decode_rgba(
                self.format,
                self.actual_width,
                self.actual_height,
                &self.raw_data,
            )?;
            self.rgba_cache = Some(rgba);
        }
        Ok(self.rgba_cache.as_deref().unwrap())
    }

    pub fn ensure_detected(&mut self, stem_lower: &str, sec_idx: usize, img_idx: usize) -> Result<(), SpriteError> {
        self.ensure_decoded()?;
        let rgba = self.rgba_cache.as_deref().unwrap();
        self.detected_layout = detect_layout(stem_lower, sec_idx, img_idx, self, rgba);
        Ok(())
    }

    pub fn cell_rects(&self) -> Vec<(u32, u32, u32, u32)> {
        self.effective_layout()
            .cell_rects(self.width_rf, self.height_rf, self.actual_width, self.actual_height)
    }
}

#[derive(Debug, Clone)]
pub struct SprSection {
    pub images: Vec<SpriteEntry>,
}

#[derive(Debug, Clone)]
pub struct SpriteDocument {
    pub path: PathBuf,
    pub kind: ContainerKind,
    pub sections: Vec<SprSection>,
}

impl SpriteDocument {
    pub fn open(path: &Path) -> Result<Self, SpriteError> {
        let bytes = fs::read(path)?;
        let stem = path
            .file_stem()
            .and_then(|s| s.to_str())
            .unwrap_or("")
            .to_ascii_lowercase();
        let ext = path
            .extension()
            .and_then(|s| s.to_str())
            .unwrap_or("")
            .to_ascii_lowercase();

        let mut doc = Self::from_bytes(path.to_path_buf(), &ext, &bytes)?;
        for (sec_idx, sec) in doc.sections.iter_mut().enumerate() {
            for (img_idx, entry) in sec.images.iter_mut().enumerate() {
                // Pre-decode lazily only if needed? Decoding fast for detection ensures instant UI preview too.
                let _ = entry.ensure_detected(&stem, sec_idx, img_idx);
            }
        }
        Ok(doc)
    }

    pub fn from_bytes(path: PathBuf, ext_lower: &str, bytes: &[u8]) -> Result<Self, SpriteError> {
        if bytes.len() >= 8 && (ext_lower == "spr" || bytes[..4] == SPR_MAGIC) {
            Self::parse_spr_bytes(path, bytes)
        } else if bytes.len() >= 128 && (ext_lower == "dds" || &bytes[..4] == b"DDS ") {
            Self::parse_dds_bytes(path, bytes)
        } else if bytes.len() >= 2 && (ext_lower == "bmp" || &bytes[..2] == b"BM") {
            Self::parse_bmp_bytes(path, bytes)
        } else {
            Err(SpriteError::InvalidFormat(format!(
                "Unrecognized sprite container: {}",
                path.display()
            )))
        }
    }

    fn parse_spr_bytes(path: PathBuf, bytes: &[u8]) -> Result<Self, SpriteError> {
        let mut cursor = Cursor::new(bytes);
        let mut magic = [0u8; 4];
        cursor.read_exact(&mut magic)?;
        let num_sections = cursor.read_u32::<LittleEndian>()?;
        if num_sections > 1024 {
            return Err(SpriteError::InvalidFormat(format!(
                "Implausible section count {} in {}",
                num_sections,
                path.display()
            )));
        }

        let mut sections = Vec::with_capacity(num_sections as usize);
        for _ in 0..num_sections {
            let num_images = cursor.read_u32::<LittleEndian>()?;
            if num_images > 65535 {
                return Err(SpriteError::InvalidFormat(format!(
                    "Implausible image count {} in {}",
                    num_images,
                    path.display()
                )));
            }
            let pos = cursor.position() as usize;
            let remaining = bytes.len().saturating_sub(pos);
            if (num_images as usize) > remaining / 24 {
                return Err(SpriteError::TruncatedPayload {
                    expected: pos.saturating_add((num_images as usize).saturating_mul(24)),
                    actual: bytes.len(),
                });
            }
            let mut images = Vec::with_capacity(num_images as usize);
            for _ in 0..num_images {
                let fmt_u32 = cursor.read_u32::<LittleEndian>()?;
                let width_rf = cursor.read_u32::<LittleEndian>()?;
                let height_rf = cursor.read_u32::<LittleEndian>()?;
                let actual_width = cursor.read_u32::<LittleEndian>()?;
                let actual_height = cursor.read_u32::<LittleEndian>()?;
                let data_size = cursor.read_u32::<LittleEndian>()? as usize;

                let pos = cursor.position() as usize;
                let end = pos.checked_add(data_size).ok_or(SpriteError::TruncatedPayload {
                    expected: usize::MAX,
                    actual: bytes.len(),
                })?;
                if end > bytes.len() {
                    return Err(SpriteError::TruncatedPayload {
                        expected: end,
                        actual: bytes.len(),
                    });
                }
                let raw_data = bytes[pos..end].to_vec();
                cursor.set_position(end as u64);

                images.push(SpriteEntry {
                    format: D3dFormat::from_u32(fmt_u32),
                    width_rf,
                    height_rf,
                    actual_width,
                    actual_height,
                    raw_data,
                    rgba_cache: None,
                    dirty: false,
                    detected_layout: GridLayout::SingleLogical,
                    layout_override: None,
                });
            }
            sections.push(SprSection { images });
        }

        Ok(Self {
            path,
            kind: ContainerKind::Spr { magic },
            sections,
        })
    }

    fn parse_dds_bytes(path: PathBuf, bytes: &[u8]) -> Result<Self, SpriteError> {
        if bytes.len() < 128 || &bytes[..4] != b"DDS " {
            return Err(SpriteError::InvalidFormat("Invalid DDS header".into()));
        }
        let mut header = [0u8; 128];
        header.copy_from_slice(&bytes[..128]);

        let height = u32::from_le_bytes(header[12..16].try_into().unwrap());
        let width = u32::from_le_bytes(header[16..20].try_into().unwrap());
        let pf_flags = u32::from_le_bytes(header[80..84].try_into().unwrap());
        let fourcc = u32::from_le_bytes(header[84..88].try_into().unwrap());
        let rgb_bits = u32::from_le_bytes(header[88..92].try_into().unwrap());
        let rmask = u32::from_le_bytes(header[92..96].try_into().unwrap());
        let gmask = u32::from_le_bytes(header[96..100].try_into().unwrap());
        let bmask = u32::from_le_bytes(header[100..104].try_into().unwrap());
        let amask = u32::from_le_bytes(header[104..108].try_into().unwrap());

        let format = if (pf_flags & 0x4) != 0 {
            D3dFormat::from_u32(fourcc)
        } else if rgb_bits == 32 && rmask == 0x00FF_0000 && gmask == 0x0000_FF00 && bmask == 0x0000_00FF {
            if (pf_flags & 0x1) != 0 || amask == 0xFF00_0000 {
                D3dFormat::A8R8G8B8
            } else {
                D3dFormat::X8R8G8B8
            }
        } else if rgb_bits == 24 && rmask == 0x00FF_0000 && gmask == 0x0000_FF00 && bmask == 0x0000_00FF {
            D3dFormat::R8G8B8
        } else if rgb_bits == 16 && rmask == 0xF800 && gmask == 0x07E0 && bmask == 0x001F {
            D3dFormat::R5G6B5
        } else if rgb_bits == 16 && amask == 0x8000 && rmask == 0x7C00 {
            D3dFormat::A1R5G5B5
        } else if rgb_bits == 16 && amask == 0xF000 && rmask == 0x0F00 {
            D3dFormat::A4R4G4B4
        } else {
            return Err(SpriteError::UnsupportedD3dFormat(format!(
                "DDS pf_flags={:#x} fourcc={:#x} bits={}",
                pf_flags, fourcc, rgb_bits
            )));
        };

        let mip0_len = format
            .expected_payload_len(width, height)
            .ok_or_else(|| SpriteError::UnsupportedD3dFormat(format.label()))?;
        let payload = &bytes[128..];
        if payload.len() < mip0_len {
            return Err(SpriteError::TruncatedPayload {
                expected: 128 + mip0_len,
                actual: bytes.len(),
            });
        }

        let raw_data = payload[..mip0_len].to_vec();
        let trailing_mips = payload[mip0_len..].to_vec();

        let entry = SpriteEntry {
            format,
            width_rf: width,
            height_rf: height,
            actual_width: width,
            actual_height: height,
            raw_data,
            rgba_cache: None,
            dirty: false,
            detected_layout: GridLayout::SingleLogical,
            layout_override: None,
        };

        Ok(Self {
            path,
            kind: ContainerKind::StandaloneDds {
                header,
                trailing_mips,
            },
            sections: vec![SprSection {
                images: vec![entry],
            }],
        })
    }

    fn parse_bmp_bytes(path: PathBuf, bytes: &[u8]) -> Result<Self, SpriteError> {
        let img = image::load_from_memory_with_format(bytes, image::ImageFormat::Bmp)?;
        let rgba = img.to_rgba8();
        let (w, h) = rgba.dimensions();
        if w == 0 || h == 0 || w > MAX_TEXTURE_DIM || h > MAX_TEXTURE_DIM {
            return Err(SpriteError::InvalidDimensions(w, h));
        }
        let byte_len = (w as usize)
            .checked_mul(h as usize)
            .and_then(|px| px.checked_mul(4))
            .ok_or(SpriteError::InvalidDimensions(w, h))?;
        let mut raw_bgra = Vec::with_capacity(byte_len);
        for px in rgba.pixels() {
            raw_bgra.push(px[2]);
            raw_bgra.push(px[1]);
            raw_bgra.push(px[0]);
            raw_bgra.push(px[3]);
        }

        let entry = SpriteEntry {
            format: D3dFormat::A8R8G8B8,
            width_rf: w,
            height_rf: h,
            actual_width: w,
            actual_height: h,
            raw_data: raw_bgra,
            rgba_cache: Some(rgba.into_raw()),
            dirty: false,
            detected_layout: GridLayout::SingleLogical,
            layout_override: None,
        };

        Ok(Self {
            path,
            kind: ContainerKind::StandaloneBmp,
            sections: vec![SprSection {
                images: vec![entry],
            }],
        })
    }

    pub fn total_sprites(&self) -> usize {
        self.sections.iter().map(|s| s.images.len()).sum()
    }

    pub fn has_dirty(&self) -> bool {
        self.sections
            .iter()
            .any(|s| s.images.iter().any(|img| img.dirty))
    }

    pub fn clear_dirty(&mut self) {
        for sec in &mut self.sections {
            for img in &mut sec.images {
                img.dirty = false;
            }
        }
    }

    pub fn to_spr_bytes(&self) -> Result<Vec<u8>, SpriteError> {
        let magic = match &self.kind {
            ContainerKind::Spr { magic } => *magic,
            _ => SPR_MAGIC,
        };
        let mut out = Vec::with_capacity(1024);
        out.extend_from_slice(&magic);
        out.write_u32::<LittleEndian>(self.sections.len() as u32)?;
        for sec in &self.sections {
            out.write_u32::<LittleEndian>(sec.images.len() as u32)?;
            for img in &sec.images {
                out.write_u32::<LittleEndian>(img.format.to_u32())?;
                out.write_u32::<LittleEndian>(img.width_rf)?;
                out.write_u32::<LittleEndian>(img.height_rf)?;
                out.write_u32::<LittleEndian>(img.actual_width)?;
                out.write_u32::<LittleEndian>(img.actual_height)?;
                out.write_u32::<LittleEndian>(img.raw_data.len() as u32)?;
                out.extend_from_slice(&img.raw_data);
            }
        }
        Ok(out)
    }

    /// Atomically writes `data` to `output_path` via a sibling `.synaptix-tmp` file
    /// and rename so interrupted writes never corrupt the target sprite/texture file.
    fn write_atomic_bytes(output_path: &Path, data: &[u8]) -> Result<(), SpriteError> {
        let file_name = output_path
            .file_name()
            .and_then(|n| n.to_str())
            .unwrap_or("sprite");
        let tmp_name = format!("{file_name}.synaptix-tmp.{}", std::process::id());
        let tmp_path = output_path.with_file_name(tmp_name);

        if let Err(e) = fs::write(&tmp_path, data) {
            let _ = fs::remove_file(&tmp_path);
            return Err(SpriteError::Io(e));
        }

        if let Err(_rename_err) = fs::rename(&tmp_path, output_path) {
            // Windows `fs::rename` fails if destination already exists; remove then rename.
            if output_path.exists() {
                if let Err(e) = fs::remove_file(output_path) {
                    let _ = fs::remove_file(&tmp_path);
                    return Err(SpriteError::Io(e));
                }
            }
            if let Err(e) = fs::rename(&tmp_path, output_path) {
                let _ = fs::remove_file(&tmp_path);
                return Err(SpriteError::Io(e));
            }
        }
        Ok(())
    }

    pub fn save_to(&mut self, output_path: &Path) -> Result<(), SpriteError> {
        let ext = output_path
            .extension()
            .and_then(|s| s.to_str())
            .unwrap_or("")
            .to_ascii_lowercase();

        if let Some(parent) = output_path.parent() {
            fs::create_dir_all(parent)?;
        }

        match ext.as_str() {
            "dds" => {
                let entry = self
                    .sections
                    .first()
                    .and_then(|s| s.images.first())
                    .ok_or_else(|| SpriteError::InvalidOperation("No sprite entry to save".into()))?;
                let mut out = Vec::with_capacity(128 + entry.raw_data.len());
                if let ContainerKind::StandaloneDds {
                    header,
                    trailing_mips,
                } = &self.kind
                {
                    let orig_h = u32::from_le_bytes(header[12..16].try_into().unwrap());
                    let orig_w = u32::from_le_bytes(header[16..20].try_into().unwrap());
                    if !entry.dirty && orig_w == entry.actual_width && orig_h == entry.actual_height {
                        out.extend_from_slice(header);
                        out.extend_from_slice(&entry.raw_data);
                        out.extend_from_slice(trailing_mips);
                        Self::write_atomic_bytes(output_path, &out)?;
                        return Ok(());
                    }
                }
                let hdr = build_dds_header(
                    entry.format,
                    entry.actual_width,
                    entry.actual_height,
                    entry.raw_data.len() as u32,
                )?;
                out.extend_from_slice(&hdr);
                out.extend_from_slice(&entry.raw_data);
                Self::write_atomic_bytes(output_path, &out)?;
            }
            "bmp" | "png" => {
                let entry = self
                    .sections
                    .first_mut()
                    .and_then(|s| s.images.first_mut())
                    .ok_or_else(|| SpriteError::InvalidOperation("No sprite entry to save".into()))?;
                let w = entry.actual_width;
                let h = entry.actual_height;
                let rgba = entry.ensure_decoded()?.to_vec();
                let img = image::RgbaImage::from_raw(w, h, rgba).ok_or_else(|| {
                    SpriteError::InvalidDimensions(w, h)
                })?;
                let mut encoded = std::io::Cursor::new(Vec::new());
                if ext == "bmp" {
                    image::DynamicImage::ImageRgba8(img)
                        .to_rgb8()
                        .write_to(&mut encoded, image::ImageFormat::Bmp)?;
                } else {
                    img.write_to(&mut encoded, image::ImageFormat::Png)?;
                }
                Self::write_atomic_bytes(output_path, encoded.get_ref())?;
            }
            _ => {
                let bytes = self.to_spr_bytes()?;
                Self::write_atomic_bytes(output_path, &bytes)?;
            }
        }
        Ok(())
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn test_corrupt_spr_huge_num_images_and_overflow_dims_rejected() {
        // num_images = 65535 (passes <= 65535 check) with no image records -> must fail before Vec::with_capacity
        let mut spr_huge_images = Vec::new();
        spr_huge_images.extend_from_slice(&SPR_MAGIC);
        spr_huge_images.extend_from_slice(&1u32.to_le_bytes()); // num_sections
        spr_huge_images.extend_from_slice(&65535u32.to_le_bytes()); // num_images
        assert!(SpriteDocument::from_bytes(PathBuf::from("corrupt.spr"), "spr", &spr_huge_images).is_err());

        // num_images = u32::MAX
        let mut spr_max_images = Vec::new();
        spr_max_images.extend_from_slice(&SPR_MAGIC);
        spr_max_images.extend_from_slice(&1u32.to_le_bytes());
        spr_max_images.extend_from_slice(&u32::MAX.to_le_bytes());
        assert!(SpriteDocument::from_bytes(PathBuf::from("corrupt_max.spr"), "spr", &spr_max_images).is_err());

        // Single image record with data_size = u32::MAX (tests pos.checked_add(data_size))
        let mut spr_overflow_data = Vec::new();
        spr_overflow_data.extend_from_slice(&SPR_MAGIC);
        spr_overflow_data.extend_from_slice(&1u32.to_le_bytes()); // num_sections
        spr_overflow_data.extend_from_slice(&1u32.to_le_bytes()); // num_images
        spr_overflow_data.extend_from_slice(&D3dFormat::A8R8G8B8.to_u32().to_le_bytes());
        spr_overflow_data.extend_from_slice(&4u32.to_le_bytes());
        spr_overflow_data.extend_from_slice(&4u32.to_le_bytes());
        spr_overflow_data.extend_from_slice(&4u32.to_le_bytes());
        spr_overflow_data.extend_from_slice(&4u32.to_le_bytes());
        spr_overflow_data.extend_from_slice(&u32::MAX.to_le_bytes());
        assert!(SpriteDocument::from_bytes(PathBuf::from("corrupt_data.spr"), "spr", &spr_overflow_data).is_err());

        // Overflow / out-of-range dimensions in expected_payload_len
        assert_eq!(D3dFormat::A8R8G8B8.expected_payload_len(u32::MAX, u32::MAX), None);
        assert_eq!(D3dFormat::Dxt1.expected_payload_len(MAX_TEXTURE_DIM + 1, 4), None);
        assert_eq!(D3dFormat::A8R8G8B8.expected_payload_len(0, 4), None);
        assert_eq!(D3dFormat::A8R8G8B8.expected_payload_len(4, 0), None);
    }

    #[test]
    fn test_dds_save_to_drops_trailing_mips_when_dirty() {
        let hdr = build_dds_header(D3dFormat::Dxt1, 4, 4, 8).unwrap();
        let mut dds_bytes = Vec::with_capacity(128 + 8 + 16);
        dds_bytes.extend_from_slice(&hdr);
        dds_bytes.extend_from_slice(&[0x11u8; 8]); // mip0
        dds_bytes.extend_from_slice(&[0xAAu8; 16]); // trailing_mips

        let mut doc = SpriteDocument::from_bytes(PathBuf::from("mip_test.dds"), "dds", &dds_bytes).unwrap();
        let tmp_dir = std::env::temp_dir();
        let clean_path = tmp_dir.join("synaptix_sprite_test_clean_mips.dds");
        let dirty_path = tmp_dir.join("synaptix_sprite_test_dirty_mips.dds");

        // Clean save preserves trailing_mips
        doc.save_to(&clean_path).unwrap();
        let clean_saved = fs::read(&clean_path).unwrap();
        assert_eq!(clean_saved.len(), 128 + 8 + 16);

        // Dirty save drops stale trailing_mips
        doc.sections[0].images[0].dirty = true;
        doc.save_to(&dirty_path).unwrap();
        let dirty_saved = fs::read(&dirty_path).unwrap();
        assert_eq!(dirty_saved.len(), 128 + 8);

        let _ = fs::remove_file(&clean_path);
        let _ = fs::remove_file(&dirty_path);
    }

    #[test]
    fn test_save_to_atomic_leaves_no_tmp_and_replaces_cleanly() {
        let hdr = build_dds_header(D3dFormat::Dxt1, 4, 4, 8).unwrap();
        let mut dds_bytes = Vec::with_capacity(128 + 8);
        dds_bytes.extend_from_slice(&hdr);
        dds_bytes.extend_from_slice(&[0x22u8; 8]);

        let mut doc =
            SpriteDocument::from_bytes(PathBuf::from("atomic_test.dds"), "dds", &dds_bytes)
                .unwrap();
        let tmp_dir = std::env::temp_dir().join(format!(
            "synaptix_sprite_atomic_test_{}",
            std::process::id()
        ));
        let _ = fs::remove_dir_all(&tmp_dir);
        fs::create_dir_all(&tmp_dir).unwrap();

        let out_dds = tmp_dir.join("out.dds");
        let out_png = tmp_dir.join("out.png");
        let out_spr = tmp_dir.join("out.spr");

        // Initial atomic save + overwrite existing target
        fs::write(&out_dds, b"stale_data").unwrap();
        doc.save_to(&out_dds).unwrap();
        assert_eq!(fs::read(&out_dds).unwrap(), dds_bytes);

        doc.save_to(&out_png).unwrap();
        assert!(out_png.is_file());

        doc.save_to(&out_spr).unwrap();
        assert!(out_spr.is_file());

        // Zero leftover .synaptix-tmp files in directory
        let leftovers: Vec<_> = fs::read_dir(&tmp_dir)
            .unwrap()
            .flatten()
            .filter(|e| e.file_name().to_string_lossy().contains(".synaptix-tmp"))
            .collect();
        assert!(leftovers.is_empty(), "leftover tmp files: {leftovers:?}");

        let _ = fs::remove_dir_all(&tmp_dir);
    }
}
