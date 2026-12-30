//! Mastery (PT) levels, their limits per class and level, and the maximum HP, FP and SP.
//!
//! Native provenance (`ZoneServer_Regular_1_0_x64 (Default).exe.c`):
//! - `CalcMastery` (`.c:46873`), `GetStaffMastery` (`.c:46995`), `GetSFLevel` (`.c:46966`)
//! - `_MASTERY_PARAM::Init` (`.c:67411`), `_STAT_DB_BASE::GetStatIndex` (`.c:69520`)
//! - mastery limit files (`.c:61730-62100`), `CPlayer::_check_mastery_cum_lim` (`.c:61074`)
//! - `CPlayer::_CalcMaxHP` / `_CalcMaxFP` / `_CalcMaxSP` (`.c:57578-57720`)

#![allow(non_snake_case)]

use zs_data::GameDataTables;

use crate::combat::GetSFLevel;
use crate::CPlayer;

/// Native mastery classes (`byMasteryClass`).
pub const MASTERY_WEAPON: u8 = 0;
pub const MASTERY_DEFENCE: u8 = 1;
pub const MASTERY_SHIELD: u8 = 2;
pub const MASTERY_SKILL: u8 = 3;
pub const MASTERY_FORCE: u8 = 4;
pub const MASTERY_MAKE: u8 = 5;
pub const MASTERY_SPECIAL: u8 = 6;

/// Offsets of the mastery classes in the 80 counters of `_STAT_DB_BASE`.
pub const STAT_SKILL: usize = 4;
pub const STAT_FORCE: usize = 52;
pub const STAT_MAKE: usize = 76;
pub const STAT_SPECIAL: usize = 79;
const SKILL_NUM: usize = 48;

/// Native: `0xEE6B2800`: a counter above this is never raised again (`.c:55960`).
pub const STAT_CUM_MAX: u32 = 4_000_000_000;

/// Native: `_STAT_DB_BASE::GetStatIndex` (`.c:69520`), with the range check in front of it.
pub fn stat_index(mastery_class: u8, index: usize) -> Option<usize> {
    match mastery_class {
        MASTERY_WEAPON if index < 2 => Some(index),
        MASTERY_DEFENCE if index == 0 => Some(2),
        MASTERY_SHIELD if index == 0 => Some(3),
        MASTERY_SKILL if index < SKILL_NUM => Some(STAT_SKILL + index),
        MASTERY_FORCE if index < 24 => Some(STAT_FORCE + index),
        MASTERY_MAKE if index < 3 => Some(STAT_MAKE + index),
        MASTERY_SPECIAL if index == 0 => Some(STAT_SPECIAL),
        _ => None,
    }
}

/// Native: `CalcMastery` (`.c:46873`).
pub fn calc_mastery(mastery_class: u8, index: usize, cum: u32, race: u8) -> u8 {
    let raw = f64::from(cum);
    let c = raw + 1.0;
    let by_thousand = |c: f64| (c / 1000.0 + c.sqrt()).sqrt();
    let level = match mastery_class {
        MASTERY_WEAPON | MASTERY_DEFENCE => by_thousand(c),
        MASTERY_SHIELD => (c / 100.0 + c.sqrt()).sqrt(),
        MASTERY_SKILL => (c * 10.0).sqrt().sqrt(),
        MASTERY_FORCE => (c * 14.0).sqrt().sqrt(),
        MASTERY_MAKE if index < 2 => (raw / 1.1 * 3.0 + 1.0).sqrt(),
        MASTERY_MAKE => (raw / 10.0 * 3.0 + 1.0).sqrt(),
        _ if race > 1 => by_thousand(c),
        _ => (raw / 15_000.0).sqrt() + 1.0,
    };
    (level as i32).clamp(1, 99) as u8
}

