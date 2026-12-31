//! `_effect_parameter`: every bonus a character has, in the four native lists.
//!
//! Native provenance (`ZoneServer_Regular_1_0_x64 (Default).exe.c`):
//! - `_effect_parameter::InitEffParam` (`.c:65449`), `InitEffHave` (`.c:68823`)
//! - `SetEff_Rate` / `SetEff_Plus` / `SetEff_State` (`.c:68855-68897`)
//! - `CPlayer::apply_normal_item_std_effect` (`.c:59746`)
//! - `CPlayer::apply_case_equip_upgrade_effect` (`.c:59915`)
//! - `CPlayer::SetHaveEffect`, `apply_have_item_std_effect` (`.c:52460`, `.c:52700`)
//! - `CPlayer::IsEffectableEquip` (`.c:54991`)
//!
//! Native adds and removes each bonus as items and buffs come and go. This server builds the lists
//! again from the equipment, the bag and the running effects, so the sums cannot drift.

#![allow(non_snake_case)]

use zs_data::m4_tables::UpgradeRecordSummary;
use zs_data::GameDataTables;

use crate::inventory::_STORAGE_LIST_db_con;
use crate::upgrade_and_loot::{GetItemUpgedLv, GetTalikFromSocket};
use crate::CPlayer;

/// Indexes of `m_fEff_Rate` that other modules read.
pub mod rate {
    /// Normal attack of near (`+0`) and far (`+1`) weapons.
    pub const GEN_ATTACK: usize = 0;
    /// Skill attack of near (`+0`) and far (`+1`) weapons.
    pub const SKILL_ATTACK: usize = 2;
    pub const FORCE_ATTACK: usize = 4;
    pub const DEFENCE: usize = 6;
    pub const USE_FP: usize = 7;
    pub const DEBUFF_TIME: usize = 8;
    pub const MAX_HP: usize = 9;
    pub const MAX_FP: usize = 10;
    pub const MAX_SP: usize = 11;
    /// What potions give back.
    pub const RECOVER_HP: usize = 18;
    pub const RECOVER_FP: usize = 19;
    pub const RECOVER_SP: usize = 20;
    pub const LAUNCHER_ATTACK: usize = 29;
    pub const WEAPON_ATTACK_POINT: usize = 32;
    pub const LOOT: usize = 36;
}

/// Indexes of `m_fEff_Plus`.
pub mod plus {
    pub const HIT: usize = 0;
    pub const AVOID: usize = 3;
    /// Normal attack range of near (`+0`) and far (`+1`) weapons.
    pub const GEN_RANGE: usize = 4;
    /// Added to a skill on top of [`GEN_RANGE`].
    pub const SKILL_RANGE: usize = 6;
    pub const FORCE_RANGE: usize = 8;
    pub const GEN_DELAY: usize = 9;
    pub const LAUNCHER_DELAY: usize = 11;
    pub const SKILL_DELAY: usize = 12;
    pub const FORCE_DELAY: usize = 13;
    pub const CRITICAL: usize = 14;
    pub const TOLERANCE: usize = 15;
    pub const SKILL_LEVEL: usize = 19;
    pub const MOVE_SPEED: usize = 20;
    pub const STEALTH: usize = 21;
    /// Sees hidden players.
    pub const DETECT: usize = 22;
    pub const DEBUFF_IMMUNE: usize = 23;
    pub const COUNTER: usize = 27;
    pub const IGNORE_SHIELD: usize = 28;
    pub const SHIELD_BLOCK: usize = 29;
    pub const SKILL_HIT: usize = 30;
    pub const FORCE_HIT: usize = 31;
    pub const MAX_DP: usize = 35;
    pub const LAUNCHER_RANGE: usize = 36;
    pub const CRITICAL_RESIST: usize = 37;
    /// Lowers the chance of the largest hit of an area animus.
    pub const ANIMUS_CRITICAL: usize = 39;
    /// Chance that helpful effects are not removed.
    pub const KEEP_EFFECTS: usize = 38;
    pub const ALL_HIT: usize = 40;
    pub const IGNORE_SHIELD_2: usize = 41;
}

