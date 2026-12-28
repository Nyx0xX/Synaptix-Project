//! Milestone 6 (`M6`) `RF_Bin/script/*.dat` monster, monster special-AI, and item looting
//! binary record decoders (`MonsterCharacter.dat` `2484B`, `MonsterCharacterAI.dat` `176B`,
//! `ItemLooting.dat` `1684B`).
//!
//! All MSVC x64 field offsets are verified 1:1 against `ZoneServer_Regular_1_0_x64 (Default).exe.h`.

#![allow(non_snake_case, non_camel_case_types)]

use zs_protocol::read_fixed_cstr;

use crate::tables::GameDataTables;
use crate::_base_fld;

pub const MONSTER_CHARACTER_STRIDE: usize = 2484;
pub const MONSTER_CHARACTER_AI_STRIDE: usize = 176;
pub const ITEM_LOOTING_STRIDE: usize = 1684;

#[inline]
fn i32_at(row: &[u8], off: usize) -> i32 {
    if off + 4 <= row.len() {
        i32::from_le_bytes([row[off], row[off + 1], row[off + 2], row[off + 3]])
    } else {
        0
    }
}

#[inline]
fn f32_at(row: &[u8], off: usize) -> f32 {
    if off + 4 <= row.len() {
        f32::from_le_bytes([row[off], row[off + 1], row[off + 2], row[off + 3]])
    } else {
        0.0
    }
}

/// Decoded combat, AI, and reward summary of native `struct _monster_fld : _base_fld`
/// (`sizeof == 2484`, `.h:21975-22100`, `script/MonsterCharacter.dat`).
#[derive(Debug, Clone, PartialEq)]
pub struct MonsterRecordSummary {
    pub m_dwIndex: u32,
    pub m_strCode: String,
    pub m_strName: String,
    pub m_nMobGrade: i32,
    pub m_nRaceCode: i32,
    pub m_nKillPoint: i32,
    pub m_nPreAttRange: i32,
    pub m_nMaxMoveArea: i32,
    pub m_fLevel: f32,
    /// `_monster_fld::m_bMonsterCondition` @272, read by native `CMonster::IsBossMonster`.
    pub m_bMonsterCondition: i32,
    pub m_nUpLooting: i32,
    pub m_nDnLooting: i32,
    pub m_fExt: f32,
    pub m_fAttFcStd: f32,
    pub m_nProperty: i32,
    pub m_fAttGap: f32,
    pub m_fStdDefFc: f32,
    pub m_fDefGap: f32,
    pub m_fFireTol: f32,
    pub m_fWaterTol: f32,
    pub m_fSoilTol: f32,
    pub m_fWindTol: f32,
    pub m_fMaxHP: f32,
    pub m_fHPRecDelay: f32,
    pub m_fHPRecUnit: f32,
    pub m_fAttSpd: f32,
    pub m_fViewExt: f32,
    pub m_fAttExt: f32,
    pub m_fMRefExt: f32,
    pub m_fMovSpd: f32,
    pub m_fWarMovSpd: f32,
    pub m_fWidth: f32,
    pub m_fWaitTime: f32,
    pub m_fOffensiveRate: f32,
    pub m_nOffensiveType: i32,
}

