//! OdinTeam `.edf` DataTable envelope decryptor, record-array & coded-section readers,
//! `NDLanguage.edf` string loader, and `.rfs` 64-byte archive directory reader.
//!
//! Verified against:
//! - `RF_Online_415.bin` `sub_5CB890` (`C:378723`), `sub_5CBA00` (`C:378780`),
//!   `sub_5CBB00` (`C:378813`), `sub_5CD7C0` (`C:379568`), `sub_5DB090` (`Item.edf` `0xF100..0xF12F`),
//!   `sub_5DF1A0` (`NDLanguage.edf`), and `sub_9207A0` / `sub_91FDE0` (`.rfs` archive lookup).
//! - `SynaptixStudio/crates/synaptix-parser/src/edf.rs` (49/49 AoP 4.15 `.edf` files verified).

use std::collections::HashMap;
use std::path::Path;

use encoding_rs::WINDOWS_1252;
use serde::{Deserialize, Serialize};
use thiserror::Error;

pub const EDF_MAGIC: &[u8; 29] = b"RF Online by OdinTeam s(^O^)z";
pub const EDF_KEY_LEN: usize = 256;
pub const EDF_ENVELOPE_OVERHEAD: usize = 29 + 4 + EDF_KEY_LEN;

pub const RFS_ENTRY_BYTES: usize = 64;
pub const RFS_NAME_BYTES: usize = 56;