/// Indexes of `m_bEff_State`.
pub mod state {
    pub const NO_SKILL: usize = 0;
    pub const NO_FORCE: usize = 1;
    pub const NO_HELPFUL_SKILL: usize = 2;
    pub const NO_HELPFUL_FORCE: usize = 3;
    pub const NO_HARMFUL_FORCE: usize = 4;
    pub const STEALTH: usize = 5;
    /// Cannot move at all (`.c:96115`).
    pub const NO_MOVE: usize = 6;
    /// Monsters walk instead of running (`CMonster::GetMoveSpeed`, `.c:144771`).
    pub const NO_RUN: usize = 7;
    pub const MISS_ALL: usize = 8;
    pub const ALWAYS_CRITICAL: usize = 9;
    pub const NO_RECOVER: usize = 10;
    pub const IGNORE_SHIELD: usize = 11;
    pub const IGNORE_DEFENCE: usize = 12;
    pub const STUN_ON_HIT: usize = 13;
    pub const COUNTER: usize = 14;
    pub const NO_RECOVER_HP: usize = 15;
    pub const NO_RECOVER_FP: usize = 16;
    pub const NO_RECOVER_SP: usize = 17;
    pub const TOLERANCE_POSITIVE: usize = 19;
    pub const STUN: usize = 20;
    pub const INVISIBLE: usize = 21;
    pub const FP_SHIELD: usize = 22;
    pub const TRANSPARENT: usize = 26;
    pub const SLEEP: usize = 28;
}

/// Indexes of `m_fEff_Have`.
pub mod have {
    /// Cheaper and better paid trade with NPC stores: both, only selling, only buying.
    pub const STORE_DISCOUNT: usize = 1;
    pub const SELL_BONUS: usize = 0xA;
    pub const BUY_DISCOUNT: usize = 0xB;
    pub const EQUIP_LEVEL: usize = 4;
    pub const EXP_1: usize = 2;
    pub const EXP_2: usize = 5;
    pub const MASTERY_1: usize = 6;
    pub const EXP_3: usize = 9;
    pub const REFLECT_ALL: usize = 42;
    pub const REFLECT: usize = 54;
    /// Reads the chat of the other races.
    pub const HEAR_ALL_RACES: usize = 3;
    /// Loot count: 73 to 75 are the premium charms.
    pub const LOOT: [usize; 4] = [8, 73, 74, 75];
    /// A wider level gap for parties.
    pub const PARTY_LEVEL: usize = 53;
    /// Only shown to others: bits 44 and 45 of the player state (`.c:60606`).
    pub const STATE_44: usize = 50;
    pub const STATE_45: usize = 58;
    pub const EXP_LEVEL_GAP: usize = 52;
    pub const EXP_4: usize = 71;
    pub const EXP_5: usize = 72;
    pub const DEBUFF_SHORTER: usize = 77;
    pub const WEAPON_TALIC: usize = 79;
    pub const ARMOUR_TALIC: usize = 80;
    pub const MASTERY_2: usize = 82;
}

pub const RATE_NUM: usize = 66;
pub const PLUS_NUM: usize = 42;
pub const STATE_NUM: usize = 29;
pub const HAVE_NUM: usize = 92;

/// One decoded entry of a running effect: native `_cont_param_list` at the level of the cast.
#[derive(Debug, Clone, Copy, PartialEq, Default)]
pub struct ContParam {
    /// `0` rate, `1` plus, `2` state.
    pub code: u8,
    pub index: u8,
    pub value: f32,
}

impl ContParam {
    fn new(p: &zs_data::m5_tables::_cont_param_list, level: usize) -> Option<Self> {
        Some(Self {
            code: u8::try_from(p.m_nContParamCode).ok().filter(|c| *c <= 2)?,
            index: u8::try_from(p.m_nContParamIndex).ok()?,
            value: Some(p.m_fContValue[level]).filter(|v| v.is_finite())?,
        })
    }
}

