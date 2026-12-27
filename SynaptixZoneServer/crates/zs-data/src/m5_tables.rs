//! Milestone 5 (`M5`) `RF_Bin/script/*.dat` combat, skill, force, potion-effect, and weapon
//! binary record decoders (`Skill.dat` `1168B`, `force.dat` `1088B`, `ClassSkill.dat` `1168B`,
//! `BulletItemEffect.dat` `1168B`, `PotionItemEffect.dat` `1168B`, `WeaponItem.dat` `844B`).
//!
//! All MSVC x64 field offsets are verified 1:1 against `ZoneServer_Regular_1_0_x64 (Default).exe.h`.

#![allow(non_snake_case, non_camel_case_types)]

use crate::tables::GameDataTables;
use crate::_base_fld;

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

/// Native: `struct _cont_param_list` (`sizeof == 36`, `.h:17381-17388`).
#[derive(Debug, Clone, Copy, PartialEq, Default)]
pub struct _cont_param_list {
    pub m_nContParamCode: i32,
    pub m_nContParamIndex: i32,
    pub m_fContValue: [f32; 7],
}

impl _cont_param_list {
    pub const SIZE: usize = 36;

    pub fn from_bytes_at(row: &[u8], off: usize) -> Self {
        let mut vals = [0.0f32; 7];
        for (i, v) in vals.iter_mut().enumerate() {
            *v = f32_at(row, off + 8 + i * 4);
        }
        Self {
            m_nContParamCode: i32_at(row, off),
            m_nContParamIndex: i32_at(row, off + 4),
            m_fContValue: vals,
        }
    }
}

/// Decoded combat & `SFCont` summary of native `struct _skill_fld` (`1168B`, `.h:17389-17442`).
/// Shared across `Skill.dat`, `ClassSkill.dat`, `BulletItemEffect.dat`, and `PotionItemEffect.dat`.
#[derive(Debug, Clone, PartialEq)]
pub struct SkillEffectSummary {
    pub m_dwIndex: u32,
    pub m_strCode: String,
    pub m_nClass: i32,
    pub m_nMastIndex: i32,
    pub m_nLv: i32,
    pub m_bEnable: bool,
    pub m_nNeedHP: i32,
    pub m_nNeedFP: i32,
    pub m_nNeedSP: i32,
    pub m_fActDelay: f32,
    pub m_nAttackable: i32,
    pub m_nAttType: [i32; 7],
    pub m_nAttConstant: [i32; 7],
    pub m_fAttFormulaConstant: f32,
    pub m_nAttNeedBt: i32,
    pub m_nBonusDistance: i32,
    pub m_nTempEffectType: i32,
    pub m_nTempParamCode: i32,
    pub m_fTempValue: [f32; 7],
    pub m_nContEffectType: i32,
    pub m_ContParamList: [_cont_param_list; 5],
    pub m_nContEffectSec: [i32; 7],
    pub m_nEffectClass: i32,
    /// `m_strFixWeapon[12] == '1'` (@544): the skill needs a cloak in equipment slot 7.
    pub m_bNeedCloak: bool,
}

impl SkillEffectSummary {
    pub const RECORD_SIZE: usize = 1168;

    pub fn decode_row(row: &[u8]) -> Option<Self> {
        if row.len() < Self::RECORD_SIZE {
            return None;
        }
        let base = _base_fld::from_row_prefix(row)?;
        let mut att_type = [0i32; 7];
        let mut att_const = [0i32; 7];
        let mut temp_val = [0.0f32; 7];
        let mut cont_sec = [0i32; 7];
        for i in 0..7 {
            att_type[i] = i32_at(row, 752 + i * 4);
            att_const[i] = i32_at(row, 780 + i * 4);
            temp_val[i] = f32_at(row, 892 + i * 4);
            cont_sec[i] = i32_at(row, 1116 + i * 4);
        }
        let mut cont_params = [_cont_param_list::default(); 5];
        for (i, cp) in cont_params.iter_mut().enumerate() {
            *cp = _cont_param_list::from_bytes_at(row, 936 + i * _cont_param_list::SIZE);
        }
        Some(Self {
            m_dwIndex: base.m_dwIndex,
            m_strCode: base.m_strCode,
            m_nClass: i32_at(row, 68),
            m_nMastIndex: i32_at(row, 76),
            m_nLv: i32_at(row, 336),
            m_bEnable: i32_at(row, 344) != 0,
            m_nNeedHP: i32_at(row, 620),
            m_nNeedFP: i32_at(row, 624),
            m_nNeedSP: i32_at(row, 628),
            m_fActDelay: f32_at(row, 668),
            m_nAttackable: i32_at(row, 748),
            m_nAttType: att_type,
            m_nAttConstant: att_const,
            m_fAttFormulaConstant: f32_at(row, 808),
            m_nAttNeedBt: i32_at(row, 812),
            m_nBonusDistance: i32_at(row, 816),
            m_nTempEffectType: i32_at(row, 884),
            m_nTempParamCode: i32_at(row, 888),
            m_fTempValue: temp_val,
            m_nContEffectType: i32_at(row, 920),
            m_ContParamList: cont_params,
            m_nContEffectSec: cont_sec,
            m_nEffectClass: i32_at(row, 1164),
            m_bNeedCloak: row[544 + 12] == b'1',
        })
    }