impl MonsterRecordSummary {
    pub fn from_row(row: &[u8]) -> Option<Self> {
        if row.len() < MONSTER_CHARACTER_STRIDE {
            return None;
        }
        let base = _base_fld::from_row_prefix(row)?;
        Some(Self {
            m_dwIndex: base.m_dwIndex,
            m_strCode: base.m_strCode,
            m_strName: read_fixed_cstr(&row[68..132]),
            m_nMobGrade: i32_at(row, 196),
            m_nRaceCode: i32_at(row, 200),
            m_nKillPoint: i32_at(row, 208),
            m_nPreAttRange: i32_at(row, 220),
            m_nMaxMoveArea: i32_at(row, 240),
            m_fLevel: f32_at(row, 268),
            m_bMonsterCondition: i32_at(row, 272),
            m_nUpLooting: i32_at(row, 284),
            m_nDnLooting: i32_at(row, 288),
            m_fExt: f32_at(row, 292),
            m_fAttFcStd: f32_at(row, 296),
            m_nProperty: i32_at(row, 304),
            m_fAttGap: f32_at(row, 308),
            m_fStdDefFc: f32_at(row, 344),
            m_fDefGap: f32_at(row, 348),
            m_fFireTol: f32_at(row, 364),
            m_fWaterTol: f32_at(row, 368),
            m_fSoilTol: f32_at(row, 372),
            m_fWindTol: f32_at(row, 376),
            m_fMaxHP: f32_at(row, 1708),
            m_fHPRecDelay: f32_at(row, 1712),
            m_fHPRecUnit: f32_at(row, 1716),
            m_fAttSpd: f32_at(row, 1720),
            m_fViewExt: f32_at(row, 1748),
            m_fAttExt: f32_at(row, 1752),
            m_fMRefExt: f32_at(row, 1756),
            m_fMovSpd: f32_at(row, 1764),
            m_fWarMovSpd: f32_at(row, 1768),
            m_fWidth: f32_at(row, 1780),
            m_fWaitTime: f32_at(row, 1784),
            m_fOffensiveRate: f32_at(row, 2008),
            m_nOffensiveType: i32_at(row, 2012),
        })
    }

    /// Returns `true` for Boss / Pit Boss grade monsters (`m_nMobGrade >= 3`).
    #[inline]
    pub fn is_pit_boss(&self) -> bool {
        self.m_nMobGrade >= 3
    }

    /// Returns `true` if the monster proactively acquires nearby targets.
    #[inline]
    pub fn is_aggressive(&self) -> bool {
        self.m_nOffensiveType > 0 || self.m_fOffensiveRate > 0.0
    }
}

/// Decoded special-attack AI behavior row from native `struct _monster_sp_fld : _base_fld`
/// (`sizeof == 176`, `0xB0`, `script/MonsterCharacterAI.dat`).
#[derive(Debug, Clone, PartialEq)]
pub struct MonsterSpSummary {
    pub m_dwIndex: u32,
    pub m_strCode: String,
    pub m_nSpecialAttType: i32,
    pub m_strSpecialAttCode: String,
    pub m_nAttLv: i32,
    pub m_fSpecialRange: f32,
    pub m_nMotiveCondition: i32,
    pub m_nMotiveValue: i32,
    pub m_nMotiveExceptionCondition: i32,
    pub m_nMotiveExceptionValue: i32,
    pub m_nMotiveTime: i32,
    pub m_nDstType: i32,
    pub m_nLimitCount: i32,
    pub m_nProbability: i32,
}

impl MonsterSpSummary {
    pub fn from_row(row: &[u8]) -> Option<Self> {
        if row.len() < MONSTER_CHARACTER_AI_STRIDE {
            return None;
        }
        let base = _base_fld::from_row_prefix(row)?;
        Some(Self {
            m_dwIndex: base.m_dwIndex,
            m_strCode: base.m_strCode,
            m_nSpecialAttType: i32_at(row, 68),
            m_strSpecialAttCode: read_fixed_cstr(&row[72..136]),
            m_nAttLv: i32_at(row, 136),
            m_fSpecialRange: f32_at(row, 140),
            m_nMotiveCondition: i32_at(row, 144),
            m_nMotiveValue: i32_at(row, 148),
            m_nMotiveExceptionCondition: i32_at(row, 152),
            m_nMotiveExceptionValue: i32_at(row, 156),
            m_nMotiveTime: i32_at(row, 160),
            m_nDstType: i32_at(row, 164),
            m_nLimitCount: i32_at(row, 168),
            m_nProbability: i32_at(row, 172),
        })
    }
}

/// Decoded monster drop table row from native `struct _ItemLooting_fld : _base_fld`
/// (`sizeof == 1684`, `.h:30080-30089`, `script/ItemLooting.dat`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ItemLootingSummary {
    pub m_dwIndex: u32,
    pub m_strCode: String,
    pub m_nLootRate: i32,
    pub m_nLootTime: i32,
    pub m_nOperationCount: i32,
    pub m_nLootListCount: i32,
    /// Codes up to the first `"0"`; native cuts the list there (`.c:217400`).
    pub item_codes: Vec<String>,
}