/// The counter value at which a mastery reaches `level` (`.c:61800-62100`).
fn cum_at_mastery(mastery_class: u8, index: usize, level: i32, race: u8) -> u32 {
    let m = f64::from(level);
    let quadratic = |scale: f64| {
        let root = ((scale * scale + 4.0 * m * m * scale).sqrt() - scale) / 2.0;
        root * root
    };
    let cum = match mastery_class {
        MASTERY_WEAPON | MASTERY_DEFENCE => quadratic(1000.0),
        MASTERY_SHIELD => quadratic(100.0),
        MASTERY_SKILL => (m.powi(4) / 10.0).ceil() - 1.0 + 0.01,
        MASTERY_FORCE => (m.powi(4) / 14.0).ceil() - 1.0 + 0.01,
        MASTERY_MAKE if index < 2 => (m * m - 1.0) / 3.0 * 1.1 + 0.9,
        MASTERY_MAKE => (m * m - 1.0) / 3.0 * 10.0 + 0.9,
        _ if race > 1 => quadratic(1000.0),
        _ => (m - 1.0) * (m - 1.0) * 15_000.0,
    };
    cum as i32 as u32
}

/// `_MASTERY_PARAM`: all mastery levels of a player.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct MasteryParam {
    pub m_mtyWp: [u8; 2],
    pub m_mtySuffer: u8,
    pub m_mtyShield: u8,
    pub m_mtySkill: [u8; 8],
    pub m_mtyForce: [u8; 24],
    pub m_mtyMakeItem: [u8; 3],
    pub m_mtySpecial: u8,
    pub m_mtyStaff: u8,
    pub m_lvSkill: [u8; SKILL_NUM],
    skill_cum: [u32; 8],
}

impl MasteryParam {
    /// Whether any level (not only a hidden counter) is different.
    pub fn levels_differ(&self, other: &Self) -> bool {
        Self { skill_cum: other.skill_cum, ..self.clone() } != *other
    }
}

impl Default for MasteryParam {
    fn default() -> Self {
        Self::from_cum(&[0; 80], 0, None)
    }
}

impl MasteryParam {
    /// Native: `_MASTERY_PARAM::Init` (`.c:67411`).
    pub fn from_cum(cum: &[u32; 80], race: u8, tables: Option<&GameDataTables>) -> Self {
        let mut skill_cum = [0u32; 8];
        for i in 0..SKILL_NUM {
            let mast = tables
                .and_then(|t| t.sf_use_row(0, i as u16))
                .and_then(|r| usize::try_from(r.m_nMastIndex).ok());
            if let Some(sum) = mast.and_then(|m| skill_cum.get_mut(m)) {
                *sum = sum.saturating_add(cum[STAT_SKILL + i]);
            }
        }
        let mut staff = 1.0f64;
        for (i, weight) in [1.125, 2.25, 3.375, 4.5].into_iter().enumerate() {
            let sum: f64 = (i..24).step_by(4).map(|k| f64::from(cum[STAT_FORCE + k])).sum();
            staff += sum * weight;
        }
        let of = |class: u8, i: usize, c: u32| calc_mastery(class, i, c, race);
        Self {
            m_mtyWp: [of(MASTERY_WEAPON, 0, cum[0]), of(MASTERY_WEAPON, 1, cum[1])],
            m_mtySuffer: of(MASTERY_DEFENCE, 0, cum[2]),
            m_mtyShield: of(MASTERY_SHIELD, 0, cum[3]),
            m_mtySkill: skill_cum.map(|c| of(MASTERY_SKILL, 0, c)),
            m_mtyForce: std::array::from_fn(|i| of(MASTERY_FORCE, i, cum[STAT_FORCE + i])),
            m_mtyMakeItem: std::array::from_fn(|i| of(MASTERY_MAKE, i, cum[STAT_MAKE + i])),
            m_mtySpecial: of(MASTERY_SPECIAL, 0, cum[STAT_SPECIAL]),
            m_mtyStaff: ((staff / 1000.0 + staff.sqrt()).sqrt() as i32).clamp(1, 99) as u8,
            m_lvSkill: std::array::from_fn(|i| GetSFLevel(0, cum[STAT_SKILL + i])),
            skill_cum,
        }
    }