/// The parameters of a potion effect.
pub fn potion_params(tables: &GameDataTables, effect_index: u16) -> Vec<ContParam> {
    let list = tables.potion_params(effect_index).into_iter().flatten();
    list.take_while(|p| p.m_nContParamCode != -1).filter_map(|p| ContParam::new(&p, 0)).collect()
}

/// Reads the `_cont_param_list` of an effect at a level. The list ends at the first code of -1
/// (`CCharacter::_set_sf_cont`, `.c:163230`).
pub fn cont_params_at_level(
    tables: Option<&GameDataTables>,
    effect_code: u8,
    effect_index: u16,
    level: u8,
) -> Vec<ContParam> {
    let Some(list) = tables.and_then(|t| t.cont_param_list(effect_code, effect_index)) else {
        return Vec::new();
    };
    let lv = usize::from(level.clamp(1, 7)) - 1;
    list.iter()
        .take_while(|p| p.m_nContParamCode != -1)
        .filter_map(|p| ContParam::new(p, lv))
        .collect()
}

#[derive(Debug, Clone, PartialEq)]
pub struct EffectParam {
    m_fEff_Rate: [f32; RATE_NUM],
    m_fEff_Plus: [f32; PLUS_NUM],
    m_bEff_State: [i32; STATE_NUM],
    m_fEff_Have: [f32; HAVE_NUM],
    /// `m_bLock`: the player rides a MAU, so most bonuses do not work.
    pub m_bLock: bool,
    pub m_fTalik_DefencePoint: f32,
    pub m_fTalik_AvoidPoint: f32,
}

impl Default for EffectParam {
    fn default() -> Self {
        let mut have = [0.0; HAVE_NUM];
        for i in [0, 2, 5, 6, 7, 8, 9, 71, 72, 73, 74, 75] {
            have[i] = 1.0;
        }
        Self {
            m_fEff_Rate: [1.0; RATE_NUM],
            m_fEff_Plus: [0.0; PLUS_NUM],
            m_bEff_State: [0; STATE_NUM],
            m_fEff_Have: have,
            m_bLock: false,
            m_fTalik_DefencePoint: 0.0,
            m_fTalik_AvoidPoint: 0.0,
        }
    }
}

impl EffectParam {
    /// Native: `GetEff_Rate` (`.c:65185`). A MAU pilot keeps only 41-44 and 62-64.
    #[inline]
    pub fn rate(&self, index: usize) -> f32 {
        if self.m_bLock && !matches!(index, 41..=44 | 62..=64) {
            return 1.0;
        }
        self.m_fEff_Rate.get(index).copied().unwrap_or(1.0)
    }

    /// Native: `GetEff_Plus` (`.c:67526`).
    #[inline]
    pub fn plus(&self, index: usize) -> f32 {
        if self.m_bLock {
            return 0.0;
        }
        self.m_fEff_Plus.get(index).copied().unwrap_or(0.0)
    }

    /// Native: `GetEff_State`.
    #[inline]
    pub fn state(&self, index: usize) -> bool {
        self.m_bEff_State.get(index).is_some_and(|v| *v > 0)
    }

    /// Native: `GetEff_Have`.
    #[inline]
    pub fn have(&self, index: usize) -> f32 {
        self.m_fEff_Have.get(index).copied().unwrap_or(0.0)
    }

    pub fn add_rate(&mut self, index: usize, value: f32) {
        if let Some(v) = self.m_fEff_Rate.get_mut(index) {
            *v += value;
        }
    }

    pub fn add_plus(&mut self, index: usize, value: f32) {
        if let Some(v) = self.m_fEff_Plus.get_mut(index) {
            *v += value;
        }
    }