impl ItemLootingSummary {
    pub fn from_row(row: &[u8]) -> Option<Self> {
        if row.len() < ITEM_LOOTING_STRIDE {
            return None;
        }
        let base = _base_fld::from_row_prefix(row)?;
        let m_nLootRate = i32_at(row, 68);
        let m_nLootTime = i32_at(row, 72);
        let m_nOperationCount = i32_at(row, 76);
        let m_nLootListCount = i32_at(row, 80);

        let max_slots = usize::try_from(m_nLootListCount.clamp(0, 200)).unwrap_or(0);
        let mut item_codes = Vec::new();
        for i in 0..max_slots {
            let off = 84 + i * 8;
            let code = read_fixed_cstr(&row[off..off + 8]);
            let trimmed = code.trim();
            if trimmed == "0" {
                break;
            }
            // An empty or unknown code stays in the list: native keeps the slot with
            // `bExist == 0`, and picking it costs one of the ten tries.
            item_codes.push(trimmed.to_string());
        }

        Some(Self {
            m_dwIndex: base.m_dwIndex,
            m_strCode: base.m_strCode,
            m_nLootRate,
            m_nLootTime,
            m_nOperationCount,
            m_nLootListCount,
            item_codes,
        })
    }
}

impl GameDataTables {
    /// Decodes a `MonsterCharacter.dat` (`2484B`) row by record index.
    pub fn decode_monster_record(&self, index: usize) -> Option<MonsterRecordSummary> {
        self.m_tblMonster
            .GetRecord(index)
            .and_then(MonsterRecordSummary::from_row)
    }

    /// Finds and decodes a `MonsterCharacter.dat` row by case-insensitive `m_strCode`.
    /// `_monster_fld::m_nKillPoint` (@208).
    pub fn monster_kill_point(&self, index: u16) -> Option<u32> {
        let row = self.m_tblMonster.GetRecord(usize::from(index))?;
        let point = i32::from_le_bytes(row.get(208..212)?.try_into().ok()?);
        Some(point.max(0) as u32)
    }

    pub fn find_monster_record_by_code(&self, code: &str) -> Option<MonsterRecordSummary> {
        self.m_tblMonster
            .GetRecordByCode(code)
            .and_then(|(_, row)| MonsterRecordSummary::from_row(row))
    }

    /// Decodes a `MonsterCharacterAI.dat` (`176B`) row by record index.
    pub fn decode_monster_ai_sp(&self, index: usize) -> Option<MonsterSpSummary> {
        self.m_tblMonsterAI
            .GetRecord(index)
            .and_then(MonsterSpSummary::from_row)
    }

    /// Decodes an `ItemLooting.dat` (`1684B`) row by record index.
    pub fn decode_item_looting(&self, index: usize) -> Option<ItemLootingSummary> {
        self.m_tblItemLoot
            .GetRecord(index)
            .and_then(ItemLootingSummary::from_row)
    }

    /// Finds and decodes an `ItemLooting.dat` row matching `monster_code`.
    pub fn find_item_looting_by_code(&self, monster_code: &str) -> Option<ItemLootingSummary> {
        self.m_tblItemLoot
            .GetRecordByCode(monster_code)
            .and_then(|(_, row)| ItemLootingSummary::from_row(row))
    }

    /// Finds and decodes ALL `ItemLooting.dat` bucket rows sharing `monster_code`.
    /// Native AoP 4.15 `ItemLooting.dat` stores multiple consecutive rows per monster code
    /// (one row per drop bucket/tier).
    pub fn find_all_item_looting_by_code(&self, monster_code: &str) -> Vec<ItemLootingSummary> {
        let target = monster_code.trim();
        let mut out = Vec::new();
        for i in 0..self.m_tblItemLoot.record_count() {
            let Some(row) = self.m_tblItemLoot.GetRecord(i) else {
                continue;
            };
            // Compare the raw code bytes: this scan runs over 10,864 rows on every kill.
            let Some(code) = row.get(4..68) else {
                continue;
            };
            let len = code.iter().position(|&b| b == 0).unwrap_or(code.len());
            if code[..len].eq_ignore_ascii_case(target.as_bytes()) {
                if let Some(summary) = ItemLootingSummary::from_row(row) {
                    if !summary.item_codes.is_empty() {
                        out.push(summary);
                    }
                }
            }
        }
        out
    }