    /// Native: `_MASTERY_PARAM::GetMasteryPerMast`.
    pub fn level(&self, mastery_class: u8, index: usize) -> u8 {
        match mastery_class {
            MASTERY_WEAPON => self.m_mtyWp.get(index).copied(),
            MASTERY_DEFENCE => Some(self.m_mtySuffer),
            MASTERY_SHIELD => Some(self.m_mtyShield),
            MASTERY_SKILL => self.m_mtySkill.get(index).copied(),
            MASTERY_FORCE => self.m_mtyForce.get(index).copied(),
            MASTERY_MAKE => self.m_mtyMakeItem.get(index).copied(),
            MASTERY_SPECIAL => Some(self.m_mtySpecial),
            _ => None,
        }
        .unwrap_or(1)
    }

    /// Native: `GetAveForceMasteryPerClass` (`.c:69953`).
    fn force_average(&self, class: usize) -> f32 {
        let sum: u32 = self.m_mtyForce[class * 4..class * 4 + 4]
            .iter()
            .map(|m| u32::from(*m))
            .sum();
        sum as f32 / 4.0
    }

    /// Native: `GetAveSkillMasteryPerClass` (`.c:69974`).
    fn skill_average(&self, class: usize) -> f32 {
        let range = if class == 0 { 0..4 } else { 4..7 };
        let count = range.len() as f32;
        let sum: u32 = self.m_mtySkill[range].iter().map(|m| u32::from(*m)).sum();
        sum as f32 / count
    }
}

/// Native: `GetMasteryCumAfterAttack` (`.c:60369`).
pub fn mastery_cum_after_attack(my_level: i32, dst_level: i32) -> i32 {
    let most = (dst_level as f32 / 10.0).ceil() as i32;
    (dst_level - my_level).clamp(1, 5).min(most)
}

/// Native: `CPlayer::IsPassMasteryLimitLvDiff` (`.c:70014`).
pub fn passes_mastery_level_gap(my_level: i32, dst_level: i32) -> bool {
    (-10..=3).contains(&(my_level - dst_level))
}

impl CPlayer {
    /// `(current, base)` class types when the player was promoted, `(current, None)` before.
    /// The mastery part of `CUserDB::FirstSettingData` (`.c:128742-128784`): every bonus replaces
    /// the counter, and a skill mastery is shared by its skills, rounded up.
    pub(crate) fn first_masteries(&mut self, tables: &GameDataTables) {
        let Some(row) = tables.class_row(self.m_wClassRecordIndex) else { return };
        let b = &row.m_nBnsMastery;
        let mut set = |stat: usize, amount: i32| {
            if amount > 0 {
                self.m_StatCum[stat] = amount as u32;
            }
        };
        for (stat, amount) in [(0, b[0]), (1, b[1]), (STAT_SPECIAL, b[2]), (2, b[3]), (3, b[4])] {
            set(stat, amount);
        }
        for i in 0..3 {
            set(STAT_MAKE + i, b[5 + i]);
        }
        for mastery in 0..8usize {
            let skills: Vec<usize> = (0..SKILL_NUM as u16)
                .filter(|&i| {
                    tables.sf_use_row(0, i).is_some_and(|r| r.m_nMastIndex == mastery as i32)
                })
                .map(usize::from)
                .collect();
            let bonus = b[8 + mastery].max(0) as u32;
            if !skills.is_empty() {
                let share = bonus.div_ceil(skills.len() as u32) as i32;
                skills.iter().for_each(|s| set(STAT_SKILL + s, share));
            }
        }
        for i in 0..24 {
            set(STAT_FORCE + i, b[16 + i]);
        }
    }

    pub(crate) fn class_types(&self, tables: &GameDataTables) -> Option<(i32, Option<i32>)> {
        let current = tables.class_row(self.m_wClassRecordIndex)?.m_nClass;
        let base = match self.m_wClassHistory[0] {
            u16::MAX => None,
            index => Some(tables.class_row(index)?.m_nClass),
        };
        Some((current, base))
    }