    #[inline]
    pub fn duration_sec_for_lv(&self, lv_1_to_7: u8) -> u16 {
        let idx = usize::from(lv_1_to_7.clamp(1, 7) - 1);
        self.m_nContEffectSec[idx].clamp(0, u16::MAX as i32) as u16
    }
}

/// Decoded combat & `SFCont` summary of native `struct _force_fld` (`1088B`, `.h:17443-17488`).
#[derive(Debug, Clone, PartialEq)]
pub struct ForceEffectSummary {
    pub m_dwIndex: u32,
    pub m_strCode: String,
    pub m_nClass: i32,
    pub m_nMastIndex: i32,
    pub m_nLv: i32,
    pub m_bEnable: bool,
    pub m_nNeedHP: i32,
    pub m_nNeedFP: i32,
    pub m_nNeedSP: i32,
    pub m_fActDelay: f32,
    pub m_bAttackable: bool,
    pub m_nProperty: i32,
    pub m_nEffectGroup: i32,
    pub m_fAttFormulaConstant: f32,
    pub m_nActDistance: i32,
    pub m_nTempEffectType: i32,
    pub m_nTempParamCode: i32,
    pub m_fTempValue: [f32; 7],
    pub m_nContEffectType: i32,
    pub m_ContParamList: [_cont_param_list; 5],
    pub m_nContEffectSec: [i32; 7],
    pub m_nEffectClass: i32,
}

impl ForceEffectSummary {
    pub const RECORD_SIZE: usize = 1088;

    pub fn decode_row(row: &[u8]) -> Option<Self> {
        if row.len() < Self::RECORD_SIZE {
            return None;
        }
        let base = _base_fld::from_row_prefix(row)?;
        let mut temp_val = [0.0f32; 7];
        let mut cont_sec = [0i32; 7];
        for i in 0..7 {
            temp_val[i] = f32_at(row, 840 + i * 4);
            cont_sec[i] = i32_at(row, 1056 + i * 4);
        }
        let mut cont_params = [_cont_param_list::default(); 5];
        for (i, cp) in cont_params.iter_mut().enumerate() {
            *cp = _cont_param_list::from_bytes_at(row, 876 + i * _cont_param_list::SIZE);
        }
        Some(Self {
            m_dwIndex: base.m_dwIndex,
            m_strCode: base.m_strCode,
            m_nClass: i32_at(row, 68),
            m_nMastIndex: i32_at(row, 76),
            m_nLv: i32_at(row, 336),
            m_bEnable: i32_at(row, 344) != 0,
            m_nNeedHP: i32_at(row, 620),
            m_nNeedFP: i32_at(row, 624),
            m_nNeedSP: i32_at(row, 628),
            m_fActDelay: f32_at(row, 668),
            m_bAttackable: i32_at(row, 748) != 0,
            m_nProperty: i32_at(row, 752),
            m_nEffectGroup: i32_at(row, 756),
            m_fAttFormulaConstant: f32_at(row, 760),
            m_nActDistance: i32_at(row, 764),
            m_nTempEffectType: i32_at(row, 832),
            m_nTempParamCode: i32_at(row, 836),
            m_fTempValue: temp_val,
            m_nContEffectType: i32_at(row, 868),
            m_ContParamList: cont_params,
            m_nContEffectSec: cont_sec,
            m_nEffectClass: i32_at(row, 1084),
        })
    }

    #[inline]
    pub fn duration_sec_for_lv(&self, lv_1_to_7: u8) -> u16 {
        let idx = usize::from(lv_1_to_7.clamp(1, 7) - 1);
        self.m_nContEffectSec[idx].clamp(0, u16::MAX as i32) as u16
    }
}