    pub fn add_state(&mut self, index: usize) {
        if let Some(v) = self.m_bEff_State.get_mut(index) {
            *v += 1;
        }
    }

    pub fn apply_cont_param(&mut self, p: ContParam) {
        match p.code {
            0 => self.add_rate(usize::from(p.index), p.value),
            1 => self.add_plus(usize::from(p.index), p.value),
            _ => self.add_state(usize::from(p.index)),
        }
    }

    /// Normal, skill, force and launcher attack rate at once.
    fn add_all_attack_rates(&mut self, value: f32) {
        for i in [0, 1, 2, 3, rate::FORCE_ATTACK, rate::LAUNCHER_ATTACK] {
            self.add_rate(i, value);
        }
    }

    /// Native: `CPlayer::apply_normal_item_std_effect` (`.c:59746-59912`).
    pub fn apply_item_effect(&mut self, eff_code: i32, value: f32) {
        if !value.is_finite() {
            return;
        }
        match eff_code {
            1 => self.add_rate(11, value),
            2 => self.add_rate(7, value),
            3 => (0..3).for_each(|i| self.add_plus(i, value)),
            4 | 24 => self.add_plus(3, value),
            5 => {
                self.add_rate(9, value);
                self.add_rate(10, value);
            }
            6 => self.add_all_attack_rates(value),
            7 | 21 => self.add_rate(6, value),
            8 => self.add_plus(19, value),
            9 => self.add_plus(21, 1.0),
            10 => self.add_plus(22, 1.0),
            11 => self.add_plus(23, 1.0),
            12 => self.add_plus(20, value),
            13 => self.add_plus(24, 1.0),
            14 => self.add_plus(25, value),
            15 => self.add_rate(4, value),
            16 => self.add_rate(10, value),
            17 => self.add_rate(12, value),
            18 => self.add_rate(13, value),
            19 => self.add_plus(14, value),
            20 => {
                (4..8).for_each(|i| self.add_plus(i, value));
                self.add_plus(36, value);
            }
            22 | 31 => self.add_rate(8, value),
            23 => self.add_rate(14, value),
            25 => self.add_plus(11, value),
            26 => self.add_plus(8, value),
            27 => self.add_plus(37, value),
            28 => self.add_plus(29, value),
            29 => (15..19).for_each(|i| self.add_plus(i, value)),
            30 => self.add_rate(9, value),
            32 => self.add_plus(28, value),
            33 => self.add_plus(10, value),
            34 => self.add_plus(12, value),
            35 => self.add_plus(13, value),
            36 => self.add_plus(38, value),
            _ => {}
        }
    }

    /// Native: `CPlayer::apply_have_item_std_effect` (`.c:52700-52860`). No shipped item has code
    /// 50 (hidden name) or 59-65 (mastery points), so those do nothing here.
    fn apply_have_effect(&mut self, code: usize, value: f32) {
        match code {
            15 => self.add_rate(9, value),
            16 => self.add_rate(10, value),
            17 => self.add_rate(11, value),
            18 => self.add_all_attack_rates(value),
            19 => self.add_rate(0, value),
            20 => self.add_rate(2, value),
            21 => self.add_rate(1, value),
            22 => self.add_rate(3, value),
            23 => self.add_rate(4, value),
            24 => self.add_rate(6, value),
            25 => self.add_rate(12, value),
            26 => self.add_rate(13, value),
            27 => self.add_rate(40, value),
            29..=32 => self.add_rate(code + 12, value),
            33..=37 => self.add_rate(code + 24, value),
            38 => {
                self.add_rate(0, value);
                self.add_rate(1, value);
            }
            39 => {
                self.add_plus(6, value);
                self.add_plus(7, value);
            }
            40 => self.add_plus(23, 1.0),
            41 => self.add_plus(20, value),
            43 => self.add_plus(0, value),
            44 => self.add_plus(1, value),
            45 => self.add_plus(31, value),
            46 => self.add_plus(30, value),
            47 => self.add_plus(14, value),
            48 => self.add_plus(40, value),
            49 => self.add_plus(3, value),
            56 => self.add_state(8),
            57 => self.add_plus(29, value),
            76 => self.add_plus(22, value),
            78 => self.add_plus(28, value),
            88..=91 => self.add_rate(code - 26, value),
            _ => {}
        }
    }