    /// Resolves an `ItemLooting.dat` item code (e.g. `"iyyyy01"`) to `(byTableCode, wItemIndex)`
    /// across all 37 `m_tblItemData` tables.
    pub fn resolve_item_code(&self, item_code: &str) -> Option<(u8, u16)> {
        let needle = item_code.trim();
        if needle.is_empty() || needle == "0" {
            return None;
        }
        for (tbl_idx, tbl) in self.m_tblItemData.iter().enumerate() {
            if let Some((_, row)) = tbl.GetRecordByCode(needle) {
                if let Some(base) = _base_fld::from_row_prefix(row) {
                    return Some((tbl_idx as u8, base.m_dwIndex as u16));
                }
            }
        }
        None
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn decode_synthetic_monster_ai_and_looting_rows() {
        let mut mon = vec![0u8; MONSTER_CHARACTER_STRIDE];
        mon[0..4].copy_from_slice(&7u32.to_le_bytes());
        mon[4..11].copy_from_slice(b"00007\0\0");
        mon[68..76].copy_from_slice(b"YoungF\0\0");
        mon[196..200].copy_from_slice(&3i32.to_le_bytes()); // Pit Boss grade
        mon[268..272].copy_from_slice(&50.0f32.to_le_bytes());
        mon[296..300].copy_from_slice(&1200.0f32.to_le_bytes());
        mon[344..348].copy_from_slice(&450.0f32.to_le_bytes());
        mon[1708..1712].copy_from_slice(&250_000.0f32.to_le_bytes());
        mon[1748..1752].copy_from_slice(&180.0f32.to_le_bytes());
        mon[1752..1756].copy_from_slice(&55.0f32.to_le_bytes());
        mon[1764..1768].copy_from_slice(&2.5f32.to_le_bytes());
        mon[1768..1772].copy_from_slice(&4.0f32.to_le_bytes());
        mon[2012..2016].copy_from_slice(&1i32.to_le_bytes());

        let m = MonsterRecordSummary::from_row(&mon).unwrap();
        assert_eq!(m.m_dwIndex, 7);
        assert_eq!(m.m_strCode, "00007");
        assert_eq!(m.m_strName, "YoungF");
        assert!(m.is_pit_boss());
        assert!(m.is_aggressive());
        assert!((m.m_fMaxHP - 250_000.0).abs() < 0.01);
        assert!((m.m_fAttFcStd - 1200.0).abs() < 0.01);
        assert!((m.m_fStdDefFc - 450.0).abs() < 0.01);

        let mut sp = vec![0u8; MONSTER_CHARACTER_AI_STRIDE];
        sp[0..4].copy_from_slice(&2u32.to_le_bytes());
        sp[4..9].copy_from_slice(b"sp02\0");
        sp[68..72].copy_from_slice(&1i32.to_le_bytes());
        sp[72..79].copy_from_slice(b"sk_aoe\0");
        sp[140..144].copy_from_slice(&90.0f32.to_le_bytes());
        sp[172..176].copy_from_slice(&35i32.to_le_bytes());
        let s = MonsterSpSummary::from_row(&sp).unwrap();
        assert_eq!(s.m_strSpecialAttCode, "sk_aoe");
        assert_eq!(s.m_nProbability, 35);
        assert!((s.m_fSpecialRange - 90.0).abs() < 0.01);

        let mut loot = vec![0u8; ITEM_LOOTING_STRIDE];
        loot[0..4].copy_from_slice(&7u32.to_le_bytes());
        loot[4..10].copy_from_slice(b"00007\0");
        loot[68..72].copy_from_slice(&8000i32.to_le_bytes());
        loot[76..80].copy_from_slice(&3i32.to_le_bytes());
        loot[80..84].copy_from_slice(&2i32.to_le_bytes());
        loot[84..91].copy_from_slice(b"iyyyy01");
        loot[92..99].copy_from_slice(b"ipaaa01");
        loot[80..84].copy_from_slice(&5i32.to_le_bytes());
        loot[100..101].copy_from_slice(b"0");
        loot[108..115].copy_from_slice(b"ipaaa02");
        let l = ItemLootingSummary::from_row(&loot).unwrap();
        assert_eq!(l.m_nLootRate, 8000);
        assert_eq!(l.m_nOperationCount, 3);
        assert_eq!(l.item_codes, vec!["iyyyy01", "ipaaa01"]);
    }
}