/// Decoded combat stats of native `struct _WeaponItem_fld` (`844B`, `.h:35546-35624`).
#[derive(Debug, Clone, PartialEq)]
pub struct WeaponCombatSummary {
    pub m_dwIndex: u32,
    pub m_strCode: String,
    pub m_nType: i32,
    pub m_nSubType: i32,
    pub m_nProperty: i32,
    pub m_fFireTol: f32,
    pub m_fWaterTol: f32,
    pub m_fSoilTol: f32,
    pub m_fWindTol: f32,
    pub m_fAttGap: f32,
    pub m_fGADst: f32,
    pub m_nGASpd: i32,
    pub m_fGAMinAF: f32,
    pub m_fGAMaxAF: f32,
    pub m_nMADst: i32,
    pub m_nMASpd: i32,
    pub m_fMAMinAF: f32,
    pub m_fMAMaxAF: f32,
}

impl WeaponCombatSummary {
    pub const RECORD_SIZE: usize = 844;

    pub fn decode_row(row: &[u8]) -> Option<Self> {
        if row.len() < Self::RECORD_SIZE {
            return None;
        }
        let base = _base_fld::from_row_prefix(row)?;
        Some(Self {
            m_dwIndex: base.m_dwIndex,
            m_strCode: base.m_strCode,
            m_nType: i32_at(row, 420),
            m_nSubType: i32_at(row, 424),
            m_nProperty: i32_at(row, 636),
            m_fFireTol: f32_at(row, 640),
            m_fWaterTol: f32_at(row, 644),
            m_fSoilTol: f32_at(row, 648),
            m_fWindTol: f32_at(row, 652),
            m_fAttGap: f32_at(row, 656),
            m_fGADst: f32_at(row, 664),
            m_nGASpd: i32_at(row, 668),
            m_fGAMinAF: f32_at(row, 676),
            m_fGAMaxAF: f32_at(row, 684),
            m_nMADst: i32_at(row, 688),
            m_nMASpd: i32_at(row, 692),
            m_fMAMinAF: f32_at(row, 700),
            m_fMAMaxAF: f32_at(row, 708),
        })
    }
}

impl GameDataTables {
    /// Decodes a row from `m_tblEffectData[effect_code]` (`0 = Skill.dat`, `2 = ClassSkill.dat`, `3 = BulletItemEffect.dat`).
    pub fn decode_skill_effect(&self, effect_code: u8, index: usize) -> Option<SkillEffectSummary> {
        let tbl = self.m_tblEffectData.get(usize::from(effect_code))?;
        let row = tbl.GetRecord(index)?;
        SkillEffectSummary::decode_row(row)
    }

    /// Decodes a row from `m_tblEffectData[1]` (`force.dat`).
    pub fn decode_force_effect(&self, index: usize) -> Option<ForceEffectSummary> {
        let tbl = self.m_tblEffectData.get(1)?;
        let row = tbl.GetRecord(index)?;
        ForceEffectSummary::decode_row(row)
    }

    /// Decodes a row from `m_tblPotionEffectData` (`PotionItemEffect.dat`, `1168B`).
    pub fn decode_potion_effect(&self, index: usize) -> Option<SkillEffectSummary> {
        let row = self.m_tblPotionEffectData.GetRecord(index)?;
        SkillEffectSummary::decode_row(row)
    }

    /// Decodes a weapon row from `m_tblItemData[6]` (`WeaponItem.dat`, `844B`).
    pub fn decode_weapon_combat(&self, index: usize) -> Option<WeaponCombatSummary> {
        let tbl = self.m_tblItemData.get(6)?;
        let row = tbl.GetRecord(index)?;
        WeaponCombatSummary::decode_row(row)
    }

