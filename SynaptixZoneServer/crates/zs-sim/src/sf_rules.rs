//! Who may use a skill or force.
//!
//! Native provenance (`ZoneServer_Regular_1_0_x64 (Default).exe.c`):
//! - `CPlayer::IsSFUsableSFMastery` (`.c:83121`), `IsSFUseableRace` (`.c:83180`)
//! - `CPlayer::IsSFUsableGauge` (`.c:83208`), `IsSFActableByClass` (`.c:83533`),
//!   `check_sf_class` (`.c:83688`)
//! - `CPlayerDB::IsActableClassSkill` (`.c:122698`)
//!
//! No row of the 4.15 `Skill.dat`, `Force.dat` or `ClassSkill.dat` asks for a consumable item, so
//! `GetUseConsumeItem` (errors -61 and 32) is not ported.

#![allow(non_snake_case)]

use zs_data::native_rows::SfUseRow;
use zs_data::GameDataTables;

use crate::effect_param::rate;
use crate::mastery::{MASTERY_FORCE, MASTERY_SKILL};
use crate::CPlayer;

pub const EFFECT_SKILL: u8 = 0;
pub const EFFECT_FORCE: u8 = 1;
pub const EFFECT_CLASS_SKILL: u8 = 2;
/// Skills of bullets (`BulletItemEffect.dat`).
pub const EFFECT_BULLET: u8 = 3;

/// Mastery that each lower tier needs before the next tier opens (`.c:31371`).
const TIER_MASTERY: [u8; 4] = [30, 50, 90, 100];
/// The same for characters that were specialists from the start.
const TIER_MASTERY_SPECIALIST: [u8; 4] = [50, 100, 100, 100];

/// Native: `check_sf_class`. Class types: 0 warrior, 1 ranger, 2 spiritualist, 3 specialist.
fn check_sf_class(class_type: i32, effect_code: u8, row: &SfUseRow) -> bool {
    let (force, skill) = (effect_code == EFFECT_FORCE, effect_code == EFFECT_SKILL);
    match class_type {
        0 => !(row.m_nLv > 0 && (force || (skill && row.m_nClass == 1))),
        1 => !(row.m_nLv > 0 && (force || (skill && row.m_nClass == 0))),
        2 => !(skill && row.m_nLv > 0),
        3 => !((force && row.m_nLv > 0) || (skill && row.m_nLv > 1)),
        _ => false,
    }
}

impl CPlayer {
    /// The current class, then the earlier ones (`m_ppHistoryEffect`, `.c:121791`).
    pub(crate) fn class_chain(&self) -> impl Iterator<Item = u16> + '_ {
        std::iter::once(self.m_wClassRecordIndex)
            .chain(self.m_wClassHistory.iter().copied().take_while(|i| *i != u16::MAX))
    }

    /// The tiers of a mastery open one after the other.
    pub fn sf_mastery_ok(&self, tables: &GameDataTables, effect_code: u8, mast_index: i32) -> bool {
        let (class, count) = if effect_code == EFFECT_FORCE {
            (MASTERY_FORCE, 24)
        } else {
            (MASTERY_SKILL, 8)
        };
        let Some(index) = usize::try_from(mast_index).ok().filter(|i| *i < count) else {
            return false;
        };
        let need = match self.class_types(tables) {
            Some((3, Some(3))) => &TIER_MASTERY_SPECIALIST,
            _ => &TIER_MASTERY,
        };
        let tier = index % 4;
        (0..tier).all(|i| self.m_pmMst.level(class, index - tier + i) >= need[i])
    }

    pub fn sf_race_ok(&self, row: &SfUseRow) -> bool {
        row.m_strUsableRace.as_bytes().get(usize::from(self.m_byRaceCode)) == Some(&b'1')
    }

    pub fn sf_class_ok(&self, tables: &GameDataTables, effect_code: u8, row: &SfUseRow) -> bool {
        if effect_code == EFFECT_CLASS_SKILL {
            return true;
        }
        let Some((current, base)) = self.class_types(tables) else {
            return false;
        };
        if base.is_none() && current == 3 && effect_code == EFFECT_SKILL && row.m_nLv > 0 {
            return false;
        }
        check_sf_class(current, effect_code, row)
            || base.is_some_and(|b| b != current && check_sf_class(b, effect_code, row))
    }

    /// Grade of the class that teaches a class skill, if this character may use it.
    pub fn class_skill_grade(&self, tables: &GameDataTables, code: &str) -> Option<i32> {
        // `m_ppHistoryEffect[1]` is the starting class (`.c:121792`); it is empty before the first
        // promotion.
        let start = match self.m_wClassHistory[0] {
            u16::MAX => self.m_wClassRecordIndex,
            index => index,
        };
        let teacher = self
            .class_chain()
            .find(|&c| tables.class_skills(c).iter().any(|s| s.starts_with(code)))?;
        let (teacher, start) = (tables.class_row(teacher)?, tables.class_row(start)?);
        (teacher.m_nClass == start.m_nClass).then_some(teacher.m_nGrade)
    }

    /// HP, FP and SP that the effect costs, or `None` when the player has too little.
    pub fn sf_gauge(&self, row: &SfUseRow) -> Option<[u32; 3]> {
        let fp = (row.m_nNeedFP as f32 * self.m_EP.rate(rate::USE_FP)) as i32;
        let need = [row.m_nNeedHP, fp, row.m_nNeedSP].map(|v| v.max(0) as u32);
        let have = [self.m_dwHP, self.m_dwFP, self.m_dwSP];
        have.iter().zip(need).all(|(h, n)| *h >= n).then_some(need)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn class_types_are_kept_out_of_each_others_skills() {
        let row = |class: i32, lv: i32| SfUseRow {
            m_nClass: class,
            m_nLv: lv,
            ..SfUseRow::default()
        };
        // Basic tier effects are open to everybody.
        assert!((0..4).all(|c| check_sf_class(c, EFFECT_FORCE, &row(0, 0))));
        assert!(check_sf_class(0, EFFECT_SKILL, &row(0, 3)));
        assert!(!check_sf_class(0, EFFECT_SKILL, &row(1, 1)));
        assert!(!check_sf_class(0, EFFECT_FORCE, &row(0, 1)));
        assert!(check_sf_class(1, EFFECT_SKILL, &row(1, 3)));
        assert!(!check_sf_class(2, EFFECT_SKILL, &row(0, 1)));
        assert!(check_sf_class(2, EFFECT_FORCE, &row(0, 3)));
        assert!(check_sf_class(3, EFFECT_SKILL, &row(0, 1)));
        assert!(!check_sf_class(3, EFFECT_SKILL, &row(0, 2)));
        assert!(!check_sf_class(9, EFFECT_SKILL, &row(0, 0)));
    }
}