    /// Native: `CPlayer::SetHaveEffect` (`.c:52460`): bonuses of charms that only have to be in
    /// the bag. A stack counts once per piece, up to the maximum of the row.
    fn load_have_effects<'a>(
        &mut self,
        tables: &GameDataTables,
        bag: impl Iterator<Item = &'a _STORAGE_LIST_db_con>,
    ) {
        let mut have = [0.0f32; HAVE_NUM];
        let second = crate::clock::LocalTime::at(zs_db::current_unix_u32()).second_of_day();
        for item in bag.filter(|it| it.m_bLoad && it.m_byTableCode == 18) {
            let (start_hour, minutes) = tables.charm_hours(item.m_wItemIndex);
            if !crate::lend_items::charm_hours_active(start_hour, minutes, second) {
                continue;
            }
            for eff in tables.have_effects(item.m_wItemIndex) {
                let Ok(code) = usize::try_from(eff.nEffCode) else {
                    continue;
                };
                let skipped = (59..=65).contains(&code) || (self.m_bLock && locked_have_code(code));
                if code >= HAVE_NUM || skipped || have[code] >= eff.fEffUnitMax.abs() {
                    continue;
                }
                have[code] += eff.fEffUnit * item.m_dwDur as f32;
                if eff.fEffUnit >= 0.0 {
                    have[code] = have[code].min(eff.fEffUnitMax);
                } else if have[code].abs().trunc() > eff.fEffUnitMax.abs() {
                    have[code] = eff.fEffUnitMax;
                }
            }
        }
        for (code, value) in have.iter().enumerate().skip(12) {
            if *value != 0.0 {
                self.apply_have_effect(code, *value);
            }
        }
        for (dst, value) in self.m_fEff_Have.iter_mut().zip(have) {
            *dst += value;
        }
    }

    /// Native: `CPlayer::apply_case_equip_upgrade_effect` (`.c:59915-60080`). The charms 79 and 80
    /// lift weak attack and defence talics; `SetEquipJadeEffect` (`.c:52870`) gives the same sum.
    fn apply_talics(&mut self, tables: &GameDataTables, item: &_STORAGE_LIST_db_con) {
        let table_code = item.m_byTableCode;
        let Some(proto) = tables.get_item_proto(table_code, item.m_wItemIndex) else {
            return;
        };
        let record = |talic: u8| -> Option<UpgradeRecordSummary> {
            GameDataTables::decode_upgrade_row(tables.m_tblItemUpgrade.GetRecord(usize::from(talic))?)
        };
        let weapon_jade = (self.have(have::WEAPON_TALIC) as usize).min(5);
        let armour_jade = (self.have(have::ARMOUR_TALIC) as usize).min(4);
        let weak_weapon = table_code == 6 && proto.item_grade < 3;

        let level = GetItemUpgedLv(item.m_dwLv);
        if level == 0 || proto.max_upgrade_sockets == 0 {
            if weak_weapon && weapon_jade > 0 {
                if let Some(r) = record(0) {
                    self.add_all_attack_rates(r.m_fUp[weapon_jade - 1]);
                }
            } else if table_code <= 5 && armour_jade > 0 {
                if let Some(r) = record(5) {
                    self.add_talic_defence(r.m_fUp[armour_jade - 1]);
                }
            }
            return;
        }

        let mut counts = [0usize; 13];
        for socket in 0..level {
            if let Some(n) = counts.get_mut(usize::from(GetTalikFromSocket(item.m_dwLv, socket))) {
                *n += 1;
            }
        }
        for (talic, &num) in counts.iter().enumerate().filter(|(_, n)| (1..=7).contains(*n)) {
            let Some(r) = record(talic as u8) else {
                continue;
            };
            let value = r.m_fUp[num - 1];
            match talic {
                0 if weak_weapon && weapon_jade > num => {
                    self.add_all_attack_rates(r.m_fUp[weapon_jade - 1]);
                }
                0 => self.add_all_attack_rates(value),
                1 => self.add_rate(12, value),
                2 => self.add_plus(28, value),
                3 => self.add_plus(if table_code == 7 { 37 } else { 14 }, value),
                4 => self.add_plus(5, value),
                5 if table_code <= 5 && armour_jade > num => {
                    self.add_talic_defence(r.m_fUp[armour_jade - 1]);
                }
                5 => self.add_talic_defence(value),
                6 => self.add_plus(38, value),
                7..=10 if table_code != 6 => self.add_plus(talic + 8, value),
                11 => [0, 1, 2, 30, 31].iter().for_each(|&i| self.add_plus(i, value)),
                12 => {
                    self.add_plus(3, value / 2.0);
                    self.m_fTalik_AvoidPoint += value / 2.0;
                }
                _ => {}
            }
        }
    }

    fn add_talic_defence(&mut self, value: f32) {
        self.add_rate(6, value);
        self.m_fTalik_DefencePoint += value;
    }

    /// Native: `GetStealth(bInvisible)` (`.c:163300`) without the break flag.
    pub fn hidden(&self, invisible: bool) -> bool {
        self.plus(plus::STEALTH) > 0.0
            || self.state(state::STEALTH)
            || (invisible && self.state(state::TRANSPARENT))
    }

    /// Builds the whole list of a player.
    pub fn build(player: &CPlayer, tables: Option<&GameDataTables>) -> Self {
        let mut ep = Self {
            m_bLock: player.m_MountedUnitSlot.is_some(),
            ..Self::default()
        };
        if let Some(t) = tables {
            let bag = usize::from(player.m_byBagNum) * 20;
            ep.load_have_effects(t, player.m_dbInven.m_pStorageList.iter().take(bag));
            for item in player.worn_items() {
                if !player.is_effectable_equip(t, item, ep.have(have::EQUIP_LEVEL)) {
                    continue;
                }
                if let Some(proto) = t.get_item_proto(item.m_byTableCode, item.m_wItemIndex) {
                    for (code, unit) in proto.eff_codes.iter().zip(proto.eff_units) {
                        ep.apply_item_effect(*code, unit);
                    }
                }
                ep.apply_talics(t, item);
            }
            // A ridden mount gives what it would give worn, and its booster speed (SynaptixGuard
            // `ApplyMountRidingEffects`).
            let level_bonus = ep.have(have::EQUIP_LEVEL);
            let ridden = player.m_Mount.as_ref().filter(|m| {
                player.ride_effect_slot().is_some() && player.is_effectable_equip(t, m, level_bonus)
            });
            if let Some(mount) = ridden {
                if let Some(proto) = t.get_item_proto(mount.m_byTableCode, mount.m_wItemIndex) {
                    for (code, unit) in proto.eff_codes.iter().zip(proto.eff_units) {
                        ep.apply_item_effect(*code, unit);
                    }
                    if proto.booster_speed.is_finite() && proto.booster_speed > 0.0 {
                        ep.add_plus(plus::MOVE_SPEED, proto.booster_speed);
                    }
                }
                ep.apply_talics(t, mount);
            }
            let kit = player.m_bSiegeMode.then_some(player.m_wSiegeKitSerial);
            let kit = kit.and_then(|serial| player.m_dbInven.GetPtrFromSerial(serial));
            if let Some(proto) = kit.and_then(|k| t.get_item_proto(k.m_byTableCode, k.m_wItemIndex)) {
                for (code, unit) in proto.eff_codes.iter().zip(proto.eff_units) {
                    ep.apply_item_effect(*code, unit);
                }
            }
            for (code, unit) in player.active_sets(t).into_iter().flatten() {
                ep.apply_item_effect(code, unit);
            }
        }
        // The master of a guild: attack and defence (`.c:446523`).
        let bonus = crate::guild::master_bonus_percent(player.m_byGuildMasterGrade);
        if bonus > 0 {
            let bonus = f32::from(bonus) / 100.0;
            ep.apply_item_effect(6, bonus);
            ep.apply_item_effect(7, bonus);
        }
        for eff in player.m_SFCont.iter().chain(&player.m_SFContAura).flatten().filter(|e| e.m_bExist) {
            for p in &eff.m_Params {
                ep.apply_cont_param(*p);
            }
        }
        for p in player.m_War.m_Buff.iter().flat_map(|b| &b.params) {
            ep.apply_cont_param(*p);
        }
        for p in player.m_ContPotion.iter().flatten().flat_map(|c| &c.m_Params) {
            ep.apply_cont_param(*p);
        }
        ep
    }
}