    /// Native: `CPlayer::_check_mastery_lim` (`.c:61236`).
    pub fn mastery_limit(
        &self,
        tables: Option<&GameDataTables>,
        mastery_class: u8,
        index: usize,
    ) -> Option<i32> {
        let tables = tables?;
        let (current, base) = self.class_types(tables)?;
        let read = |class_type: i32| -> i32 {
            let Some(lim) = tables.mastery_limit(class_type, self.m_byLevel) else {
                return 0;
            };
            let found = match mastery_class {
                MASTERY_WEAPON => lim.m_nMMastery.get(index),
                MASTERY_DEFENCE => Some(&lim.m_nDefMastery),
                MASTERY_SHIELD => Some(&lim.m_nPryMastery),
                MASTERY_SKILL => lim.m_nSkillMastery.get(index),
                MASTERY_FORCE => lim.m_nForceMastery.get(index),
                MASTERY_MAKE => lim.m_nMakeMastery.get(index),
                _ => Some(&lim.m_nSMastery),
            };
            found.copied().unwrap_or(0)
        };
        Some(match base {
            // Staying in the starting class type raises each limit by a tenth (`.c:61760`).
            Some(b) if b == current => ((read(current) as f32 * 1.1) as i32).min(99),
            Some(b) => read(current).max(read(b)),
            None => read(current),
        })
    }

    /// How much one counter may still grow. Native: `_check_mastery_cum_lim` (`.c:61074`) less
    /// `GetCumPerMast`; all skills of one mastery share a limit.
    pub fn mastery_room(
        &self,
        tables: Option<&GameDataTables>,
        mastery_class: u8,
        index: usize,
    ) -> u32 {
        let Some(limit) = self.mastery_limit(tables, mastery_class, index) else {
            return u32::MAX;
        };
        let used = if mastery_class == MASTERY_SKILL {
            self.m_pmMst.skill_cum.get(index).copied().unwrap_or(0)
        } else {
            stat_index(mastery_class, index).map_or(0, |i| self.m_StatCum[i])
        };
        cum_at_mastery(mastery_class, index, limit, self.race_index()).saturating_sub(used)
    }

    /// The mastery that an item asks for, capped by the class limit (`.c:61401`, `.c:69516`).
    pub fn equip_mastery(&self, code: i32) -> i32 {
        let m = &self.m_pmMst;
        i32::from(match code {
            0 => m.m_mtyWp[0].min(self.m_byEquipMasteryLim[0]),
            1 => m.m_mtyWp[1].min(self.m_byEquipMasteryLim[1]),
            2 => m.m_mtySpecial.min(self.m_byEquipMasteryLim[2]),
            3 => m.m_mtyStaff,
            4 => m.m_mtyShield.min(self.m_byEquipMasteryLim[3]),
            5 => m.m_mtySuffer.min(self.m_byEquipMasteryLim[4]),
            _ => 0,
        })
    }

    /// Rebuilds `m_pmMst` from the counters.
    pub fn refresh_mastery(&mut self, tables: Option<&GameDataTables>) {
        self.m_pmMst = MasteryParam::from_cum(&self.m_StatCum, self.race_index(), tables);
        let lim = |class: u8, i: usize| {
            self.mastery_limit(tables, class, i)
                .map_or(99, |v| v.clamp(0, 99) as u8)
        };
        self.m_byEquipMasteryLim = [
            lim(MASTERY_WEAPON, 0),
            lim(MASTERY_WEAPON, 1),
            lim(MASTERY_SPECIAL, 0),
            lim(MASTERY_SHIELD, 0),
            lim(MASTERY_DEFENCE, 0),
        ];
    }

    /// Native: `CPlayer::CalcAddPointByClass` (`.c:60795`): HP, FP and SP points of the current
    /// class and of every class before it.
    pub fn class_add_points(&self, tables: Option<&GameDataTables>) -> [i32; 3] {
        let mut sum = [0; 3];
        let history = self.m_wClassHistory.iter().copied().filter(|i| *i != u16::MAX);
        for index in history.chain([self.m_wClassRecordIndex]) {
            if let Some(row) = tables.and_then(|t| t.class_row(index)) {
                for (dst, add) in sum.iter_mut().zip(row.m_nBnsForHFSP) {
                    *dst += add;
                }
            }
        }
        sum
    }