    /// Resolves a `ForceItem.dat` (`m_tblItemData[15]`, `_ForceItem_fld`, `452B`) record index
    /// to its corresponding `force.dat` (`m_tblEffectData[1]`) effect index via
    /// `_ForceItem_fld::m_strForce_Codekey` (offset `304..368`, `.exe.h:90272-90295`,
    /// native `CPlayer::SetStaticMember` @ `.exe.c:61467-61489`).
    pub fn resolve_force_effect_index_from_item(&self, force_item_index: u16) -> Option<u16> {
        let force_item_tbl = self.m_tblItemData.get(15)?;
        let row = force_item_tbl.GetRecord(usize::from(force_item_index))?;
        if row.len() < 368 {
            return None;
        }
        let slice = &row[304..368];
        let end = slice.iter().position(|&b| b == 0).unwrap_or(64);
        let code = String::from_utf8_lossy(&slice[..end]).trim().to_string();
        if code.is_empty() || code == "0" {
            return None;
        }
        let force_tbl = self.m_tblEffectData.get(1)?;
        let (idx, _) = force_tbl.GetRecordByCode(&code)?;
        u16::try_from(idx).ok()
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn m5_skill_force_weapon_decoders_read_exact_native_offsets() {
        let mut srow = vec![0u8; SkillEffectSummary::RECORD_SIZE];
        srow[0..4].copy_from_slice(&7u32.to_le_bytes());
        srow[4..10].copy_from_slice(b"sk_tst");
        srow[344..348].copy_from_slice(&1i32.to_le_bytes()); // m_bEnable
        srow[624..628].copy_from_slice(&45i32.to_le_bytes()); // m_nNeedFP
        srow[628..632].copy_from_slice(&60i32.to_le_bytes()); // m_nNeedSP
        srow[668..672].copy_from_slice(&3.5f32.to_le_bytes()); // m_fActDelay
        srow[748..752].copy_from_slice(&1i32.to_le_bytes()); // m_nAttackable
        srow[808..812].copy_from_slice(&1.45f32.to_le_bytes()); // m_fAttFormulaConstant
        srow[920..924].copy_from_slice(&1i32.to_le_bytes()); // m_nContEffectType
        srow[936..940].copy_from_slice(&2i32.to_le_bytes()); // cont[0].code
        srow[944..948].copy_from_slice(&0.25f32.to_le_bytes()); // cont[0].val[0]
        srow[1116..1120].copy_from_slice(&180i32.to_le_bytes()); // m_nContEffectSec[0]
        let sk = SkillEffectSummary::decode_row(&srow).expect("valid skill row");
        assert_eq!(sk.m_dwIndex, 7);
        assert_eq!(sk.m_strCode, "sk_tst");
        assert!(sk.m_bEnable);
        assert_eq!(sk.m_nNeedFP, 45);
        assert_eq!(sk.m_nNeedSP, 60);
        assert!((sk.m_fActDelay - 3.5).abs() < 1e-5);
        assert!((sk.m_fAttFormulaConstant - 1.45).abs() < 1e-5);
        assert_eq!(sk.m_ContParamList[0].m_nContParamCode, 2);
        assert!((sk.m_ContParamList[0].m_fContValue[0] - 0.25).abs() < 1e-5);
        assert_eq!(sk.duration_sec_for_lv(1), 180);

        let mut frow = vec![0u8; ForceEffectSummary::RECORD_SIZE];
        frow[0..4].copy_from_slice(&11u32.to_le_bytes());
        frow[4..10].copy_from_slice(b"fr_fir");
        frow[344..348].copy_from_slice(&1i32.to_le_bytes());
        frow[624..628].copy_from_slice(&90i32.to_le_bytes());
        frow[748..752].copy_from_slice(&1i32.to_le_bytes()); // m_bAttackable
        frow[752..756].copy_from_slice(&0i32.to_le_bytes()); // fire property
        frow[760..764].copy_from_slice(&1.8f32.to_le_bytes());
        frow[764..768].copy_from_slice(&200i32.to_le_bytes()); // m_nActDistance
        frow[1056..1060].copy_from_slice(&240i32.to_le_bytes());
        let fr = ForceEffectSummary::decode_row(&frow).expect("valid force row");
        assert_eq!(fr.m_dwIndex, 11);
        assert_eq!(fr.m_nNeedFP, 90);
        assert!(fr.m_bAttackable);
        assert_eq!(fr.m_nActDistance, 200);
        assert_eq!(fr.duration_sec_for_lv(1), 240);

        let mut wrow = vec![0u8; WeaponCombatSummary::RECORD_SIZE];
        wrow[0..4].copy_from_slice(&3u32.to_le_bytes());
        wrow[4..10].copy_from_slice(b"iwsw01");
        wrow[664..668].copy_from_slice(&40.0f32.to_le_bytes()); // m_fGADst
        wrow[676..680].copy_from_slice(&200.0f32.to_le_bytes()); // m_fGAMinAF
        wrow[684..688].copy_from_slice(&450.0f32.to_le_bytes()); // m_fGAMaxAF
        let wp = WeaponCombatSummary::decode_row(&wrow).expect("valid weapon row");
        assert_eq!(wp.m_dwIndex, 3);
        assert!((wp.m_fGADst - 40.0).abs() < 1e-5);
        assert!((wp.m_fGAMinAF - 200.0).abs() < 1e-5);
        assert!((wp.m_fGAMaxAF - 450.0).abs() < 1e-5);
    }
}