/// Charm codes that do not work while the player rides a MAU (`.c:52570`).
fn locked_have_code(code: usize) -> bool {
    matches!(code, 0 | 1 | 3 | 4 | 6 | 7 | 8 | 10..=28 | 33..=51 | 53..=65 | 73..=82)
}

impl CPlayer {
    /// The 8 equipment and 7 embellishment slots, in the order of `m_byEffectEquipCode`.
    pub fn worn_items(&self) -> impl Iterator<Item = &_STORAGE_LIST_db_con> {
        self.m_dbEquip
            .m_pStorageList
            .iter()
            .take(8)
            .chain(self.m_dbEmbellish.m_pStorageList.iter())
            .filter(|s| s.m_bLoad)
    }

    /// Native: `CPlayer::IsEffectableEquip` (`.c:54991`): a worn item gives nothing while the
    /// player is below its level, above its upper level, or short of a required mastery.
    pub fn is_effectable_equip(
        &self,
        tables: &GameDataTables,
        item: &_STORAGE_LIST_db_con,
        level_bonus: f32,
    ) -> bool {
        let Some(need) = tables.equip_requirement(item.m_byTableCode, item.m_wItemIndex) else {
            return true;
        };
        let level = f32::from(self.m_byLevel);
        if need.m_nLevelLim as f32 > level + level_bonus {
            return false;
        }
        if need.m_nUpLevelLim != -1 && level - level_bonus > need.m_nUpLevelLim as f32 {
            return false;
        }
        need.m_Expert
            .iter()
            .all(|&(code, least)| code == -1 || self.equip_mastery(code) >= least)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn empty_player_has_neutral_values() {
        let ep = EffectParam::build(&CPlayer::new(0), None);
        assert_eq!(ep, EffectParam::default());
        assert_eq!(ep.rate(rate::DEFENCE), 1.0);
        assert_eq!(ep.plus(plus::AVOID), 0.0);
        assert_eq!(ep.have(have::EXP_1), 1.0);
        assert!(!ep.state(state::STUN));
    }

    #[test]
    fn set_effects_six_seven_ten_match_native_switch() {
        let mut ep = EffectParam::default();
        ep.apply_item_effect(6, 0.3);
        ep.apply_item_effect(7, 0.3);
        ep.apply_item_effect(10, 0.0);
        for i in [0, 1, 2, 3, 4, 29, 6] {
            assert_eq!(ep.rate(i), 1.3, "rate {i}");
        }
        assert_eq!(ep.plus(22), 1.0);
    }

    #[test]
    fn mau_pilot_keeps_only_the_unit_rates() {
        let mut ep = EffectParam::default();
        ep.add_rate(6, 0.5);
        ep.add_rate(41, 0.5);
        ep.add_plus(3, 9.0);
        ep.m_bLock = true;
        assert_eq!((ep.rate(6), ep.rate(41), ep.plus(3)), (1.0, 1.5, 0.0));
    }
}