    /// Maximum HP, FP and SP before the `EFF_RATE` 9-11 bonuses (`.c:57578`, `.c:57602`,
    /// `.c:57696`).
    pub fn calc_base_max_vitals(&self, tables: Option<&GameDataTables>) -> [u32; 3] {
        let lv = f32::from(self.m_byLevel.max(1));
        let add = self.class_add_points(tables).map(|v| v as f32);
        let m = &self.m_pmMst;

        let hp = (lv * lv * (f32::from(m.m_mtySuffer) + add[0])).sqrt() * 20.0 + 80.0;

        let weights: &[(usize, f32)] = match self.race_index() {
            0 => &[(1, 0.4), (2, 0.075), (3, 0.1125), (4, 0.1125), (5, 0.075)],
            1 => &[(0, 0.4), (2, 0.075), (3, 0.1125), (4, 0.1125), (5, 0.075)],
            _ => &[],
        };
        let force: f32 = weights.iter().map(|&(c, w)| m.force_average(c) * w).sum();
        let skill = m.skill_average(0) + m.skill_average(1);
        let skill = skill * if self.race_index() == 2 { 0.5 } else { 0.1125 };
        let fp_mastery = force + skill + add[1];
        let fp = (lv * fp_mastery * fp_mastery).sqrt() * 5.0 + 40.0;

        let sp_mastery =
            f32::from(m.m_mtyWp[0]) * 0.2 + f32::from(m.m_mtyWp[1]) * 0.8 + add[2];
        let sp = (lv * sp_mastery * sp_mastery).sqrt() * 2.5 + 160.0;
        [hp as u32, fp as u32, sp as u32]
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn counters_turn_into_mastery_like_native() {
        assert_eq!(calc_mastery(MASTERY_WEAPON, 0, 0, 0), 1);
        // sqrt(10000/1000 + 100) = 10.48
        assert_eq!(calc_mastery(MASTERY_WEAPON, 0, 9_999, 0), 10);
        assert_eq!(calc_mastery(MASTERY_SPECIAL, 0, 98 * 98 * 15_000, 0), 99);
        assert_eq!(calc_mastery(MASTERY_SPECIAL, 0, 9_999, 2), 10);
        assert_eq!(calc_mastery(MASTERY_FORCE, 0, u32::MAX, 0), 99);
    }

    #[test]
    fn limit_counter_reaches_exactly_the_limit_mastery() {
        for class in [MASTERY_WEAPON, MASTERY_SHIELD, MASTERY_SKILL, MASTERY_FORCE] {
            for level in [2, 10, 37, 60, 99] {
                let cum = cum_at_mastery(class, 0, level, 0);
                let got = i32::from(calc_mastery(class, 0, cum + 1, 0));
                assert_eq!(got, level, "class {class} level {level}");
            }
        }
    }

    #[test]
    fn attack_mastery_gain_follows_the_level_gap() {
        assert_eq!(mastery_cum_after_attack(30, 28), 1);
        assert_eq!(mastery_cum_after_attack(30, 34), 4);
        assert_eq!(mastery_cum_after_attack(1, 9), 1);
        assert!(passes_mastery_level_gap(33, 30));
        assert!(!passes_mastery_level_gap(34, 30));
        assert!(!passes_mastery_level_gap(30, 41));
    }

    #[test]
    fn stat_indexes_cover_all_eighty_counters() {
        let sizes = [(0, 2), (1, 1), (2, 1), (3, 48), (4, 24), (5, 3), (6, 1)];
        let all: Vec<usize> = sizes
            .iter()
            .flat_map(|&(c, n)| (0..n).filter_map(move |i| stat_index(c, i)))
            .collect();
        assert_eq!(all, (0..80).collect::<Vec<_>>());
        assert_eq!(stat_index(MASTERY_FORCE, 24), None);
    }
}