#[derive(Debug, Error)]
pub enum EdfError {
    #[error("I/O error: {0}")]
    Io(#[from] std::io::Error),
    #[error("not a valid OdinTeam EDF file (magic header mismatch or file < 289 bytes)")]
    InvalidMagic,
    #[error("EDF declared payload size {declared} exceeds file length {file_len}")]
    TruncatedEnvelope { declared: usize, file_len: usize },
    #[error("EDF table payload truncated at offset {offset} (needed {needed} bytes, remaining {remaining})")]
    TruncatedTable {
        offset: usize,
        needed: usize,
        remaining: usize,
    },
    #[error("invalid RFS archive directory: {0}")]
    InvalidRfs(String),
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub enum EdfCipher {
    /// Native AoP 4.15 client format: `[29B magic][u32 size][payload][256B key]`, `PlusMinus` transform.
    PlusMinus,
    /// Legacy external tool format: `[29B magic][u32 size][256B key][payload]`, plain `XOR`.
    LegacyXor,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct RecordArraySummary {
    pub index: usize,
    pub count: u32,
    pub stride: u32,
    pub byte_offset: usize,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct CodedSectionSummary {
    pub section_code: u16,
    pub table_index: usize,
    pub count: u32,
    pub stride: u32,
    pub byte_offset: usize,
}

/// Three-step key transform (`sub_5CBB00`, `RF_Online_415.bin.c:378813-378857`).
pub fn transform_edf_key(raw: &[u8; EDF_KEY_LEN]) -> [u8; EDF_KEY_LEN] {
    let mut k = *raw;
    for (i, b) in k.iter_mut().enumerate() {
        let d = 1u8 << ((i + 1) % 8);
        *b = if i % 2 == 0 {
            b.wrapping_sub(d)
        } else {
            b.wrapping_add(d)
        };
    }
    k.reverse();
    for pair in k.chunks_exact_mut(2) {
        pair.swap(0, 1);
    }
    k
}

fn apply_plus_minus(data: &mut [u8], raw_key: &[u8; EDF_KEY_LEN], encrypt: bool) {
    let k = transform_edf_key(raw_key);
    for (i, b) in data.iter_mut().enumerate() {
        let kk = k[(i + 1) % EDF_KEY_LEN];
        let subtract = (i % 2 == 0) != encrypt;
        *b = if subtract {
            b.wrapping_sub(kk)
        } else {
            b.wrapping_add(kk)
        };
    }
}

fn apply_xor(data: &mut [u8], key: &[u8; EDF_KEY_LEN]) {
    for (i, b) in data.iter_mut().enumerate() {
        *b ^= key[i % EDF_KEY_LEN];
    }
}

/// Decrypts an OdinTeam `.edf` container, returning native `PlusMinus` decryption first and
/// `LegacyXor` fallback second (`SynaptixStudio` dual-envelope parity).
pub fn decrypt_edf_candidates(data: &[u8]) -> Result<Vec<(Vec<u8>, EdfCipher)>, EdfError> {
    if data.len() < EDF_ENVELOPE_OVERHEAD || &data[..EDF_MAGIC.len()] != EDF_MAGIC {
        return Err(EdfError::InvalidMagic);
    }
    let size = u32::from_le_bytes(data[29..33].try_into().unwrap()) as usize;
    let end = EDF_ENVELOPE_OVERHEAD
        .checked_add(size)
        .filter(|&e| e <= data.len())
        .ok_or(EdfError::TruncatedEnvelope {
            declared: size,
            file_len: data.len(),
        })?;

    let mut out = Vec::with_capacity(2);

    // Candidate 1: Native AoP 4.15 client envelope (payload @ 33, 256B key @ 33 + size).
    let mut pm_key = [0u8; EDF_KEY_LEN];
    pm_key.copy_from_slice(&data[33 + size..end]);
    let mut pm_payload = data[33..33 + size].to_vec();
    apply_plus_minus(&mut pm_payload, &pm_key, false);
    out.push((pm_payload, EdfCipher::PlusMinus));

    // Candidate 2: Legacy tool XOR envelope (256B key @ 33, payload @ 289).
    let mut xor_key = [0u8; EDF_KEY_LEN];
    xor_key.copy_from_slice(&data[33..EDF_ENVELOPE_OVERHEAD]);
    let mut xor_payload = data[EDF_ENVELOPE_OVERHEAD..end].to_vec();
    apply_xor(&mut xor_payload, &xor_key);
    out.push((xor_payload, EdfCipher::LegacyXor));

    Ok(out)
}

/// Seals a raw DataTable payload into a native AoP 4.15 `PlusMinus` `.edf` envelope (for unit tests).
pub fn seal_edf_plus_minus(payload: &[u8], raw_key: &[u8; EDF_KEY_LEN]) -> Vec<u8> {
    let mut out = Vec::with_capacity(EDF_ENVELOPE_OVERHEAD + payload.len());
    out.extend_from_slice(EDF_MAGIC);
    out.extend_from_slice(&(payload.len() as u32).to_le_bytes());
    let start = out.len();
    out.extend_from_slice(payload);
    apply_plus_minus(&mut out[start..], raw_key, true);
    out.extend_from_slice(raw_key);
    out
}

/// Walks sequential `[u32 count][u32 stride][count * stride]` record arrays (`sub_5CD7C0`).
pub fn parse_record_arrays(
    payload: &[u8],
    max_arrays: usize,
) -> Result<Vec<RecordArraySummary>, EdfError> {
    let mut cursor = 0usize;
    let mut summaries = Vec::new();
    while cursor < payload.len() && summaries.len() < max_arrays {
        if payload.len() - cursor < 8 {
            return Err(EdfError::TruncatedTable {
                offset: cursor,
                needed: 8,
                remaining: payload.len() - cursor,
            });
        }
        let count = u32::from_le_bytes(payload[cursor..cursor + 4].try_into().unwrap());
        let stride = u32::from_le_bytes(payload[cursor + 4..cursor + 8].try_into().unwrap());
        let body_bytes = (count as usize)
            .checked_mul(stride as usize)
            .ok_or(EdfError::TruncatedTable {
                offset: cursor + 8,
                needed: usize::MAX,
                remaining: payload.len() - (cursor + 8),
            })?;
        let data_offset = cursor + 8;
        if payload.len() - data_offset < body_bytes {
            return Err(EdfError::TruncatedTable {
                offset: data_offset,
                needed: body_bytes,
                remaining: payload.len() - data_offset,
            });
        }
        summaries.push(RecordArraySummary {
            index: summaries.len(),
            count,
            stride,
            byte_offset: data_offset,
        });
        cursor = data_offset + body_bytes;
    }
    Ok(summaries)
}

/// Parses `Item.edf` coded sections (`0xF100..=0xF12D`, `sub_5DB090` `RF_Online_415.bin.c:386549`).
pub fn parse_item_coded_sections(payload: &[u8]) -> Result<Vec<CodedSectionSummary>, EdfError> {
    let mut cursor = 0usize;
    let mut sections = Vec::with_capacity(46);
    while cursor + 10 <= payload.len() {
        let code = u16::from_le_bytes(payload[cursor..cursor + 2].try_into().unwrap());
        let len = u32::from_le_bytes(payload[cursor + 2..cursor + 6].try_into().unwrap()) as usize;
        let _stored_off = u32::from_le_bytes(payload[cursor + 6..cursor + 10].try_into().unwrap());
        let body_start = cursor + 10;
        let body_end = body_start
            .checked_add(len)
            .filter(|&e| e <= payload.len())
            .ok_or(EdfError::TruncatedTable {
                offset: body_start,
                needed: len,
                remaining: payload.len().saturating_sub(body_start),
            })?;

        if (0xF100..=0xF12D).contains(&code) && len >= 8 {
            let count = u32::from_le_bytes(payload[body_start..body_start + 4].try_into().unwrap());
            let stride =
                u32::from_le_bytes(payload[body_start + 4..body_start + 8].try_into().unwrap());
            let rows_len = (count as usize).saturating_mul(stride as usize);
            if 8 + rows_len <= len {
                sections.push(CodedSectionSummary {
                    section_code: code,
                    table_index: usize::from(code - 0xF100),
                    count,
                    stride,
                    byte_offset: body_start + 8,
                });
            }
        }
        cursor = body_end;
    }
    Ok(sections)
}

/// Parses `DataTable/<locale>/NDLanguage.edf` (`[u32 n]` then `n * {i32 id, i32 len, char[len]}`
/// per `sub_5DF1A0`, `RF_Online_415.bin.c:388250-388292`).
pub fn parse_nd_language_payload(payload: &[u8]) -> Result<HashMap<i32, String>, EdfError> {
    if payload.len() < 4 {
        return Err(EdfError::TruncatedTable {
            offset: 0,
            needed: 4,
            remaining: payload.len(),
        });
    }
    let count = u32::from_le_bytes(payload[0..4].try_into().unwrap()) as usize;
    if count > 1_000_000 {
        return Err(EdfError::TruncatedTable {
            offset: 0,
            needed: count,
            remaining: payload.len(),
        });
    }
    let mut cursor = 4usize;
    let mut table = HashMap::with_capacity(count.min(65_536));
    for _ in 0..count {
        if payload.len() - cursor < 8 {
            return Err(EdfError::TruncatedTable {
                offset: cursor,
                needed: 8,
                remaining: payload.len() - cursor,
            });
        }
        let id = i32::from_le_bytes(payload[cursor..cursor + 4].try_into().unwrap());
        let raw_len = i32::from_le_bytes(payload[cursor + 4..cursor + 8].try_into().unwrap());
        if raw_len < 0 {
            return Err(EdfError::TruncatedTable {
                offset: cursor + 4,
                needed: 0,
                remaining: 0,
            });
        }
        let len = raw_len as usize;
        cursor += 8;
        if payload.len() - cursor < len {
            return Err(EdfError::TruncatedTable {
                offset: cursor,
                needed: len,
                remaining: payload.len() - cursor,
            });
        }
        let raw_bytes = &payload[cursor..cursor + len];
        let trimmed_end = raw_bytes.iter().position(|&b| b == 0).unwrap_or(len);
        let (cow, _, _) = WINDOWS_1252.decode(&raw_bytes[..trimmed_end]);
        table.insert(id, cow.into_owned());
        cursor += len;
    }
    Ok(table)
}

pub fn load_nd_language_file(path: &Path) -> Result<(HashMap<i32, String>, EdfCipher), EdfError> {
    let raw = std::fs::read(path)?;
    let candidates = decrypt_edf_candidates(&raw)?;
    let mut last_err = None;
    for (payload, cipher) in candidates {
        match parse_nd_language_payload(&payload) {
            Ok(map) => return Ok((map, cipher)),
            Err(err) => last_err = Some(err),
        }
    }
    Err(last_err.unwrap_or(EdfError::InvalidMagic))
}

/// Authentic AoP 4.15 `DataTable/SkillForce.edf` record (`Array 0` = Forces `1096B`, `Array 1` = Combat Skills `1120B`).
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct SkillForceEdfRecord {
    pub index: u32,
    pub is_force: bool,
    /// `0` = Melee, `1` = Range, `2` = Launcher/Unit, `3` = Force, `4` = Class/Leader.
    pub mastery_class: u8,
    /// `0` = Basic (1 PT), `1` = Expert (30 PT), `2` = Elite (50 PT), `3` = Master/Grandeur (80 PT).
    pub tier_grade: u8,
    pub required_pt: u8,
    /// Required weapon family label (`"MELEE"`, `"RANGED"`, `"FORCE_STAFF_OR_ANY"`, `"ANY"`).
    pub weapon_family: String,
    pub category: String,
    pub name: String,
}

fn read_edf_cstr(slice: &[u8]) -> String {
    let end = slice.iter().position(|&b| b == 0).unwrap_or(slice.len());
    let (cow, _, _) = WINDOWS_1252.decode(&slice[..end]);
    cow.trim().to_string()
}

pub fn tier_grade_to_required_pt(grade: u8) -> u8 {
    match grade {
        0 => 1,
        1 => 30,
        2 => 50,
        _ => 80,
    }
}

/// Parses `SkillForce.edf` Array 0 (Force matrix) and Array 1 (Combat Skill matrix).
pub fn parse_skill_force_edf_payload(
    payload: &[u8],
) -> Result<(Vec<SkillForceEdfRecord>, Vec<SkillForceEdfRecord>), EdfError> {
    let arrays = parse_record_arrays(payload, 2)?;
    if arrays.len() < 2 {
        return Err(EdfError::TruncatedTable {
            offset: 0,
            needed: 16,
            remaining: payload.len(),
        });
    }

    let mut forces = Vec::new();
    let a0 = &arrays[0];
    let s0 = a0.stride as usize;
    if s0 >= 144 {
        for i in 0..(a0.count as usize) {
            let base = a0.byte_offset + i * s0;
            let row = &payload[base..base + s0];
            let idx = u32::from_le_bytes(row[0..4].try_into().unwrap());
            let enabled = row[13] != 0 || i < 88;
            let cat = read_edf_cstr(&row[16..80]);
            let name = read_edf_cstr(&row[80..144]);
            if !enabled || name.is_empty() || name == "0" {
                continue;
            }
            let tier_grade = (i as u8 / 6).min(3);
            forces.push(SkillForceEdfRecord {
                index: idx,
                is_force: true,
                mastery_class: 3,
                tier_grade,
                required_pt: tier_grade_to_required_pt(tier_grade),
                weapon_family: "ANY".to_string(),
                category: if cat.is_empty() { "Force".to_string() } else { cat },
                name,
            });
        }
    }

    let mut skills = Vec::new();
    let a1 = &arrays[1];
    let s1 = a1.stride as usize;
    if s1 >= 144 {
        for i in 0..(a1.count as usize) {
            let base = a1.byte_offset + i * s1;
            let row = &payload[base..base + s1];
            let idx = u32::from_le_bytes(row[0..4].try_into().unwrap());
            let mastery_class = row[12];
            let tier_grade = row[15].min(3);
            let cat = read_edf_cstr(&row[16..80]);
            let name = read_edf_cstr(&row[80..144]);
            if name.is_empty() || name == "0" || mastery_class >= 6 {
                continue;
            }
            let weapon_family = match mastery_class {
                0 => "MELEE",
                1 | 2 => "RANGED",
                _ => "ANY",
            }
            .to_string();
            skills.push(SkillForceEdfRecord {
                index: idx,
                is_force: false,
                mastery_class,
                tier_grade,
                required_pt: tier_grade_to_required_pt(tier_grade),
                weapon_family,
                category: if cat.is_empty() { "Combat".to_string() } else { cat },
                name,
            });
        }
    }

    Ok((skills, forces))
}

pub fn load_skill_force_edf_file(
    path: &Path,
) -> Result<(Vec<SkillForceEdfRecord>, Vec<SkillForceEdfRecord>, EdfCipher), EdfError> {
    let raw = std::fs::read(path)?; 
    let candidates = decrypt_edf_candidates(&raw)?;
    let mut last_err = None;
    for (payload, cipher) in candidates {
        match parse_skill_force_edf_payload(&payload) {
            Ok((sk, fc)) => return Ok((sk, fc, cipher)),
            Err(err) => last_err = Some(err),
        }
    }
    Err(last_err.unwrap_or(EdfError::InvalidMagic))
}

/// `.rfs` flat archive entry (`sub_9207A0` / `sub_91EBC0`, `64`-byte record).
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct RfsEntryMeta {
    pub name: String,
    pub name_truncated: bool,
    pub offset: u32,
    pub size: u32,
}

/// Read-only `.rfs` archive directory index (`[u32 count]` + `count * {char[56], u32 offset, u32 size}`).
#[derive(Debug, Clone)]
pub struct RfsDirectory {
    entries: Vec<RfsEntryMeta>,
    lookup_lower: HashMap<String, usize>,
}

impl RfsDirectory {
    pub fn parse_header(bytes: &[u8]) -> Result<Self, EdfError> {
        if bytes.len() < 4 {
            return Err(EdfError::InvalidRfs("shorter than 4-byte entry count".into()));
        }
        let count = u32::from_le_bytes(bytes[0..4].try_into().unwrap()) as usize;
        let dir_end = 4usize
            .checked_add(
                count
                    .checked_mul(RFS_ENTRY_BYTES)
                    .ok_or_else(|| EdfError::InvalidRfs("entry count overflow".into()))?,
            )
            .filter(|&e| e <= bytes.len())
            .ok_or_else(|| EdfError::InvalidRfs("directory exceeds file size".into()))?;

        let mut entries = Vec::with_capacity(count);
        let mut lookup_lower = HashMap::with_capacity(count);
        let mut cursor = 4usize;
        while cursor < dir_end {
            let name_field = &bytes[cursor..cursor + RFS_NAME_BYTES];
            let mut end = 0usize;
            let mut truncated = false;
            while end < RFS_NAME_BYTES {
                let b = name_field[end];
                if b == 0 {
                    break;
                }
                if !(0x20..=0x7E).contains(&b) {
                    truncated = true;
                    break;
                }
                end += 1;
            }
            let name = String::from_utf8_lossy(&name_field[..end]).into_owned();
            let offset = u32::from_le_bytes(bytes[cursor + 56..cursor + 60].try_into().unwrap());
            let size = u32::from_le_bytes(bytes[cursor + 60..cursor + 64].try_into().unwrap());
            if u64::from(offset) + u64::from(size) > bytes.len() as u64 {
                return Err(EdfError::InvalidRfs(format!(
                    "entry '{name}' slice ({offset} + {size}) exceeds archive size {}",
                    bytes.len()
                )));
            }
            // Native sub_91FC40 keeps the first insertion on duplicate keys.
            lookup_lower
                .entry(name.to_ascii_lowercase())
                .or_insert(entries.len());
            entries.push(RfsEntryMeta {
                name,
                name_truncated: truncated,
                offset,
                size,
            });
            cursor += RFS_ENTRY_BYTES;
        }
        Ok(Self {
            entries,
            lookup_lower,
        })
    }

    pub fn entries(&self) -> &[RfsEntryMeta] {
        &self.entries
    }

    pub fn find(&self, name: &str) -> Option<&RfsEntryMeta> {
        let idx = *self.lookup_lower.get(&name.to_ascii_lowercase())?;
        self.entries.get(idx)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn edf_nd_language_seal_and_parse_roundtrip() {
        let mut payload = Vec::new();
        payload.extend_from_slice(&2u32.to_le_bytes());
        // Entry 1: id=100, "Ether of Heaven\0"
        let s1 = b"Ether of Heaven\0";
        payload.extend_from_slice(&100i32.to_le_bytes());
        payload.extend_from_slice(&(s1.len() as i32).to_le_bytes());
        payload.extend_from_slice(s1);
        // Entry 2: id=200, "Cauldron of Ash"
        let s2 = b"Cauldron of Ash";
        payload.extend_from_slice(&200i32.to_le_bytes());
        payload.extend_from_slice(&(s2.len() as i32).to_le_bytes());
        payload.extend_from_slice(s2);

        let key: [u8; EDF_KEY_LEN] = core::array::from_fn(|i| (i * 19 + 7) as u8);
        let sealed = seal_edf_plus_minus(&payload, &key);

        let candidates = decrypt_edf_candidates(&sealed).unwrap();
        assert_eq!(candidates[0].1, EdfCipher::PlusMinus);
        assert_eq!(candidates[0].0, payload);

        let strings = parse_nd_language_payload(&candidates[0].0).unwrap();
        assert_eq!(strings.get(&100).map(String::as_str), Some("Ether of Heaven"));
        assert_eq!(strings.get(&200).map(String::as_str), Some("Cauldron of Ash"));
    }

    #[test]
    fn rfs_directory_first_insertion_wins_case_insensitively() {
        let body_a = b"MESH08_FIRST";
        let body_b = b"MESH08_SECOND";
        let dir_end = 4 + 2 * RFS_ENTRY_BYTES;
        let off_a = dir_end as u32;
        let off_b = (dir_end + body_a.len()) as u32;

        let mut archive = Vec::new();
        archive.extend_from_slice(&2u32.to_le_bytes());

        let mut e1 = [0u8; 64];
        e1[..12].copy_from_slice(b"Accretia.BN\0");
        e1[56..60].copy_from_slice(&off_a.to_le_bytes());
        e1[60..64].copy_from_slice(&(body_a.len() as u32).to_le_bytes());
        archive.extend_from_slice(&e1);

        let mut e2 = [0u8; 64];
        e2[..12].copy_from_slice(b"accretia.bn\0");
        e2[56..60].copy_from_slice(&off_b.to_le_bytes());
        e2[60..64].copy_from_slice(&(body_b.len() as u32).to_le_bytes());
        archive.extend_from_slice(&e2);

        archive.extend_from_slice(body_a);
        archive.extend_from_slice(body_b);

        let dir = RfsDirectory::parse_header(&archive).unwrap();
        assert_eq!(dir.entries().len(), 2);
        let hit = dir.find("ACCRETIA.BN").unwrap();
        assert_eq!(hit.offset, off_a);
        assert_eq!(hit.size, body_a.len() as u32);
    }

    #[test]
    fn edf_skill_force_seal_and_parse_roundtrip() {
        let mut payload = Vec::new();
        // Array 0: 1 Force row (stride 1096)
        payload.extend_from_slice(&1u32.to_le_bytes());
        payload.extend_from_slice(&1096u32.to_le_bytes());
        let mut f_row = vec![0u8; 1096];
        f_row[0..4].copy_from_slice(&7u32.to_le_bytes());
        f_row[13] = 1;
        f_row[16..20].copy_from_slice(b"Holy");
        f_row[80..90].copy_from_slice(b"Ether Nova");
        payload.extend_from_slice(&f_row);

        // Array 1: 1 Melee Expert Skill row (stride 1120)
        payload.extend_from_slice(&1u32.to_le_bytes());
        payload.extend_from_slice(&1120u32.to_le_bytes());
        let mut s_row = vec![0u8; 1120];
        s_row[0..4].copy_from_slice(&12u32.to_le_bytes());
        s_row[12] = 0; // Melee
        s_row[13] = 1;
        s_row[15] = 1; // Expert (30 PT)
        s_row[16..28].copy_from_slice(b"Melee Expert");
        s_row[80..93].copy_from_slice(b"Cross-Cleaver");
        payload.extend_from_slice(&s_row);

        let key: [u8; EDF_KEY_LEN] = core::array::from_fn(|i| (i * 11 + 3) as u8);
        let sealed = seal_edf_plus_minus(&payload, &key);
        let dec = decrypt_edf_candidates(&sealed).unwrap();
        let (skills, forces) = parse_skill_force_edf_payload(&dec[0].0).unwrap();
        assert_eq!(forces.len(), 1);
        assert_eq!(forces[0].name, "Ether Nova");
        assert_eq!(skills.len(), 1);
        assert_eq!(skills[0].name, "Cross-Cleaver");
        assert_eq!(skills[0].required_pt, 30);
        assert_eq!(skills[0].weapon_family, "MELEE");
    }
}
