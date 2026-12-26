//! Milestone 5 (`M5`) Combat, Skills, Forces, `SFCont` Timed Buffs/Debuffs, and Death/Revival.
//!
//! Native provenance (`ZoneServer_Regular_1_0_x64 (Default).exe`, `ImageBase = 0x140000000`):
//! - `CPlayer::pc_PlayAttack_Gen` @ `0x1400534B0` (RVA `0x534B0`, `.c:71667-71934`)
//! - `CPlayer::pc_PlayAttack_Skill` @ `0x140054170` (RVA `0x54170`, `.c:71935-72276`)
//! - `CPlayer::pc_PlayAttack_Force` @ `0x1400551F0` (RVA `0x551F0`, `.c:72277-72570`)
//! - `CPlayer::pc_PlayAttack_Siege` @ `0x140056A00` (RVA `0x56A00`, `.c:72783-73047`)
//! - `CPlayer::pc_ForceRequest` @ `0x140067890` (RVA `0x67890`, `.c:79677-80045`)
//! - `CPlayer::pc_SkillRequest` @ `0x140068790` (RVA `0x68790`, `.c:80046-80073`)
//! - `CPlayer::pc_Revival` @ `0x14008AD40` (RVA `0x8AD40`, `.c:95485-95574`)
//! - `CPlayer::SetDamage` @ `0x140036780` (RVA `0x36780`, `.c:57955-58373`)
//! - `CAttack::AttackGen` @ `0x140111720` (RVA `0x111720`, `.c:159414-159711`)
//! - `CAttack::_CalcGenAttPnt` @ `0x140112BF0` (RVA `0x112BF0`, `.c:159935-160065`)
//! - `CAttack::_CalcForceAttPnt` @ `0x140113160` (RVA `0x113160`, `.c:160066-160186`)
//! - `CCharacter::CalcEffectBit` @ `0x14004F2C0` (RVA `0x4F2C0`)
//! - `CCharacter::InsertSFContEffect` @ `0x14011A7B0` (RVA `0x11A7B0`, `.c:162778-162997`)
//! - `CCharacter::RemoveSFContEffect` @ `0x14011B350` (RVA `0x11B350`, `.c:162998-163075`)
//! - `CCharacter::UpdateSFCont` @ `0x14011B800` (RVA `0x11B800`, `.c:163149-163228`)
//! - `CBsp::CanYouGoThere` @ `0x14042C3A0` (RVA `0x42C3A0`, `.c:559854-559859`)

#![allow(non_snake_case, non_camel_case_types)]

use zs_protocol::combat_wire::{
    CalcEffectBit, _alter_hp_inform_zocl, _attack_error_result_zocl, _attack_force_request_clzo,
    _attack_force_result_zocl, _attack_gen_request_clzo, _attack_gen_result_zocl,
    _attack_siege_request_clzo, _attack_siege_result_zocl, _attack_skill_request_clzo,
    _attack_skill_result_zocl, _class_skill_request_clzo, _effect_add_inform_zocl,
    _effect_remove_inform_zocl, _effect_start_inform_zocl, _force_request_clzo,
    _force_result_one_zocl, _player_die_zocl, _player_revival_zocl, _skill_result_one_zocl,
    _stun_inform_zocl,
};
use zs_protocol::frame::RfFrame;
use zs_protocol::init_wire::float_to_short3;
use zs_protocol::move_wire::_level_up_zocl;
use zs_protocol::stat_uncap::{
    _attack_dam_list_t_32, _effect_cancel_request_zocl, _max_hfsp_zocl_32, _recover_zocl_32,
};
use zs_protocol::MAX_PLAYER;
use zs_world::CMapOperation;

use crate::{CMainThread, CPlayer, ClientGateCommand};

/// Native AoP 4.15 max character level cap.
pub const MAX_PLAYER_LEVEL: u8 = 66;

/// Native AoP 4.15 EXP required to advance from `level` to `level + 1` (`Exp.dat` curve).
pub fn exp_required_for_level(level: u8) -> f64 {
    let lv = f64::from(level.clamp(1, MAX_PLAYER_LEVEL));
    100.0 * lv * lv * (1.0 + 0.12 * (lv - 1.0))
}

/// Native mob level-difference EXP multiplier (`CPlayer::AlterExp` / `CMonster::Exp` curve).
/// Gray mobs (`diff <= -8`) yield reduced EXP (`0.25x`); higher-level mobs grant up to `1.30x`.
pub fn mob_level_diff_exp_multiplier(player_lv: u8, mon_lv: u8) -> f64 {
    let diff = i32::from(mon_lv) - i32::from(player_lv);
    if diff <= -8 {
        0.25
    } else if diff < -3 {
        0.65
    } else if diff <= 2 {
        1.0
    } else if diff <= 6 {
        1.15
    } else {
        1.30
    }
}

/// Native `m_SFCont[2][8]` slot count per category (`.h:17885`, `UpdateSFCont` @ `0x14011B800`).
pub const MAX_SF_CONT_SLOTS: usize = 8;
/// Harmful / debuff continuous effect category (`m_SFCont[0]`, native `SF_CONT_CODE_DAMAGE = 0`).
pub const SF_CONT_CODE_DAMAGE: usize = 0;
/// Beneficial / buff continuous effect category (`m_SFCont[1]`, native `SF_CONT_CODE_ASSIST = 1`).
pub const SF_CONT_CODE_ASSIST: usize = 1;

/// Native attack error codes (`CPlayer::SendMsg_AttackResult_Error` @ `0x1400979D0`).
pub const ATTACK_ERR_INVALID_TARGET: i8 = -1;
pub const ATTACK_ERR_OUT_OF_RANGE: i8 = -2;
pub const ATTACK_ERR_LINE_OF_SIGHT: i8 = -3;
pub const ATTACK_ERR_COOLDOWN: i8 = -4;
pub const ATTACK_ERR_INSUFFICIENT_COST: i8 = -5;
pub const ATTACK_ERR_PVP_PROTECTED: i8 = -6;
pub const ATTACK_ERR_ACTOR_STATE: i8 = -7;

/// Deterministic splitmix64 PRNG for combat rolls, seeded from OS CSPRNG (`rand::random::<u64>()`)
/// in production and injectable with fixed seeds in unit tests.
#[derive(Debug, Clone)]
pub struct CombatRng {
    state: u64,
}

impl CombatRng {
    pub fn from_os_csprng() -> Self {
        let seed: u64 = rand::random();
        Self::new(if seed == 0 { 0x9E37_79B9_7F4A_7C15 } else { seed })
    }

    pub const fn new(seed: u64) -> Self {
        Self {
            state: if seed == 0 { 0x9E37_79B9_7F4A_7C15 } else { seed },
        }
    }

    #[inline]
    pub fn next_u64(&mut self) -> u64 {
        self.state = self.state.wrapping_add(0x9E37_79B9_7F4A_7C15);
        let mut z = self.state;
        z = (z ^ (z >> 30)).wrapping_mul(0xBF58_476D_1CE4_E5B9);
        z = (z ^ (z >> 27)).wrapping_mul(0x94D0_49BB_1331_11EB);
        z ^ (z >> 31)
    }

    #[inline]
    pub fn next_u32(&mut self) -> u32 {
        (self.next_u64() >> 32) as u32
    }

    /// Returns a uniform integer in `0..upper` (or `0` if `upper == 0`).
    #[inline]
    pub fn next_range_u32(&mut self, upper: u32) -> u32 {
        if upper == 0 {
            return 0;
        }
        (self.next_u64() % u64::from(upper)) as u32
    }

    /// Returns a uniform float in `[0.0, 1.0)`.
    #[inline]
    pub fn next_f32(&mut self) -> f32 {
        ((self.next_u64() >> 40) as f32) / ((1u32 << 24) as f32)
    }
}

/// Native: `GetSFLevel(int nLv, unsigned int dwHitCount)` @ `0x1400199A0` (`.exe.c:46966-46992`).
/// Native table `sR[4] = { 200.0, 200.0, 200.0, 200.0 }` (`.exe.c:31352`).
/// Computes active Skill/Force level in `1..=7` from cumulative hit/cast count (`m_dwDur` for Force
/// reavers in `m_dbForce`, or `m_StatCum` for Skills).
#[inline]
pub fn GetSFLevel(_n_lv: i32, dw_hit_count: u32) -> u8 {
    let v4 = (f64::from(dw_hit_count) + 1.0) / 200.0;
    let lv = (v4.sqrt().sqrt() + 0.9999) as i32;
    lv.clamp(1, 7) as u8
}

/// Decoded `_cont_param_list` stat deltas for a single continuous buff/debuff at a given level.
#[derive(Debug, Clone, Copy, PartialEq, Default)]
pub struct SfContDeltas {
    pub att_mul_delta: f32,
    pub def_mul_delta: f32,
    pub crit_bonus: f32,
    pub dodge_bonus: f32,
    pub tol_bonus: [f32; 4],
    pub move_speed_bonus: f32,
    pub range_bonus: f32,
    pub delay_bonus: f32,
    pub max_hp_mul_delta: f32,
    pub max_fp_mul_delta: f32,
    pub max_sp_mul_delta: f32,
    pub stun: bool,
}

/// Decodes native `struct _cont_param_list[5]` (`.exe.c:404510-404531`) at `lv_1_to_7` (`1..=7`).
/// - `m_nContParamCode == 0`: `EFF_RATE` (multiplicative rate deltas)
/// - `m_nContParamCode == 1`: `EFF_PLUS` (flat bonuses, e.g. `idx 20 = 0x14 MOVE_SPEED`, `idx 8 = RANGE`)
/// - `m_nContParamCode == 2`: `EFF_STATE` (boolean state flags, e.g. `idx 1 = STUN`)
pub fn extract_cont_param_deltas(
    params: &[zs_data::m5_tables::_cont_param_list; 5],
    lv_1_to_7: u8,
) -> SfContDeltas {
    let idx = usize::from(lv_1_to_7.clamp(1, 7) - 1);
    let mut out = SfContDeltas::default();
    for p in params {
        if p.m_nContParamCode < 0 {
            continue;
        }
        let val = p.m_fContValue[idx];
        if !val.is_finite() {
            continue;
        }
        match p.m_nContParamCode {
            // EFF_RATE
            0 => match p.m_nContParamIndex {
                0..=6 => out.att_mul_delta += val,
                7..=12 => out.def_mul_delta += val,
                14 => out.max_hp_mul_delta += val,
                15 => out.max_fp_mul_delta += val,
                16 => out.max_sp_mul_delta += val,
                18 => out.dodge_bonus += val,
                19 => out.crit_bonus += val,
                _ => {}
            },
            // EFF_PLUS
            1 => match p.m_nContParamIndex {
                0..=3 => out.tol_bonus[p.m_nContParamIndex as usize] += val,
                8 => out.range_bonus += val,
                14 | 15 | 30 => out.dodge_bonus += val * 0.01,
                16 | 31 => out.crit_bonus += val * 0.01,
                20 => out.move_speed_bonus += val,
                21 => out.delay_bonus += val,
                _ => {}
            },
            // EFF_STATE
            2 if p.m_nContParamIndex == 1 && val != 0.0 => {
                out.stun = true;
            }
            _ => {}
        }
    }
    out
}

/// Native: `struct _sf_continous` (`.h:17885`).
#[derive(Debug, Clone, PartialEq, Default)]
pub struct _sf_continous {
    pub m_bExist: bool,
    pub m_byEffectCode: u8,
    pub m_wEffectIndex: u16,
    pub m_byLv: u8,
    pub m_dwStartSec: u32,
    pub m_wDurSec: u16,
    pub m_dwEffSerial: u32,
    pub m_nCumulCounter: i32,
    pub m_dwPlayerSerial: u32,
    pub m_wszPlayerName: String,
    /// Decoded stat modifiers applied while this continuous effect is active.
    pub m_fAttMulDelta: f32,
    pub m_fDefMulDelta: f32,
    pub m_fCritBonus: f32,
    pub m_fDodgeBonus: f32,
    pub m_fTolBonus: [f32; 4],
    pub m_fMoveSpeedBonus: f32,
    pub m_fRangeBonus: f32,
    pub m_fDelayBonus: f32,
    pub m_fMaxHpMulDelta: f32,
    pub m_fMaxFpMulDelta: f32,
    pub m_fMaxSpMulDelta: f32,
    pub m_bStun: bool,
}

/// Aggregated stat modifiers derived from a player's active `m_SFCont[2][8]` slots.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct SfContStatModifiers {
    pub att_rate_mul: f32,
    pub def_rate_mul: f32,
    pub crit_rate_bonus: f32,
    pub dodge_rate_bonus: f32,
    pub tol_bonus: [f32; 4],
    pub move_speed_bonus: f32,
    pub range_bonus: f32,
    pub delay_bonus: f32,
    pub max_hp_mul: f32,
    pub max_fp_mul: f32,
    pub max_sp_mul: f32,
    pub stunned: bool,
}

impl Default for SfContStatModifiers {
    fn default() -> Self {
        Self {
            att_rate_mul: 1.0,
            def_rate_mul: 1.0,
            crit_rate_bonus: 0.0,
            dodge_rate_bonus: 0.0,
            tol_bonus: [0.0; 4],
            move_speed_bonus: 0.0,
            range_bonus: 0.0,
            delay_bonus: 0.0,
            max_hp_mul: 1.0,
            max_fp_mul: 1.0,
            max_sp_mul: 1.0,
            stunned: false,
        }
    }
}

/// Output of a single `CAttack` damage roll.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct DamageRollResult {
    pub damage: u32,
    pub critical: bool,
    pub missed: bool,
    pub blocked: bool,
}

impl CPlayer {
    /// Aggregates active `SFCont` buff & debuff modifiers (`m_SFCont[0..2][0..8]`)
    /// plus cached equipped item and `SetItemEff.dat` bonuses.
    pub fn calc_sfcont_modifiers(&self) -> SfContStatModifiers {
        let mut out = SfContStatModifiers::default();
        for cat in &self.m_SFCont {
            for slot in cat {
                if !slot.m_bExist {
                    continue;
                }
                out.att_rate_mul += slot.m_fAttMulDelta;
                out.def_rate_mul += slot.m_fDefMulDelta;
                out.crit_rate_bonus += slot.m_fCritBonus;
                out.dodge_rate_bonus += slot.m_fDodgeBonus;
                for (dst, src) in out.tol_bonus.iter_mut().zip(slot.m_fTolBonus.iter()) {
                    *dst += *src;
                }
                out.move_speed_bonus += slot.m_fMoveSpeedBonus;
                out.range_bonus += slot.m_fRangeBonus;
                out.delay_bonus += slot.m_fDelayBonus;
                out.max_hp_mul += slot.m_fMaxHpMulDelta;
                out.max_fp_mul += slot.m_fMaxFpMulDelta;
                out.max_sp_mul += slot.m_fMaxSpMulDelta;
                if slot.m_bStun {
                    out.stunned = true;
                }
            }
        }
        out.att_rate_mul = (out.att_rate_mul + self.m_fEquipAttMulDelta).clamp(0.1, 5.0);
        out.def_rate_mul = (out.def_rate_mul + self.m_fEquipDefMulDelta).clamp(0.1, 5.0);
        out.crit_rate_bonus += self.m_fEquipCritBonus;
        out.dodge_rate_bonus += self.m_fEquipDodgeBonus;
        for (dst, src) in out.tol_bonus.iter_mut().zip(self.m_fEquipTolBonus.iter()) {
            *dst += *src;
        }
        out.move_speed_bonus += self.m_fEquipSpeedBonus;
        out.range_bonus += self.m_fEquipRangeBonus;
        out.delay_bonus += self.m_fEquipDelayBonus;
        out.max_hp_mul = (out.max_hp_mul + self.m_fEquipHpMulDelta).clamp(0.2, 5.0);
        out.max_fp_mul = (out.max_fp_mul + self.m_fEquipFpMulDelta).clamp(0.2, 5.0);
        out.max_sp_mul = (out.max_sp_mul + self.m_fEquipSpMulDelta).clamp(0.2, 5.0);
        out
    }

    /// Recomputes cached bonuses from `m_dbEquip[0..8]`, `m_dbEmbellish[0..4]`, and active
    /// `SetItemEff.dat` tiers (`_SetItemEff_fld::m_strEffrule`).
    pub fn refresh_equip_and_set_bonuses(&mut self, tables: Option<&zs_data::GameDataTables>) {
        self.m_fEquipSpeedBonus = 0.0;
        self.m_fBoosterSpeedBonus = 0.0;
        self.m_fEquipHpMulDelta = 0.0;
        self.m_fEquipFpMulDelta = 0.0;
        self.m_fEquipSpMulDelta = 0.0;
        self.m_fEquipHpFlatBonus = 0.0;
        self.m_fEquipFpFlatBonus = 0.0;
        self.m_fEquipSpFlatBonus = 0.0;
        self.m_fEquipAttMulDelta = 0.0;
        self.m_fEquipDefMulDelta = 0.0;
        self.m_fEquipDefFlat = 0.0;
        self.m_fEquipCritBonus = 0.0;
        self.m_fEquipDodgeBonus = 0.0;
        self.m_fEquipRangeBonus = 0.0;
        self.m_fEquipDelayBonus = 0.0;
        self.m_fEquipTolBonus = [0.0; 4];

        let Some(tables) = tables else {
            return;
        };

        let mut equipped_codes: Vec<String> = Vec::with_capacity(12);
        let equipped_items: Vec<(u8, u16)> = self
            .m_dbEquip
            .m_pStorageList
            .iter()
            .take(8)
            .chain(self.m_dbEmbellish.m_pStorageList.iter().take(4))
            .filter(|slot| slot.m_bLoad)
            .map(|slot| (slot.m_byTableCode, slot.m_wItemIndex))
            .collect();
        for (table_code, item_index) in equipped_items {
            if let Some(proto) = tables.get_item_proto(table_code, item_index) {
                if !proto.code.is_empty() {
                    equipped_codes.push(proto.code.to_ascii_lowercase());
                }
                // Note: `proto.equip_speed` (`@348` armor/shield, `@620` weapon) is native `CPlayer::m_fEquipSpeed`
                // (SP drain multiplier while running, `.exe.c:96187, 106334`), NOT movement speed!
                // Only `m_nEffCode == 12` (`EFF_PLUS(0x14)`) and `SFCont` affect ground move speed.
                if proto.booster_speed.is_finite() && proto.booster_speed > 0.0 {
                    self.m_fBoosterSpeedBonus = self.m_fBoosterSpeedBonus.max(proto.booster_speed);
                }
                if proto.def_fc.is_finite() && proto.def_fc > 0.0 {
                    self.m_fEquipDefFlat += proto.def_fc;
                }
                for (dst, &tol) in self.m_fEquipTolBonus.iter_mut().zip(proto.elem_tol.iter()) {
                    if tol.is_finite() {
                        *dst += tol;
                    }
                }
                for i in 0..4 {
                    self.apply_item_eff_code(proto.eff_codes[i], proto.eff_units[i]);
                }
            }
        }

        // Apply active SetItemEff.dat tiers (`eff_rule` consists of 2-digit `(pieces, eff_count)` pairs).
        let set_count = tables.set_item_eff_count();
        for i in 0..set_count {
            let Some(set_def) = tables.decode_set_item_eff(i) else {
                continue;
            };
            let matched_pieces = count_matched_set_pieces(&set_def.slot_codes, &equipped_codes);
            if matched_pieces == 0 {
                continue;
            }
            let active_eff_count = parse_set_item_active_eff_count(&set_def.eff_rule, matched_pieces);
            for eff_idx in 0..active_eff_count.min(8) {
                self.apply_item_eff_code(set_def.eff_codes[eff_idx], set_def.eff_units[eff_idx]);
            }
        }
    }

    /// Maps native RF AoP 4.15 `CPlayer::apply_normal_item_std_effect` (`.exe.c:59742`)
    /// `m_nEffCode` / `m_fEffUnit` bonuses into cached player fields.
    fn apply_item_eff_code(&mut self, eff_code: i32, eff_unit: f32) {
        if eff_code <= 0 || !eff_unit.is_finite() || eff_unit == 0.0 {
            return;
        }
        match eff_code {
            1 => self.m_fEquipFpMulDelta += eff_unit,       // EFF_RATE(0x0B)
            2 => self.m_fEquipDefMulDelta += eff_unit,      // EFF_RATE(0x07)
            5 => {
                // EFF_RATE(0x09, 0x0A) — Max HP & FP rate
                self.m_fEquipHpMulDelta += eff_unit;
                self.m_fEquipFpMulDelta += eff_unit;
            }
            6 => self.m_fEquipAttMulDelta += eff_unit,      // EFF_RATE(0..=4, 0x1D) — All Attack rate %
            7 | 21 => self.m_fEquipDefMulDelta += eff_unit, // EFF_RATE(0x06) — Defense rate %
            8 => self.m_fEquipCritBonus += eff_unit,        // EFF_PLUS(0x13) — Critical
            12 => self.m_fEquipSpeedBonus += eff_unit,      // EFF_PLUS(0x14) — Move Speed
            15 => self.m_fEquipAttMulDelta += eff_unit,     // EFF_RATE(0x04) — Force/Launcher Attack rate %
            16 => self.m_fEquipHpMulDelta += eff_unit,      // EFF_RATE(0x0A) — Max HP rate %
            17 => self.m_fEquipFpMulDelta += eff_unit,      // EFF_RATE(0x0C) — Max FP rate %
            18 => self.m_fEquipSpMulDelta += eff_unit,      // EFF_RATE(0x0D) — Max SP rate %
            19 => self.m_fEquipDodgeBonus += eff_unit * 0.01, // EFF_PLUS(0x0E) — Dodge
            20 => self.m_fEquipRangeBonus += eff_unit,      // EFF_PLUS(4..=7, 0x24) — Attack Range
            23 => self.m_fEquipDodgeBonus += eff_unit,      // EFF_RATE(0x0E) — Dodge rate
            25 | 35 => self.m_fEquipDelayBonus += eff_unit, // EFF_PLUS(0x0B / 0x0D) — Attack Delay
            29 => {
                // EFF_PLUS(0x0F..=0x12) — All 4 elemental resists (Fire, Aqua, Terra, Wind)
                for tol in &mut self.m_fEquipTolBonus {
                    *tol += eff_unit;
                }
            }
            30 => self.m_fEquipHpMulDelta += eff_unit,      // EFF_RATE(0x09) — Max HP/FP rate %
            34 => self.m_fEquipCritBonus += eff_unit * 0.01,// EFF_PLUS(0x0C) — Crit / Accuracy
            _ => {}
        }
    }

    /// Native: `CPlayer::GetAddSpeed` @ `0x14003D7D0` (`.exe.c:60742`).
    /// Encodes `EFF_PLUS(0x14)` (active `SFCont` + item/set `m_nEffCode == 12`) in fixed-point
    /// `0.01` units (`bonus * 100.0`). When flying (`m_byMoveType == 2`) with a booster cloak
    /// equipped, native returns `booster_speed * 100.0` directly.
    #[inline]
    pub fn calc_add_speed(&self) -> i16 {
        let bonus = if self.m_byMoveType == 2 && self.m_fBoosterSpeedBonus > 0.0 {
            self.m_fBoosterSpeedBonus
        } else {
            self.calc_sfcont_modifiers().move_speed_bonus
        };
        (bonus * 100.0)
            .round()
            .clamp(f32::from(i16::MIN), f32::from(i16::MAX)) as i16
    }

    /// Clears all active `SFCont` slots (used on player death or reset).
    pub fn clear_all_sfcont(&mut self) {
        for cat in &mut self.m_SFCont {
            for slot in cat {
                *slot = _sf_continous::default();
            }
        }
    }

    /// Base physical attack power bounds `(min_af, max_af, range)` from equipped weapon or unarmed fallback,
    /// including cached equipment/set-item attack multiplier and range bonus.
    pub fn base_attack_profile(&self, tables: Option<&zs_data::GameDataTables>) -> (f32, f32, f32, i32) {
        let level = f32::from(self.m_byLevel.max(1));
        let att_mul = (1.0 + self.m_fEquipAttMulDelta).clamp(0.1, 5.0);
        if let Some(wpn) = self.m_dbEquip.m_pStorageList.get(6) {
            if wpn.m_bLoad {
                if let Some(w) = tables.and_then(|t| t.decode_weapon_combat(usize::from(wpn.m_wItemIndex))) {
                    let min_af = (w.m_fGAMinAF.max(10.0) + level * 2.5) * att_mul;
                    let max_af = (w.m_fGAMaxAF.max(min_af / att_mul + 5.0) + level * 4.0) * att_mul;
                    let range = (w.m_fGADst.max(35.0) + self.m_fEquipRangeBonus).max(10.0);
                    return (min_af, max_af, range, w.m_nProperty);
                }
            }
        }
        let min_af = (20.0 + level * 4.0) * att_mul;
        let max_af = (35.0 + level * 6.5) * att_mul;
        ((min_af), (max_af), (45.0 + self.m_fEquipRangeBonus).max(10.0), -1)
    }

    /// Base physical defense power from level + equipped armor count + flat/percent equip & set bonuses.
    pub fn base_defense_power(&self) -> f32 {
        let level = f32::from(self.m_byLevel.max(1));
        let armor_pieces = self
            .m_dbEquip
            .m_pStorageList
            .iter()
            .take(6)
            .filter(|s| s.m_bLoad)
            .count() as f32;
        let base = 15.0 + level * 3.0 + armor_pieces * 12.0 + self.m_fEquipDefFlat;
        (base * (1.0 + self.m_fEquipDefMulDelta).clamp(0.1, 5.0)).max(0.0)
    }
}

/// Counts how many `SetItemEff.dat` slot codes are satisfied by `equipped_codes`, consuming each
/// equipped item at most once so duplicate ring/amulet slots (e.g. `ring1 = ring2 = "iibda01"`)
/// require two equipped copies to count as two pieces.
pub fn count_matched_set_pieces(slot_codes: &[String; 12], equipped_codes: &[String]) -> usize {
    let mut pool: Vec<&str> = equipped_codes.iter().map(|s| s.as_str()).collect();
    let mut matched = 0usize;
    for slot_code in slot_codes {
        let lc = slot_code.trim().to_ascii_lowercase();
        if lc.is_empty() || lc == "0" || lc == "-1" {
            continue;
        }
        if let Some(pos) = pool.iter().position(|&eq| eq == lc.as_str()) {
            pool.swap_remove(pos);
            matched += 1;
        }
    }
    matched
}

/// Parses native `_SetItemEff_fld::m_strEffrule` (pairs of 2-digit `(pieces, eff_count)` like `"0301050306040708"`).
pub fn parse_set_item_active_eff_count(eff_rule: &str, matched_pieces: usize) -> usize {
    let bytes = eff_rule.trim().as_bytes();
    let mut best = 0usize;
    let mut i = 0;
    while i + 4 <= bytes.len() {
        let pieces = std::str::from_utf8(&bytes[i..i + 2])
            .ok()
            .and_then(|s| s.parse::<usize>().ok());
        let eff_num = std::str::from_utf8(&bytes[i + 2..i + 4])
            .ok()
            .and_then(|s| s.parse::<usize>().ok());
        if let (Some(p), Some(e)) = (pieces, eff_num) {
            if p > 0 && matched_pieces >= p && e > best {
                best = e;
            }
        }
        i += 4;
    }
    best
}

/// Parameter bundle for [`calc_gen_damage_params`] (`CAttack::_CalcGenAttPnt` @ `0x140112BF0`).
#[derive(Debug, Clone, Copy)]
pub struct GenDamageParams {
    pub min_af: f32,
    pub max_af: f32,
    pub skill_mul: f32,
    pub attacker_mods: SfContStatModifiers,
    pub defender_def: f32,
    pub defender_mods: SfContStatModifiers,
    pub element_property: i32,
}

/// Parameter bundle for [`calc_force_damage_params`] (`CAttack::_CalcForceAttPnt` @ `0x140113160`).
#[derive(Debug, Clone, Copy)]
pub struct ForceDamageParams {
    pub base_min_af: f32,
    pub base_max_af: f32,
    pub force_lv: u8,
    pub mastery: u8,
    pub formula_const: f32,
    pub element_property: i32,
    pub attacker_mods: SfContStatModifiers,
    pub defender_def: f32,
    pub defender_mods: SfContStatModifiers,
}

/// Native: `CAttack::_CalcGenAttPnt` @ `0x140112BF0` (RVA `0x112BF0`, `.c:159935-160065`).
/// Implements the exact AoP 4.15 critical attack ceiling `(max_af * (max_af + 125)) / (max_af + 50) + 0.5`.
pub fn calc_gen_damage_params(p: &GenDamageParams, rng: &mut CombatRng) -> DamageRollResult {
    let dodge_chance = (0.05 + p.defender_mods.dodge_rate_bonus).clamp(0.0, 0.75);
    if rng.next_f32() < dodge_chance {
        return DamageRollResult {
            damage: 0,
            critical: false,
            missed: true,
            blocked: false,
        };
    }

    let scaled_min = (p.min_af * p.skill_mul * p.attacker_mods.att_rate_mul).max(1.0);
    let scaled_max = (p.max_af * p.skill_mul * p.attacker_mods.att_rate_mul).max(scaled_min);

    let crit_chance = (0.10 + p.attacker_mods.crit_rate_bonus).clamp(0.0, 0.85);
    let critical = rng.next_f32() < crit_chance;

    let raw_af = if critical {
        // Native 4.15 crit formula @ 0x140112BF0
        (scaled_max * (scaled_max + 125.0)) / (scaled_max + 50.0) + 0.5
    } else {
        scaled_min + rng.next_f32() * (scaled_max - scaled_min)
    };

    let mut eff_def = (p.defender_def * p.defender_mods.def_rate_mul).max(0.0);
    let block_chance = 0.05f32;
    let blocked = !critical && rng.next_f32() < block_chance;
    if blocked {
        eff_def *= 1.5;
    }

    let mut dmg = (raw_af - eff_def * 0.55).max(1.0);
    if (0..4).contains(&p.element_property) {
        let tol = p.defender_mods.tol_bonus[p.element_property as usize].clamp(-0.5, 0.75);
        dmg *= 1.0 - tol;
    }

    DamageRollResult {
        damage: dmg.round().max(1.0) as u32,
        critical,
        missed: false,
        blocked,
    }
}

/// Convenience wrapper over [`calc_gen_damage_params`].
#[allow(clippy::too_many_arguments)]
pub fn calc_gen_damage(
    min_af: f32,
    max_af: f32,
    skill_mul: f32,
    attacker_mods: SfContStatModifiers,
    defender_def: f32,
    defender_mods: SfContStatModifiers,
    element_property: i32,
    rng: &mut CombatRng,
) -> DamageRollResult {
    calc_gen_damage_params(
        &GenDamageParams {
            min_af,
            max_af,
            skill_mul,
            attacker_mods,
            defender_def,
            defender_mods,
            element_property,
        },
        rng,
    )
}

/// Native: `CAttack::_CalcForceAttPnt` @ `0x140113160` (RVA `0x113160`, `.c:160066-160186`).
/// Implements the exact AoP 4.15 `fRLVf = lv + (7.0 - lv) * 0.5` force level & mastery scaling.
pub fn calc_force_damage_params(p: &ForceDamageParams, rng: &mut CombatRng) -> DamageRollResult {
    let lv = f32::from(p.force_lv.clamp(1, 7));
    let f_rlvf = lv + (7.0 - lv) * 0.5;
    let scale = (0.75 + (f_rlvf / 7.0) * 0.50 + (f32::from(p.mastery.min(99)) / 99.0) * 0.35)
        * p.formula_const.max(0.5);
    calc_gen_damage_params(
        &GenDamageParams {
            min_af: p.base_min_af,
            max_af: p.base_max_af,
            skill_mul: scale,
            attacker_mods: p.attacker_mods,
            defender_def: p.defender_def * 0.75,
            defender_mods: p.defender_mods,
            element_property: p.element_property,
        },
        rng,
    )
}

/// Convenience wrapper over [`calc_force_damage_params`].
#[allow(clippy::too_many_arguments)]
pub fn calc_force_damage(
    base_min_af: f32,
    base_max_af: f32,
    force_lv: u8,
    mastery: u8,
    formula_const: f32,
    element_property: i32,
    attacker_mods: SfContStatModifiers,
    defender_def: f32,
    defender_mods: SfContStatModifiers,
    rng: &mut CombatRng,
) -> DamageRollResult {
    calc_force_damage_params(
        &ForceDamageParams {
            base_min_af,
            base_max_af,
            force_lv,
            mastery,
            formula_const,
            element_property,
            attacker_mods,
            defender_def,
            defender_mods,
        },
        rng,
    )
}

impl CMainThread {
    #[inline]
    fn dist_3d(a: [f32; 3], b: [f32; 3]) -> f32 {
        let dx = a[0] - b[0];
        let dy = a[1] - b[1];
        let dz = a[2] - b[2];
        (dx * dx + dy * dy + dz * dz).sqrt()
    }

    /// Validates target slot, liveness, same map, PvP race/safety, range, and EBP `CanYouGoThere` LoS.
    pub(crate) fn validate_pvp_target(
        &self,
        att_slot: u16,
        dst_slot: u16,
        max_range: f32,
    ) -> Result<(), i8> {
        let att_idx = usize::from(att_slot);
        let dst_idx = usize::from(dst_slot);
        if att_idx >= MAX_PLAYER || dst_idx >= MAX_PLAYER || att_slot == dst_slot {
            return Err(ATTACK_ERR_INVALID_TARGET);
        }
        let att = &self.players[att_idx];
        let dst = &self.players[dst_idx];
        if !att.m_bLoad || !att.m_bLive || !att.m_bMapIn {
            return Err(ATTACK_ERR_ACTOR_STATE);
        }
        if att.calc_sfcont_modifiers().stunned {
            return Err(ATTACK_ERR_ACTOR_STATE);
        }
        if !dst.m_bLoad || !dst.m_bLive || !dst.m_bMapIn {
            return Err(ATTACK_ERR_INVALID_TARGET);
        }
        if dst.m_bNeverDie || att.race_index() == dst.race_index() {
            return Err(ATTACK_ERR_PVP_PROTECTED);
        }
        if att.m_wMapIndex != dst.m_wMapIndex {
            return Err(ATTACK_ERR_OUT_OF_RANGE);
        }
        if Self::dist_3d(att.m_fCurPos, dst.m_fCurPos) > max_range {
            return Err(ATTACK_ERR_OUT_OF_RANGE);
        }
        if let Some(map) = self.maps.get(usize::from(att.m_wMapIndex)) {
            if map.m_Bsp.m_bLoadedEbp && !map.m_Bsp.CanYouGoThere(att.m_fCurPos, dst.m_fCurPos) {
                return Err(ATTACK_ERR_LINE_OF_SIGHT);
            }
        }
        Ok(())
    }

    /// Network movement/interpolation latency tolerance (RF world units) added to attack range checks.
    pub const ATTACK_RANGE_LATENCY_TOLERANCE: f32 = 25.0;

    /// Validates a monster target (`byID == 1`, `CMonster` slab index `mon_slot`), same map, range
    /// (including `mon.m_fWidth` + latency tolerance), and EBP LoS.
    pub(crate) fn validate_monster_target(
        &self,
        att_slot: u16,
        mon_slot: u16,
        max_range: f32,
    ) -> Result<(), i8> {
        let att_idx = usize::from(att_slot);
        let mon_idx = usize::from(mon_slot);
        if att_idx >= MAX_PLAYER || mon_idx >= crate::monster::MAX_MONSTER {
            return Err(ATTACK_ERR_INVALID_TARGET);
        }
        let att = &self.players[att_idx];
        if !att.m_bLoad || !att.m_bLive || !att.m_bMapIn || att.calc_sfcont_modifiers().stunned {
            return Err(ATTACK_ERR_ACTOR_STATE);
        }
        let mon = &self.monsters[mon_idx];
        if !mon.m_bLive {
            return Err(ATTACK_ERR_INVALID_TARGET);
        }
        if att.m_wMapIndex != mon.m_wMapIndex {
            return Err(ATTACK_ERR_OUT_OF_RANGE);
        }
        let allowed_dist = max_range + mon.m_fAttExt.max(0.0) + Self::ATTACK_RANGE_LATENCY_TOLERANCE;
        if Self::dist_3d(att.m_fCurPos, mon.m_fCurPos) > allowed_dist {
            return Err(ATTACK_ERR_OUT_OF_RANGE);
        }
        if let Some(map) = self.maps.get(usize::from(att.m_wMapIndex)) {
            if map.m_Bsp.m_bLoadedEbp && !map.m_Bsp.CanYouGoThere(att.m_fCurPos, mon.m_fCurPos) {
                return Err(ATTACK_ERR_LINE_OF_SIGHT);
            }
        }
        Ok(())
    }

    pub(crate) fn monster_def_profile(&self, mon_slot: u16) -> (f32, SfContStatModifiers, u32) {
        let mon = &self.monsters[usize::from(mon_slot)];
        let mods = SfContStatModifiers {
            tol_bonus: [
                mon.m_fTol[0] / 100.0,
                mon.m_fTol[1] / 100.0,
                mon.m_fTol[2] / 100.0,
                mon.m_fTol[3] / 100.0,
            ],
            ..SfContStatModifiers::default()
        };
        (mon.m_fStdDefFc, mods, mon.m_dwObjSerial)
    }

    fn emit_attack_error(&self, slot: u16, code: i8, gate_out: &mut Vec<ClientGateCommand>) {
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _attack_error_result_zocl { sFailureCode: code }.encode(),
        });
    }

    fn gather_combat_aoi(&self, slot: u16) -> zs_world::PlayerBitset {
        let idx = usize::from(slot);
        let mut aoi = zs_world::PlayerBitset::EMPTY;
        if idx >= MAX_PLAYER {
            return aoi;
        }
        let p = &self.players[idx];
        if let Some(map) = self.maps.get(usize::from(p.m_wMapIndex)) {
            if let Some((sx, sy, _)) = map.GetSectorIndex(p.m_fCurPos[0], p.m_fCurPos[2]) {
                aoi = map.gather_aoi_players(sx, sy);
            }
        }
        aoi.insert(slot);
        aoi
    }

    /// Native: `CPlayer::SetDamage` @ `0x140036780` + `CPlayer::SendMsg_AlterHPInform` @ `0x1400A2830`
    /// + `CPlayer::SendMsg_Die` @ `0x1400991B0`.
    pub fn apply_player_damage(
        &mut self,
        dst_slot: u16,
        damage: u32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let dst_idx = usize::from(dst_slot);
        if dst_idx >= MAX_PLAYER || !self.players[dst_idx].m_bLive {
            return false;
        }
        if self.players[dst_idx].m_MountedUnitSlot.is_some() {
            self.apply_mau_damage(dst_slot, damage, gate_out);
            return false;
        }
        // Natural Defense PT gain on taking damage (stat_cum[5] = Defense)
        self.award_combat_pt(dst_slot, 5, 2);

        let new_hp = self.players[dst_idx].m_dwHP.saturating_sub(damage);
        self.players[dst_idx].m_dwHP = new_hp;

        gate_out.push(ClientGateCommand::SendFrame {
            slot: dst_slot,
            frame: _alter_hp_inform_zocl { dwHP: new_hp }.encode_for_mode(self.cfg.wire_mode),
        });

        if new_hp == 0 {
            self.players[dst_idx].m_bLive = false;
            self.players[dst_idx].m_bMove = false;
            self.players[dst_idx].clear_all_sfcont();
            // Native 1% EXP death penalty tracked in m_dLossExp for recovery capsules
            if self.players[dst_idx].m_byLevel > 1 {
                let req_exp = exp_required_for_level(self.players[dst_idx].m_byLevel);
                let loss = (req_exp * 0.01).min(self.players[dst_idx].m_dExp);
                self.players[dst_idx].m_dExp = (self.players[dst_idx].m_dExp - loss).max(0.0);
                self.players[dst_idx].m_dLossExp += loss;
            }
            let serial = self.players[dst_idx].m_dwAvatorSerial;
            let aoi = self.gather_combat_aoi(dst_slot);
            gate_out.push(ClientGateCommand::CircleReport {
                recipients: aoi,
                except_slot: None,
                frame: _player_die_zocl {
                    wIndex: dst_slot,
                    dwSerial: serial,
                }
                .encode(),
            });
            return true;
        }
        false
    }

    /// Native: `CPlayer::pc_PlayAttack_Gen` @ `0x1400534B0` (RVA `0x534B0`, `[5, 1]` -> `[5, 7]`).
    pub fn pc_PlayAttack_Gen(
        &mut self,
        slot: u16,
        req: &_attack_gen_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let att_idx = usize::from(slot);
        if att_idx >= MAX_PLAYER {
            return;
        }
        let (min_af, max_af, range, prop) =
            self.players[att_idx].base_attack_profile(self.data_tables.as_deref());
        let att_mods = self.players[att_idx].calc_sfcont_modifiers();
        let effective_range = if req.wBulletSerial != 0xFFFF {
            range.max(160.0)
        } else {
            range
        } + att_mods.range_bonus.max(0.0);
        let att_serial = self.players[att_idx].m_dwAvatorSerial;
        let att_race = self.players[att_idx].race_index();
        let att_map = self.players[att_idx].m_wMapIndex;
        let att_pos = self.players[att_idx].m_fCurPos;

        let is_monster = req.byID == zs_protocol::monster_wire::OBJ_ID_MONSTER;
        let is_animus = req.byID == zs_protocol::summon_wire::OBJ_ID_ANIMUS;
        let is_tower = req.byID == zs_protocol::summon_wire::OBJ_ID_TOWER;
        let is_stone = req.byID == zs_protocol::chipwar_wire::OBJ_ID_STONE;
        let is_keeper = req.byID == zs_protocol::chipwar_wire::OBJ_ID_KEEPER;

        let check_res = if is_monster {
            self.validate_monster_target(slot, req.wIndex, effective_range)
        } else if is_animus {
            let a_idx = usize::from(req.wIndex);
            if a_idx >= self.animus.len() || !self.animus[a_idx].m_bLive {
                Err(ATTACK_ERR_INVALID_TARGET)
            } else if self.players[a_idx].race_index() == att_race {
                Err(ATTACK_ERR_PVP_PROTECTED)
            } else if self.animus[a_idx].m_wMapIndex != att_map
                || Self::dist_3d(att_pos, self.animus[a_idx].m_fCurPos) > effective_range
            {
                Err(ATTACK_ERR_OUT_OF_RANGE)
            } else {
                Ok(())
            }
        } else if is_tower {
            let t_idx = usize::from(req.wIndex);
            if t_idx >= self.guard_towers.len() || !self.guard_towers[t_idx].m_bLive {
                Err(ATTACK_ERR_INVALID_TARGET)
            } else if self.guard_towers[t_idx].m_byRaceCode == att_race {
                Err(ATTACK_ERR_PVP_PROTECTED)
            } else if self.guard_towers[t_idx].m_wMapIndex != att_map
                || Self::dist_3d(att_pos, self.guard_towers[t_idx].m_fCurPos) > effective_range
            {
                Err(ATTACK_ERR_OUT_OF_RANGE)
            } else {
                Ok(())
            }
        } else if is_stone {
            let s_idx = usize::from(req.wIndex);
            if s_idx >= 3 || !self.m_HolySys.m_Stones[s_idx].m_bLive {
                Err(ATTACK_ERR_INVALID_TARGET)
            } else if self.m_HolySys.m_Stones[s_idx].m_byRaceCode == att_race {
                Err(ATTACK_ERR_PVP_PROTECTED)
            } else if self.m_HolySys.m_wMapIndex != att_map
                || Self::dist_3d(att_pos, self.m_HolySys.m_Stones[s_idx].m_fCurPos)
                    > effective_range
            {
                Err(ATTACK_ERR_OUT_OF_RANGE)
            } else {
                Ok(())
            }
        } else if is_keeper {
            let k = &self.m_HolySys.m_Keeper;
            if !k.m_bLive {
                Err(ATTACK_ERR_INVALID_TARGET)
            } else if self.m_HolySys.m_wMapIndex != att_map
                || Self::dist_3d(att_pos, k.m_fCurPos) > effective_range
            {
                Err(ATTACK_ERR_OUT_OF_RANGE)
            } else {
                Ok(())
            }
        } else {
            self.validate_pvp_target(slot, req.wIndex, effective_range)
        };
        if let Err(code) = check_res {
            self.emit_attack_error(slot, code, gate_out);
            return;
        }

        let (def_pwr, def_mods, dst_serial) = if is_monster {
            self.monster_def_profile(req.wIndex)
        } else if is_animus {
            let a = &self.animus[usize::from(req.wIndex)];
            (
                25.0 + f32::from(a.m_byLevel) * 4.0,
                SfContStatModifiers::default(),
                a.m_dwObjSerial,
            )
        } else if is_tower {
            let t = &self.guard_towers[usize::from(req.wIndex)];
            (60.0, SfContStatModifiers::default(), t.m_dwObjSerial)
        } else if is_stone {
            let s = &self.m_HolySys.m_Stones[usize::from(req.wIndex)];
            (120.0, SfContStatModifiers::default(), s.m_dwObjSerial)
        } else if is_keeper {
            (
                180.0,
                SfContStatModifiers::default(),
                self.m_HolySys.m_Keeper.m_dwObjSerial,
            )
        } else {
            let dst_idx = usize::from(req.wIndex);
            (
                self.players[dst_idx].base_defense_power(),
                self.players[dst_idx].calc_sfcont_modifiers(),
                self.players[dst_idx].m_dwAvatorSerial,
            )
        };

        let roll = calc_gen_damage_params(
            &GenDamageParams {
                min_af,
                max_af,
                skill_mul: 1.0,
                attacker_mods: att_mods,
                defender_def: def_pwr,
                defender_mods: def_mods,
                element_property: prop,
            },
            &mut self.m_CombatRng,
        );

        // Natural Melee (0) or Range (1) PT gain on hit
        if !roll.missed {
            let pt_idx = if req.wBulletSerial != 0xFFFF { 1 } else { 0 };
            self.award_combat_pt(slot, pt_idx, 3);
        }
        if roll.damage > 0 {
            if is_monster {
                self.apply_monster_damage(req.wIndex, slot, roll.damage, gate_out);
            } else if is_animus {
                self.apply_animus_damage(req.wIndex, roll.damage, gate_out);
            } else if is_tower {
                self.apply_tower_damage(req.wIndex, roll.damage, gate_out);
            } else if is_stone {
                self.apply_holy_stone_damage(req.wIndex, slot, roll.damage, gate_out);
            } else if is_keeper {
                self.apply_holy_keeper_damage(roll.damage, gate_out);
            } else {
                self.apply_player_damage(req.wIndex, roll.damage, gate_out);
            }
        }

        let res = _attack_gen_result_zocl {
            byAtterID: 0,
            dwAtterSerial: att_serial,
            byAttackPart: req.byAttPart,
            wBulletIndex: req.wBulletSerial,
            bCritical: roll.critical,
            bWPActive: false,
            DamList: vec![_attack_dam_list_t_32 {
                byDstID: req.byID,
                dwDstSerial: dst_serial,
                dwDamage: roll.damage,
                bActive: 0,
                dwActiveDamage: 0,
            }],
        };
        let mut aoi = self.gather_combat_aoi(slot);
        if !is_monster && !is_animus && !is_tower && !is_stone && !is_keeper {
            aoi.insert(req.wIndex);
        }
        gate_out.push(ClientGateCommand::CircleReport {
            recipients: aoi,
            except_slot: None,
            frame: res.encode_for_mode(self.cfg.wire_mode),
        });
    }

    /// Native: `CPlayer::pc_PlayAttack_Skill` @ `0x140054170` (RVA `0x54170`, `[5, 2]` -> `[5, 8]`).
    pub fn pc_PlayAttack_Skill(
        &mut self,
        slot: u16,
        req: &_attack_skill_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let att_idx = usize::from(slot);
        if att_idx >= MAX_PLAYER {
            return;
        }
        let skill = self
            .data_tables
            .as_deref()
            .and_then(|t| t.decode_skill_effect(req.byEffectCode, usize::from(req.wSkillIndex)));
        let (need_fp, need_sp, delay_ticks, formula_mul, bonus_dist) = match skill.as_ref() {
            Some(s) => (
                s.m_nNeedFP.max(0) as u32,
                s.m_nNeedSP.max(0) as u32,
                ((s.m_fActDelay.max(0.5)) * 10.0) as u64,
                s.m_fAttFormulaConstant.max(1.15),
                s.m_nBonusDistance.max(0) as f32,
            ),
            None => (15, 20, 20, 1.35, 15.0),
        };

        let cd_key = (u32::from(req.byEffectCode) << 16) | u32::from(req.wSkillIndex);
        if let Some(&ready_tick) = self.players[att_idx].m_SkillCooldownReadyTick.get(&cd_key) {
            if self.tick_count < ready_tick {
                self.emit_attack_error(slot, ATTACK_ERR_COOLDOWN, gate_out);
                return;
            }
        }
        if self.players[att_idx].m_dwFP < need_fp || self.players[att_idx].m_dwSP < need_sp {
            self.emit_attack_error(slot, ATTACK_ERR_INSUFFICIENT_COST, gate_out);
            return;
        }

        let (min_af, max_af, range, prop) =
            self.players[att_idx].base_attack_profile(self.data_tables.as_deref());
        let is_monster = req.byID == zs_protocol::monster_wire::OBJ_ID_MONSTER;
        let check_res = if is_monster {
            self.validate_monster_target(slot, req.wIndex, range + bonus_dist)
        } else {
            self.validate_pvp_target(slot, req.wIndex, range + bonus_dist)
        };
        if let Err(code) = check_res {
            self.emit_attack_error(slot, code, gate_out);
            return;
        }

        self.players[att_idx].m_dwFP = self.players[att_idx].m_dwFP.saturating_sub(need_fp);
        self.players[att_idx].m_dwSP = self.players[att_idx].m_dwSP.saturating_sub(need_sp);
        self.players[att_idx]
            .m_SkillCooldownReadyTick
            .insert(cd_key, self.tick_count.saturating_add(delay_ticks));

        let att_mods = self.players[att_idx].calc_sfcont_modifiers();
        let att_serial = self.players[att_idx].m_dwAvatorSerial;
        let (def_pwr, def_mods, dst_serial) = if is_monster {
            self.monster_def_profile(req.wIndex)
        } else {
            let dst_idx = usize::from(req.wIndex);
            (
                self.players[dst_idx].base_defense_power(),
                self.players[dst_idx].calc_sfcont_modifiers(),
                self.players[dst_idx].m_dwAvatorSerial,
            )
        };

        let roll = calc_gen_damage_params(
            &GenDamageParams {
                min_af,
                max_af,
                skill_mul: formula_mul,
                attacker_mods: att_mods,
                defender_def: def_pwr,
                defender_mods: def_mods,
                element_property: prop,
            },
            &mut self.m_CombatRng,
        );

        if !roll.missed {
            self.award_combat_pt(slot, 8 + usize::from(req.wSkillIndex % 16), 4);
        }
        if roll.damage > 0 {
            if is_monster {
                self.apply_monster_damage(req.wIndex, slot, roll.damage, gate_out);
            } else {
                self.apply_player_damage(req.wIndex, roll.damage, gate_out);
            }
        }

        let res = _attack_skill_result_zocl {
            byAtterID: 0,
            dwAtterSerial: att_serial,
            byEffectCode: req.byEffectCode,
            wSkillIndex: req.wSkillIndex,
            bySkillLv: 1,
            byAttackPart: 0,
            wBulletIndex: req.wBulletSerial,
            bCritical: roll.critical,
            zAttackPos: req.zAreaPos,
            bWPActive: false,
            DamList: vec![_attack_dam_list_t_32 {
                byDstID: req.byID,
                dwDstSerial: dst_serial,
                dwDamage: roll.damage,
                bActive: 0,
                dwActiveDamage: 0,
            }],
        };
        let mut aoi = self.gather_combat_aoi(slot);
        if !is_monster {
            aoi.insert(req.wIndex);
        }
        gate_out.push(ClientGateCommand::CircleReport {
            recipients: aoi,
            except_slot: None,
            frame: res.encode_for_mode(self.cfg.wire_mode),
        });
    }

    /// Resolves a client `wForceSerial` (`m_dbForce` item serial) to its `force.dat` effect index
    /// via `m_dbForce` -> `ForceItem.dat` (`m_strForce_Codekey` @ offset `304`) -> `force.dat`
    /// (native `CPlayer::pc_ForceRequest` @ `.exe.c:79782-79796`).
    fn resolve_force_effect_index(&self, caster_idx: usize, force_serial: u16) -> u16 {
        if let Some(item) = self.players[caster_idx].m_dbForce.GetPtrFromSerial(force_serial) {
            if let Some(eff_idx) = self
                .data_tables
                .as_deref()
                .and_then(|t| t.resolve_force_effect_index_from_item(item.m_wItemIndex))
            {
                return eff_idx;
            }
        }
        force_serial
    }

    /// Native: `CPlayer::pc_PlayAttack_Force` @ `0x1400551F0` (RVA `0x551F0`, `[5, 3]` -> `[5, 9]`).
    pub fn pc_PlayAttack_Force(
        &mut self,
        slot: u16,
        req: &_attack_force_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let att_idx = usize::from(slot);
        if att_idx >= MAX_PLAYER {
            return;
        }
        let force_idx = self.resolve_force_effect_index(att_idx, req.wForceSerial);
        let force = self
            .data_tables
            .as_deref()
            .and_then(|t| t.decode_force_effect(usize::from(force_idx)));
        let force_lv = self.players[att_idx]
            .m_dbForce
            .GetPtrFromSerial(req.wForceSerial)
            .map(|it| {
                GetSFLevel(
                    force.as_ref().map(|f| f.m_nLv).unwrap_or(0),
                    it.m_dwDur.min(u32::MAX as u64) as u32,
                )
            })
            .unwrap_or(1);
        let (need_fp, delay_ticks, formula_const, act_dist, elem_prop) = match force.as_ref() {
            Some(f) => (
                f.m_nNeedFP.max(0) as u32,
                ((f.m_fActDelay.max(0.5)) * 10.0) as u64,
                f.m_fAttFormulaConstant.max(1.2),
                f.m_nActDistance.max(120) as f32,
                f.m_nProperty,
            ),
            None => (25, 20, 1.4, 180.0, 0),
        };

        let cd_key = (1u32 << 16) | u32::from(force_idx);
        if let Some(&ready_tick) = self.players[att_idx].m_SkillCooldownReadyTick.get(&cd_key) {
            if self.tick_count < ready_tick {
                self.emit_attack_error(slot, ATTACK_ERR_COOLDOWN, gate_out);
                return;
            }
        }
        if self.players[att_idx].m_dwFP < need_fp {
            self.emit_attack_error(slot, ATTACK_ERR_INSUFFICIENT_COST, gate_out);
            return;
        }
        let att_mods = self.players[att_idx].calc_sfcont_modifiers();
        let effective_act_dist = act_dist + att_mods.range_bonus.max(0.0);
        let is_monster = req.byID == zs_protocol::monster_wire::OBJ_ID_MONSTER;
        let check_res = if is_monster {
            self.validate_monster_target(slot, req.wIndex, effective_act_dist)
        } else {
            self.validate_pvp_target(slot, req.wIndex, effective_act_dist)
        };
        if let Err(code) = check_res {
            self.emit_attack_error(slot, code, gate_out);
            return;
        }

        self.players[att_idx].m_dwFP = self.players[att_idx].m_dwFP.saturating_sub(need_fp);
        self.players[att_idx]
            .m_SkillCooldownReadyTick
            .insert(cd_key, self.tick_count.saturating_add(delay_ticks));

        let (min_af, max_af, _, _) =
            self.players[att_idx].base_attack_profile(self.data_tables.as_deref());
        let att_mods = self.players[att_idx].calc_sfcont_modifiers();
        let att_serial = self.players[att_idx].m_dwAvatorSerial;
        let (def_pwr, def_mods, dst_serial) = if is_monster {
            self.monster_def_profile(req.wIndex)
        } else {
            let dst_idx = usize::from(req.wIndex);
            (
                self.players[dst_idx].base_defense_power(),
                self.players[dst_idx].calc_sfcont_modifiers(),
                self.players[dst_idx].m_dwAvatorSerial,
            )
        };

        let roll = calc_force_damage_params(
            &ForceDamageParams {
                base_min_af: min_af,
                base_max_af: max_af,
                force_lv,
                mastery: 30,
                formula_const,
                element_property: elem_prop,
                attacker_mods: att_mods,
                defender_def: def_pwr,
                defender_mods: def_mods,
            },
            &mut self.m_CombatRng,
        );

        if !roll.missed {
            self.award_combat_pt(slot, 3, 4);
            self.award_combat_pt(slot, 24 + usize::from(force_idx % 24), 4);
        }
        if roll.damage > 0 {
            if is_monster {
                self.apply_monster_damage(req.wIndex, slot, roll.damage, gate_out);
            } else {
                self.apply_player_damage(req.wIndex, roll.damage, gate_out);
            }
        }

        let res = _attack_force_result_zocl {
            byAtterID: 0,
            dwAtterSerial: att_serial,
            byForceIndex: (force_idx & 0xFF) as u8,
            byForceLv: force_lv,
            zAreaPos: req.zAreaPos,
            byAttackPart: 0,
            bCritical: roll.critical,
            bWPActive: false,
            DamList: vec![_attack_dam_list_t_32 {
                byDstID: req.byID,
                dwDstSerial: dst_serial,
                dwDamage: roll.damage,
                bActive: 0,
                dwActiveDamage: 0,
            }],
        };
        let mut aoi = self.gather_combat_aoi(slot);
        if !is_monster {
            aoi.insert(req.wIndex);
        }
        gate_out.push(ClientGateCommand::CircleReport {
            recipients: aoi,
            except_slot: None,
            frame: res.encode_for_mode(self.cfg.wire_mode),
        });
    }

    /// Native: `CPlayer::pc_PlayAttack_Siege` @ `0x140056A00` (RVA `0x56A00`, `[5, 55]` -> `[5, 122]`).
    pub fn pc_PlayAttack_Siege(
        &mut self,
        slot: u16,
        req: &_attack_siege_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let att_idx = usize::from(slot);
        if att_idx >= MAX_PLAYER {
            return;
        }
        let is_monster = req.byID == zs_protocol::monster_wire::OBJ_ID_MONSTER;
        let check_res = if is_monster {
            self.validate_monster_target(slot, req.wIndex, 240.0)
        } else {
            self.validate_pvp_target(slot, req.wIndex, 240.0)
        };
        if let Err(code) = check_res {
            self.emit_attack_error(slot, code, gate_out);
            return;
        }
        let (min_af, max_af, _, prop) =
            self.players[att_idx].base_attack_profile(self.data_tables.as_deref());
        let att_mods = self.players[att_idx].calc_sfcont_modifiers();
        let att_serial = self.players[att_idx].m_dwAvatorSerial;
        let (def_pwr, def_mods, dst_serial) = if is_monster {
            self.monster_def_profile(req.wIndex)
        } else {
            let dst_idx = usize::from(req.wIndex);
            (
                self.players[dst_idx].base_defense_power(),
                self.players[dst_idx].calc_sfcont_modifiers(),
                self.players[dst_idx].m_dwAvatorSerial,
            )
        };
        let roll = calc_gen_damage_params(
            &GenDamageParams {
                min_af,
                max_af,
                skill_mul: 1.45,
                attacker_mods: att_mods,
                defender_def: def_pwr,
                defender_mods: def_mods,
                element_property: prop,
            },
            &mut self.m_CombatRng,
        );

        if roll.damage > 0 {
            if is_monster {
                self.apply_monster_damage(req.wIndex, slot, roll.damage, gate_out);
            } else {
                self.apply_player_damage(req.wIndex, roll.damage, gate_out);
            }
        }
        let res = _attack_siege_result_zocl {
            byAtterID: 0,
            dwAtterSerial: att_serial,
            byAttackPart: req.byAttPart,
            wBulletIndex: req.wBulletSerial,
            bCritical: roll.critical,
            zTar: req.zAttackPos,
            DamList: vec![_attack_dam_list_t_32 {
                byDstID: req.byID,
                dwDstSerial: dst_serial,
                dwDamage: roll.damage,
                bActive: 0,
                dwActiveDamage: 0,
            }],
        };
        let mut aoi = self.gather_combat_aoi(slot);
        if !is_monster {
            aoi.insert(req.wIndex);
        }
        gate_out.push(ClientGateCommand::CircleReport {
            recipients: aoi,
            except_slot: None,
            frame: res.encode_for_mode(self.cfg.wire_mode),
        });
    }

    /// Native: `CCharacter::InsertSFContEffect` @ `0x14011A7B0` (RVA `0x11A7B0`).
    /// Inserts or refreshes a timed continuous buff/debuff on `dst_slot` with full decoded
    /// `_cont_param_list` deltas and emits `[17, 10]` + `[17, 25]`.
    #[allow(clippy::too_many_arguments)]
    pub fn InsertSFContEffectWithDeltas(
        &mut self,
        caster_slot: u16,
        dst_slot: u16,
        byContCode: usize,
        byEffectCode: u8,
        wEffectIndex: u16,
        byLv: u8,
        wDurSec: u16,
        now_sec: u32,
        deltas: SfContDeltas,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let dst_idx = usize::from(dst_slot);
        let caster_idx = usize::from(caster_slot);
        if dst_idx >= MAX_PLAYER || caster_idx >= MAX_PLAYER || byContCode >= 2 || wDurSec == 0 {
            return false;
        }
        if !self.players[dst_idx].m_bLoad || !self.players[dst_idx].m_bLive {
            return false;
        }

        let caster_serial = self.players[caster_idx].m_dwAvatorSerial;
        let caster_name = self.players[caster_idx].m_wszAvatorName.clone();
        let slots = &mut self.players[dst_idx].m_SFCont[byContCode];

        let target_i = slots
            .iter()
            .position(|s| {
                s.m_bExist
                    && s.m_byEffectCode == byEffectCode
                    && s.m_wEffectIndex == wEffectIndex
            })
            .or_else(|| slots.iter().position(|s| !s.m_bExist))
            .unwrap_or(0);

        slots[target_i] = _sf_continous {
            m_bExist: true,
            m_byEffectCode: byEffectCode,
            m_wEffectIndex: wEffectIndex,
            m_byLv: byLv.max(1),
            m_dwStartSec: now_sec,
            m_wDurSec: wDurSec,
            m_dwEffSerial: caster_serial,
            m_nCumulCounter: 1,
            m_dwPlayerSerial: caster_serial,
            m_wszPlayerName: caster_name.clone(),
            m_fAttMulDelta: deltas.att_mul_delta,
            m_fDefMulDelta: deltas.def_mul_delta,
            m_fCritBonus: deltas.crit_bonus,
            m_fDodgeBonus: deltas.dodge_bonus,
            m_fTolBonus: deltas.tol_bonus,
            m_fMoveSpeedBonus: deltas.move_speed_bonus,
            m_fRangeBonus: deltas.range_bonus,
            m_fDelayBonus: deltas.delay_bonus,
            m_fMaxHpMulDelta: deltas.max_hp_mul_delta,
            m_fMaxFpMulDelta: deltas.max_fp_mul_delta,
            m_fMaxSpMulDelta: deltas.max_sp_mul_delta,
            m_bStun: deltas.stun,
        };

        let eff_bit = CalcEffectBit(u16::from(byEffectCode), wEffectIndex);
        gate_out.push(ClientGateCommand::SendFrame {
            slot: dst_slot,
            frame: _effect_add_inform_zocl {
                byLv: byLv.max(1),
                wEffectCode: eff_bit,
                wDurSec,
                dwPlayerSerial: caster_serial,
                wszPlayerName: caster_name,
            }
            .encode(),
        });
        gate_out.push(ClientGateCommand::SendFrame {
            slot: dst_slot,
            frame: _effect_start_inform_zocl {
                byLv: byLv.max(1),
                wEffectCode: eff_bit,
                wDurSec,
            }
            .encode(),
        });

        if deltas.stun {
            let dst_serial = self.players[dst_idx].m_dwAvatorSerial;
            let aoi = self.gather_combat_aoi(dst_slot);
            gate_out.push(ClientGateCommand::CircleReport {
                recipients: aoi,
                except_slot: None,
                frame: _stun_inform_zocl {
                    byID: 0,
                    wIndex: dst_slot,
                    dwSerial: dst_serial,
                }
                .encode(),
            });
        }
        true
    }

    /// Convenience wrapper over [`Self::InsertSFContEffectWithDeltas`] for simple attack/defense/stun effects.
    #[allow(clippy::too_many_arguments)]
    pub fn InsertSFContEffect(
        &mut self,
        caster_slot: u16,
        dst_slot: u16,
        byContCode: usize,
        byEffectCode: u8,
        wEffectIndex: u16,
        byLv: u8,
        wDurSec: u16,
        now_sec: u32,
        att_mul_delta: f32,
        def_mul_delta: f32,
        stun: bool,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        self.InsertSFContEffectWithDeltas(
            caster_slot,
            dst_slot,
            byContCode,
            byEffectCode,
            wEffectIndex,
            byLv,
            wDurSec,
            now_sec,
            SfContDeltas {
                att_mul_delta,
                def_mul_delta,
                stun,
                ..Default::default()
            },
            gate_out,
        )
    }

    /// Native: `CCharacter::RemoveSFContEffect` @ `0x14011B350` (RVA `0x11B350`).
    pub fn RemoveSFContEffect(
        &mut self,
        dst_slot: u16,
        byContCode: usize,
        slot_index: usize,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let dst_idx = usize::from(dst_slot);
        if dst_idx >= MAX_PLAYER || byContCode >= 2 || slot_index >= MAX_SF_CONT_SLOTS {
            return false;
        }
        let eff = &mut self.players[dst_idx].m_SFCont[byContCode][slot_index];
        if !eff.m_bExist {
            return false;
        }
        let eff_bit = CalcEffectBit(u16::from(eff.m_byEffectCode), eff.m_wEffectIndex);
        *eff = _sf_continous::default();
        let dst_serial = self.players[dst_idx].m_dwAvatorSerial;

        gate_out.push(ClientGateCommand::SendFrame {
            slot: dst_slot,
            frame: _effect_remove_inform_zocl {
                wEffectCode: eff_bit,
                dwPlayerSerial: dst_serial,
            }
            .encode(),
        });
        true
    }

    /// Native: `CCharacter::UpdateSFCont` @ `0x14011B800` (RVA `0x11B800`).
    /// Non-blocking tick sweep expiring any continuous buffs/debuffs whose duration elapsed.
    pub fn UpdateSFCont_AllPlayers(
        &mut self,
        now_sec: u32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let mut expired: Vec<(u16, usize, usize)> = Vec::new();
        for (idx, p) in self.players.iter().enumerate() {
            if !p.m_bLoad || !p.m_bLive {
                continue;
            }
            for (cat_i, cat) in p.m_SFCont.iter().enumerate() {
                for (slot_i, eff) in cat.iter().enumerate() {
                    if eff.m_bExist
                        && now_sec.saturating_sub(eff.m_dwStartSec) >= u32::from(eff.m_wDurSec)
                    {
                        expired.push((idx as u16, cat_i, slot_i));
                    }
                }
            }
        }
        for (player_slot, cat_i, slot_i) in expired {
            self.RemoveSFContEffect(player_slot, cat_i, slot_i, gate_out);
        }
    }

    /// Native: `CPlayer::pc_ForceRequest` @ `0x140067890` (`[17, 1]` buff/debuff cast).
    /// Always replies with `[17, 2]` (`_force_result_one_zocl`, native `CPlayer::SendMsg_ForceResult`
    /// @ `0x1400A3100`, `.exe.c:106622-106666`) so the client cast state machine unlocks cleanly.
    pub fn pc_ForceRequest(
        &mut self,
        slot: u16,
        req: &_force_request_clzo,
        now_sec: u32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let caster_idx = usize::from(slot);
        if caster_idx >= MAX_PLAYER {
            return;
        }
        let dst_slot = req.idDst.wIndex;
        let dst_idx = usize::from(dst_slot);
        let cur_dur = self.players[caster_idx]
            .m_dbForce
            .GetPtrFromSerial(req.wForceSerial)
            .map(|it| it.m_dwDur)
            .unwrap_or(0);
        if dst_idx >= MAX_PLAYER
            || !self.players[caster_idx].m_bLive
            || !self.players[dst_idx].m_bLive
        {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _force_result_one_zocl {
                    byErrCode: 1,
                    dwItemCum: cur_dur.min(u32::MAX as u64) as u32,
                    byAttackSerial: 0,
                }
                .encode(),
            });
            return;
        }
        let force_idx = self.resolve_force_effect_index(caster_idx, req.wForceSerial);
        let same_race = self.players[caster_idx].race_index() == self.players[dst_idx].race_index();
        let decoded = self
            .data_tables
            .as_deref()
            .and_then(|t| t.decode_force_effect(usize::from(force_idx)));
        let sf_lv = GetSFLevel(
            decoded.as_ref().map(|f| f.m_nLv).unwrap_or(0),
            cur_dur.min(u32::MAX as u64) as u32,
        );
        let cont_code = match decoded.as_ref().map(|f| f.m_nContEffectType) {
            Some(0) => SF_CONT_CODE_DAMAGE,
            Some(1) => SF_CONT_CODE_ASSIST,
            _ => {
                if same_race {
                    SF_CONT_CODE_ASSIST
                } else {
                    SF_CONT_CODE_DAMAGE
                }
            }
        };
        let (need_fp, dur_sec, deltas) = match decoded.as_ref() {
            Some(f) => {
                let dur = f.duration_sec_for_lv(sf_lv).max(30);
                let deltas = extract_cont_param_deltas(&f.m_ContParamList, sf_lv);
                (f.m_nNeedFP.max(0) as u32, dur, deltas)
            }
            None => {
                let fallback = if cont_code == SF_CONT_CODE_ASSIST { 0.15 } else { -0.15 };
                (
                    20,
                    120,
                    SfContDeltas {
                        att_mul_delta: fallback,
                        def_mul_delta: fallback,
                        ..Default::default()
                    },
                )
            }
        };

        if self.players[caster_idx].m_dwFP < need_fp {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _force_result_one_zocl {
                    byErrCode: 3,
                    dwItemCum: cur_dur.min(u32::MAX as u64) as u32,
                    byAttackSerial: 0,
                }
                .encode(),
            });
            return;
        }
        self.players[caster_idx].m_dwFP = self.players[caster_idx].m_dwFP.saturating_sub(need_fp);
        let new_dur = if let Some(item) = self.players[caster_idx]
            .m_dbForce
            .GetPtrFromSerialMut(req.wForceSerial)
        {
            item.m_dwDur = item.m_dwDur.saturating_add(1);
            item.m_dwDur
        } else {
            cur_dur
        };
        self.award_combat_pt(slot, 3, 2);

        let applied = self.InsertSFContEffectWithDeltas(
            slot,
            dst_slot,
            cont_code,
            1,
            force_idx,
            sf_lv,
            dur_sec,
            now_sec,
            deltas,
            gate_out,
        );
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _force_result_one_zocl {
                byErrCode: if applied { 0 } else { 1 },
                dwItemCum: new_dur.min(u32::MAX as u64) as u32,
                byAttackSerial: 0,
            }
            .encode(),
        });
    }

    /// Native: `CPlayer::pc_SkillRequest` @ `0x140068790` (`[17, 4]` & `[17, 7]` skill buff/debuff cast).
    /// Always replies with `[17, 5]` (skill) or `[17, 8]` (class skill) (`_skill_result_one_zocl`,
    /// native `CPlayer::SendMsg_SkillResult` @ `0x1400A32E0`, `.exe.c:106669-106708`) so the client
    /// cast state machine unlocks cleanly.
    pub fn pc_SkillRequest(
        &mut self,
        slot: u16,
        effect_code: u8,
        req: &_class_skill_request_clzo,
        now_sec: u32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let caster_idx = usize::from(slot);
        if caster_idx >= MAX_PLAYER {
            return;
        }
        let is_class_skill = effect_code == 2;
        let emit_result = |err: u8, out: &mut Vec<ClientGateCommand>| {
            let res = _skill_result_one_zocl {
                byErrCode: err,
                byAttackSerial: 0,
            };
            let frame = if is_class_skill {
                res.encode(_skill_result_one_zocl::CLASS_SKILL_TYPE1)
            } else {
                res.encode(_skill_result_one_zocl::SKILL_TYPE1)
            };
            out.push(ClientGateCommand::SendFrame { slot, frame });
        };
        let dst_slot = req.idDst.wIndex;
        let dst_idx = usize::from(dst_slot);
        if dst_idx >= MAX_PLAYER
            || !self.players[caster_idx].m_bLive
            || !self.players[dst_idx].m_bLive
        {
            emit_result(1, gate_out);
            return;
        }
        let same_race = self.players[caster_idx].race_index() == self.players[dst_idx].race_index();
        let decoded = self
            .data_tables
            .as_deref()
            .and_then(|t| t.decode_skill_effect(effect_code, usize::from(req.wSkillIndex)));
        let sf_lv = if is_class_skill {
            if decoded.as_ref().map(|s| s.m_nContEffectSec[6] > 0).unwrap_or(false) {
                7
            } else {
                1
            }
        } else {
            let stat_i = 8 + usize::from(req.wSkillIndex % 48);
            let cum = self.players[caster_idx]
                .m_StatCum
                .get(stat_i)
                .copied()
                .unwrap_or(0);
            GetSFLevel(decoded.as_ref().map(|s| s.m_nLv).unwrap_or(0), cum)
        };
        let cont_code = match decoded.as_ref().map(|s| s.m_nContEffectType) {
            Some(0) => SF_CONT_CODE_DAMAGE,
            Some(1) => SF_CONT_CODE_ASSIST,
            _ => {
                if same_race {
                    SF_CONT_CODE_ASSIST
                } else {
                    SF_CONT_CODE_DAMAGE
                }
            }
        };
        let (need_fp, need_sp, dur_sec, deltas) = match decoded.as_ref() {
            Some(s) => {
                let dur = s.duration_sec_for_lv(sf_lv).max(30);
                let deltas = extract_cont_param_deltas(&s.m_ContParamList, sf_lv);
                (
                    s.m_nNeedFP.max(0) as u32,
                    s.m_nNeedSP.max(0) as u32,
                    dur,
                    deltas,
                )
            }
            None => {
                let fallback = if cont_code == SF_CONT_CODE_ASSIST { 0.20 } else { -0.15 };
                (
                    10,
                    15,
                    120,
                    SfContDeltas {
                        att_mul_delta: fallback,
                        def_mul_delta: fallback,
                        ..Default::default()
                    },
                )
            }
        };

        if self.players[caster_idx].m_dwFP < need_fp || self.players[caster_idx].m_dwSP < need_sp {
            emit_result(3, gate_out);
            return;
        }
        self.players[caster_idx].m_dwFP = self.players[caster_idx].m_dwFP.saturating_sub(need_fp);
        self.players[caster_idx].m_dwSP = self.players[caster_idx].m_dwSP.saturating_sub(need_sp);
        self.award_combat_pt(slot, 8 + usize::from(req.wSkillIndex % 16), 2);

        let applied = self.InsertSFContEffectWithDeltas(
            slot,
            dst_slot,
            cont_code,
            effect_code,
            req.wSkillIndex,
            sf_lv,
            dur_sec,
            now_sec,
            deltas,
            gate_out,
        );
        emit_result(if applied { 0 } else { 1 }, gate_out);
    }

    /// SynaptixGuard `[17, 110]` right-click buff cancel (`_effect_cancel_request_zocl`).
    /// Only allows cancelling beneficial buffs (`SF_CONT_CODE_ASSIST = 1`).
    /// Matches `SynaptixGuard/src/server/mods/RightClickBuff.cpp:175-221` two-pass matching:
    /// Pass 1 (exact): hex-parsed `m_strCode` (`dwRawCode` or low-16 `wEffectCode`) OR `CalcEffectBit`.
    /// Pass 2 (fuzzy): 12-bit index + 4-bit effect-code (or `0xF` wildcard) against hex `m_strCode` or slot index.
    pub fn pc_EffectCancelRequest(
        &mut self,
        slot: u16,
        req: &_effect_cancel_request_zocl,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || (req.byContType != 0 && req.byContType != 1) {
            return;
        }
        let dw_raw = req.dwRawCode;
        let req_code = req.wEffectCode;
        let req_eff = (req_code >> 12) & 0x000F;
        let req_idx = req_code & 0x0FFF;

        let resolve_hex_code = |eff_code: u8, eff_index: u16| -> u32 {
            let Some(tables) = self.data_tables.as_deref() else {
                return 0;
            };
            let Some(tbl) = tables.m_tblEffectData.get(usize::from(eff_code)) else {
                return 0;
            };
            let Some(row) = tbl.GetRecord(usize::from(eff_index)) else {
                return 0;
            };
            let Some(base) = zs_data::_base_fld::from_row_prefix(row) else {
                return 0;
            };
            u32::from_str_radix(base.m_strCode.trim(), 16).unwrap_or(0)
        };

        let slots = &self.players[idx].m_SFCont[SF_CONT_CODE_ASSIST];

        // Pass 1: exact match against hex m_strCode (full u32 or low u16) or CalcEffectBit
        let mut matched = slots.iter().position(|s| {
            if !s.m_bExist {
                return false;
            }
            let packed = CalcEffectBit(u16::from(s.m_byEffectCode), s.m_wEffectIndex);
            if packed == req_code {
                return true;
            }
            let parsed_code = resolve_hex_code(s.m_byEffectCode, s.m_wEffectIndex);
            let parsed_low16 = (parsed_code & 0xFFFF) as u16;
            (dw_raw != 0 && parsed_code != 0 && parsed_code == dw_raw)
                || (parsed_low16 != 0 && parsed_low16 == req_code)
        });

        // Pass 2: fuzzy fallback matching 12-bit index + 4-bit type (with 0xF wildcard)
        if matched.is_none() {
            matched = slots.iter().position(|s| {
                if !s.m_bExist {
                    return false;
                }
                let parsed_code = resolve_hex_code(s.m_byEffectCode, s.m_wEffectIndex);
                let hex_fuzzy = parsed_code != 0
                    && ((parsed_code & 0x0FFF) as u16) == req_idx
                    && (req_eff == 0x000F || req_eff == (((parsed_code >> 12) & 0x000F) as u16));
                let idx_fuzzy = s.m_wEffectIndex == req_idx
                    && (req_eff == 0x000F || req_eff == u16::from(s.m_byEffectCode));
                hex_fuzzy || idx_fuzzy
            });
        }

        tracing::info!(
            slot,
            cont_type = req.byContType,
            effect_code = format_args!("{:#06x}", req_code),
            raw_code = format_args!("{:#010x}", dw_raw),
            matched_slot = ?matched,
            "RightClickBuff [17,110] received"
        );

        if let Some(slot_i) = matched {
            self.RemoveSFContEffect(slot, SF_CONT_CODE_ASSIST, slot_i, gate_out);
            self.refresh_vitals_after_equip_change(slot, gate_out);
        }
    }

    /// Recomputes max vitals from `Class.dat` + mastery + equipment + `SetItemEff.dat` + `SFCont`
    /// and pushes `[11, 3]` (`_max_hfsp_zocl_32`) + `[11, 2]` (`_recover_zocl_32`) if any max changed.
    pub fn refresh_vitals_after_equip_change(
        &mut self,
        slot: u16,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad {
            return;
        }
        let (old_hp, old_fp, old_sp) = (
            self.players[idx].m_dwMaxHP,
            self.players[idx].m_dwMaxFP,
            self.players[idx].m_dwMaxSP,
        );
        self.players[idx].recalc_max_vitals(self.data_tables.as_deref());
        let p = &self.players[idx];
        if p.m_dwMaxHP != old_hp || p.m_dwMaxFP != old_fp || p.m_dwMaxSP != old_sp {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _max_hfsp_zocl_32 {
                    dwMaxHP: p.m_dwMaxHP,
                    dwMaxFP: p.m_dwMaxFP,
                    dwMaxST: p.m_dwMaxSP,
                }
                .encode_for_mode(self.cfg.wire_mode),
            });
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _recover_zocl_32 {
                    dwHP: p.m_dwHP,
                    dwFP: p.m_dwFP,
                    dwST: p.m_dwSP,
                    dwDP: p.m_dwDP,
                }
                .encode_for_mode(self.cfg.wire_mode),
            });
        }
    }

    /// Native: `CPlayer::pc_SetItemCheckRequest` (`[7, 45]` -> `[7, 46]` `_set_item_check_result_zocl`).
    /// Validates active set-item tier against `SetItemEff.dat` and refreshes player vitals/stats.
    pub fn pc_SetItemCheckRequest(
        &mut self,
        slot: u16,
        req: &zs_protocol::item_wire::_set_item_check_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad {
            return;
        }
        let mut by_result: u8 = 0;
        let mut verified_eff_num: u8 = req.bySetEffectNum;
        if req.bSet != 0 {
            if let Some(tables) = self.data_tables.as_deref() {
                if let Some(set_def) = tables.decode_set_item_eff(req.dwSetIndex as usize) {
                    let mut equipped_codes: Vec<String> = Vec::with_capacity(12);
                    for s in self.players[idx]
                        .m_dbEquip
                        .m_pStorageList
                        .iter()
                        .take(8)
                        .chain(self.players[idx].m_dbEmbellish.m_pStorageList.iter().take(4))
                    {
                        if s.m_bLoad {
                            if let Some(proto) = tables.get_item_proto(s.m_byTableCode, s.m_wItemIndex) {
                                if !proto.code.is_empty() {
                                    equipped_codes.push(proto.code.to_ascii_lowercase());
                                }
                            }
                        }
                    }
                    let matched = count_matched_set_pieces(&set_def.slot_codes, &equipped_codes);
                    let active_eff = parse_set_item_active_eff_count(&set_def.eff_rule, matched);
                    if active_eff == 0 {
                        by_result = 1;
                    } else {
                        verified_eff_num = active_eff as u8;
                    }
                } else {
                    by_result = 1;
                }
            }
        }
        self.refresh_vitals_after_equip_change(slot, gate_out);
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: zs_protocol::item_wire::_set_item_check_result_zocl {
                byResult: by_result,
                dwSetIndex: req.dwSetIndex,
                bySetEffectNum: verified_eff_num,
            }
            .encode(),
        });
    }

    /// Native: `CPlayer::pc_Revival` @ `0x14008AD40` (RVA `0x8AD40`, `[3, 37]` -> `[3, 38]` + `[11, 2]`).
    pub fn pc_Revival(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad || self.players[idx].m_bLive {
            return;
        }
        let race = self.players[idx].race_index();
        let serial = self.players[idx].m_dwAvatorSerial;
        let old_map = self.players[idx].m_wMapIndex;
        let (spawn_map, spawn_pos) =
            CMapOperation::GetPosStartMap(&self.maps, race, serial).unwrap_or((old_map, [0.0; 3]));

        let same_zone = spawn_map == old_map;
        let p = &mut self.players[idx];
        p.m_bLive = true;
        p.m_bMove = false;
        p.m_dwHP = (p.m_dwMaxHP / 2).max(1);
        p.m_dwFP = p.m_dwMaxFP / 2;
        p.m_dwSP = p.m_dwMaxSP / 2;
        p.m_wMapIndex = spawn_map;
        p.m_fOldPos = spawn_pos;
        p.m_fCurPos = spawn_pos;
        p.m_fTarPos = spawn_pos;

        let rev = _player_revival_zocl {
            byRet: 0,
            wStartMapIndex: spawn_map,
            zPos: float_to_short3(spawn_pos),
            byLevel: p.m_byLevel,
            wCurHP: p.m_dwHP.min(u16::MAX as u32) as u16,
            wCurFP: p.m_dwFP.min(u16::MAX as u32) as u16,
            wCurST: p.m_dwSP.min(u16::MAX as u32) as u16,
            byZoneCode: u8::from(!same_zone),
        };
        let rec = _recover_zocl_32 {
            dwHP: p.m_dwHP,
            dwFP: p.m_dwFP,
            dwST: p.m_dwSP,
            dwDP: p.m_dwDP,
        };
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: rev.encode(),
        });
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: rec.encode_for_mode(self.cfg.wire_mode),
        });
    }

    /// Awards natural combat PT (`CPlayer::Emb_AlterStat`), clamped by per-level PT cap,
    /// and recalculates `L2` weighted max vitals when a mastery tier increases.
    pub fn award_combat_pt(&mut self, slot: u16, stat_idx: usize, delta: u32) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || stat_idx >= 80 || !self.players[idx].m_bLoad || delta == 0 {
            return;
        }
        let lv = self.players[idx].m_byLevel.max(1);
        let cap = u32::from(lv.saturating_add(3).clamp(1, 99));
        let max_cum = cap.saturating_mul(cap).saturating_mul(25);
        let prev_m = CPlayer::stat_cum_to_mastery(self.players[idx].m_StatCum[stat_idx], lv);
        self.players[idx].m_StatCum[stat_idx] = self.players[idx].m_StatCum[stat_idx]
            .saturating_add(delta)
            .min(max_cum);
        let next_m = CPlayer::stat_cum_to_mastery(self.players[idx].m_StatCum[stat_idx], lv);
        if next_m > prev_m {
            self.players[idx].recalc_max_vitals(self.data_tables.as_deref());
        }
    }

    /// Grants scaled EXP from a kill, emits `[11, 13]` (`_alter_exp_inform_zocl`), and processes
    /// native level-ups (`[11, 1]` + `L2` `[11, 3]` + full vital restore `[11, 2]`).
    pub fn grant_exp_and_check_levelup(
        &mut self,
        slot: u16,
        raw_exp: f64,
        mon_lv: u8,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad || raw_exp <= 0.0 {
            return;
        }
        let mult = mob_level_diff_exp_multiplier(self.players[idx].m_byLevel, mon_lv);
        self.players[idx].m_dExp += raw_exp * mult;

        let mut leveled = false;
        while self.players[idx].m_byLevel < MAX_PLAYER_LEVEL {
            let req = exp_required_for_level(self.players[idx].m_byLevel);
            if self.players[idx].m_dExp < req {
                break;
            }
            self.players[idx].m_dExp -= req;
            self.players[idx].m_byLevel += 1;
            self.players[idx].recalc_max_vitals(self.data_tables.as_deref());
            self.players[idx].m_dwHP = self.players[idx].m_dwMaxHP;
            self.players[idx].m_dwFP = self.players[idx].m_dwMaxFP;
            self.players[idx].m_dwSP = self.players[idx].m_dwMaxSP;
            leveled = true;
        }

        let req_now = exp_required_for_level(self.players[idx].m_byLevel).max(1.0);
        let exp_rate = ((self.players[idx].m_dExp / req_now) * 10_000.0).clamp(0.0, 10_000.0) as u16;
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: RfFrame::new(11, 13, exp_rate.to_le_bytes().to_vec()),
        });

        if leveled {
            let serial = self.players[idx].m_dwAvatorSerial;
            let new_lv = self.players[idx].m_byLevel;
            let max_hp = self.players[idx].m_dwMaxHP;
            let max_fp = self.players[idx].m_dwMaxFP;
            let max_sp = self.players[idx].m_dwMaxSP;
            let hp = self.players[idx].m_dwHP;
            let fp = self.players[idx].m_dwFP;
            let sp = self.players[idx].m_dwSP;
            let dp = self.players[idx].m_dwDP;
            let aoi = self.gather_combat_aoi(slot);
            gate_out.push(ClientGateCommand::CircleReport {
                recipients: aoi,
                except_slot: None,
                frame: _level_up_zocl {
                    dwSerial: serial,
                    byLevel: new_lv,
                }
                .encode(),
            });
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _max_hfsp_zocl_32 {
                    dwMaxHP: max_hp,
                    dwMaxFP: max_fp,
                    dwMaxST: max_sp,
                }
                .encode_for_mode(self.cfg.wire_mode),
            });
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _recover_zocl_32 {
                    dwHP: hp,
                    dwFP: fp,
                    dwST: sp,
                    dwDP: dp,
                }
                .encode_for_mode(self.cfg.wire_mode),
            });
        }
    }

    /// Native: `CNetworkEX::SelectClassRequest` (`[11, 6]` -> `[11, 7]`, level 30/40+ promotion).
    pub fn pc_SelectClassRequest(
        &mut self,
        slot: u16,
        payload: &[u8],
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad || payload.len() < 2 {
            return;
        }
        let target_class_idx = u16::from_le_bytes([payload[0], payload[1]]);
        let (ret_code, _) = self.players[idx].pc_CanSelectClassRequest();
        if ret_code != 0 {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: RfFrame::new(11, 7, vec![ret_code, payload[0], payload[1]]),
            });
            return;
        }
        self.players[idx].m_wClassRecordIndex = target_class_idx;
        if let Some(cls) = self
            .data_tables
            .as_deref()
            .and_then(|t| t.m_tblClass.GetRecord(usize::from(target_class_idx)))
            .and_then(zs_data::_base_fld::from_row_prefix)
        {
            self.players[idx].m_szClassCode = cls.m_strCode;
        }
        self.players[idx].recalc_max_vitals(self.data_tables.as_deref());
        let max_hp = self.players[idx].m_dwMaxHP;
        let max_fp = self.players[idx].m_dwMaxFP;
        let max_sp = self.players[idx].m_dwMaxSP;
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: RfFrame::new(11, 7, vec![0, payload[0], payload[1]]),
        });
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _max_hfsp_zocl_32 {
                dwMaxHP: max_hp,
                dwMaxFP: max_fp,
                dwMaxST: max_sp,
            }
            .encode_for_mode(self.cfg.wire_mode),
        });
    }

    /// Native: `CNetworkEX::InitClassCostRequest` (`[11, 26]` -> `[11, 27]`, `5B`: `u8 ret`, `u32 cost`).
    pub fn pc_InitClassCostRequest(&self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad {
            return;
        }
        let cost = u32::from(self.players[idx].m_byLevel.max(1)).saturating_mul(10_000);
        let mut out = Vec::with_capacity(5);
        out.push(0u8);
        out.extend_from_slice(&cost.to_le_bytes());
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: RfFrame::new(11, 27, out),
        });
    }

    /// Native: `CNetworkEX::InitClassRequest` (`[11, 24]` -> `[11, 25]`, `1B` `ret_code`).
    pub fn pc_InitClassRequest(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad {
            return;
        }
        let cost = u32::from(self.players[idx].m_byLevel.max(1)).saturating_mul(10_000);
        if self.players[idx].m_dwDalant < cost {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: RfFrame::new(11, 25, vec![1u8]),
            });
            return;
        }
        self.players[idx].m_dwDalant -= cost;
        let base_code = match self.players[idx].race_index() {
            0 => "BWB0",
            1 => "CWB0",
            _ => "AWB0",
        };
        self.players[idx].m_szClassCode = base_code.to_string();
        self.players[idx].m_wClassRecordIndex = 0;
        self.players[idx].recalc_max_vitals(self.data_tables.as_deref());
        let money_frame = self.players[idx].SendMsg_AlterMoneyInform(0);
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: money_frame,
        });
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: RfFrame::new(11, 25, vec![0u8]),
        });
    }

    /// Native: `CNetworkEX::UseRecoverLossExpItemRequest` (`[7, 26]` -> `[7, 27]`, `1B` `ret_code`).
    pub fn pc_UseRecoverLossExpItemRequest(
        &mut self,
        slot: u16,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad {
            return;
        }
        if self.players[idx].m_dLossExp <= 0.0 {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: RfFrame::new(7, 27, vec![1u8]),
            });
            return;
        }
        let recovered = self.players[idx].m_dLossExp;
        self.players[idx].m_dLossExp = 0.0;
        let lv = self.players[idx].m_byLevel;
        self.grant_exp_and_check_levelup(slot, recovered, lv, gate_out);
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: RfFrame::new(7, 27, vec![0u8]),
        });
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::sync::Arc;
    use crate::SimConfig;
    use zs_data::_map_fld;
    use zs_protocol::WireMode;
    use zs_world::{CBsp, CMapData, _BSP_LEAF, _BSP_NODE, _TOOL_COL_LEAF, _TOOL_COL_LINE};

    fn make_combat_world(wire_mode: WireMode) -> CMainThread {
        let cfg = SimConfig {
            wire_mode,
            ..Default::default()
        };
        let fld = _map_fld {
            m_dwIndex: 0,
            m_strCode: "NeutralA".to_string(),
            m_strFileName: "NeutralA".to_string(),
            ..Default::default()
        };
        let bsp = CBsp {
            bb_min: [-500, -500, -500],
            bb_max: [500, 500, 500],
            ..Default::default()
        };
        let map = CMapData::OpenMap(fld, bsp);
        let mut sim = CMainThread::new(cfg, vec![map]);
        sim.m_CombatRng = CombatRng::new(42);
        sim
    }

    fn spawn_fighter(sim: &mut CMainThread, slot: u16, race_sex: u8, serial: u32, pos: [f32; 3]) {
        let p = &mut sim.players[usize::from(slot)];
        p.m_bLoad = true;
        p.m_bLive = true;
        p.m_bMapIn = true;
        p.m_byRaceCode = race_sex;
        p.m_dwAvatorSerial = serial;
        p.m_wszAvatorName = format!("Fighter{slot}");
        p.m_byLevel = 50;
        p.m_dwHP = 100_000;
        p.m_dwMaxHP = 100_000;
        p.m_dwFP = 10_000;
        p.m_dwMaxFP = 10_000;
        p.m_dwSP = 10_000;
        p.m_dwMaxSP = 10_000;
        p.m_wMapIndex = 0;
        p.m_fCurPos = pos;
        p.m_fOldPos = pos;
        if let Some((sx, sy, flat)) = sim.maps[0].GetSectorIndex(pos[0], pos[2]) {
            let _ = (sx, sy);
            sim.maps[0].insert_player_in_sector(flat, slot);
            sim.players[usize::from(slot)].m_curSectorFlat = Some(flat);
        }
    }

    #[test]
    fn melee_attack_damages_enemy_and_broadcasts_circle_report_in_both_wire_modes() {
        for mode in [WireMode::Vanilla415, WireMode::StatUncap32] {
            let mut sim = make_combat_world(mode);
            spawn_fighter(&mut sim, 0, 0, 1001, [0.0, 0.0, 0.0]); // Bellato
            spawn_fighter(&mut sim, 1, 2, 2002, [10.0, 0.0, 0.0]); // Cora
            let mut gate_out = Vec::new();
            let req = _attack_gen_request_clzo {
                byID: 0,
                wIndex: 1,
                byAttPart: 0,
                wBulletSerial: 0xFFFF,
                wEffBulletSerial: 0xFFFF,
            };
            sim.pc_PlayAttack_Gen(0, &req, &mut gate_out);
            assert!(sim.players[1].m_dwHP < 100_000);
            let expected_len = match mode {
                WireMode::Vanilla415 => 11 + 10,
                WireMode::StatUncap32 => 11 + 14,
            };
            let atk_frame = gate_out
                .iter()
                .filter_map(|c| c.frame_for_slot(0))
                .find(|f| (f.type0, f.type1) == (5, 7))
                .expect("must broadcast [5, 7] attack result");
            assert_eq!(atk_frame.payload.len(), expected_len);
        }
    }

    #[test]
    fn same_race_pvp_and_bsp_wall_los_are_rejected_with_attack_error() {
        let mut sim = make_combat_world(WireMode::Vanilla415);
        spawn_fighter(&mut sim, 0, 0, 1001, [0.0, 0.0, -20.0]); // Bellato
        spawn_fighter(&mut sim, 1, 1, 1002, [0.0, 0.0, 20.0]); // Bellato F (same race)
        let mut gate_out = Vec::new();
        let req = _attack_gen_request_clzo {
            byID: 0,
            wIndex: 1,
            byAttPart: 0,
            wBulletSerial: 0xFFFF,
            wEffBulletSerial: 0xFFFF,
        };
        sim.pc_PlayAttack_Gen(0, &req, &mut gate_out);
        assert_eq!(sim.players[1].m_dwHP, 100_000);
        let err = gate_out
            .iter()
            .filter_map(|c| c.frame_for_slot(0))
            .find(|f| (f.type0, f.type1) == (5, 6))
            .expect("same-race must return [5, 6] error");
        assert_eq!(err.payload[0] as i8, ATTACK_ERR_PVP_PROTECTED);

        // Now test EBP CanYouGoThere LoS rejection against an enemy behind a solid wall at z = 0
        let mut bsp = CBsp {
            m_bLoaded: true,
            m_bLoadedEbp: true,
            bb_min: [-500, -500, -500],
            bb_max: [500, 500, 500],
            mCNNormal: vec![[0.0, 1.0, 0.0]],
            mNode: vec![
                _BSP_NODE::default(),
                _BSP_NODE {
                    f_normal_id: 0,
                    d: -10_000.0,
                    front: -2,
                    back: -1,
                    bb_min: [-500, -500, -500],
                    bb_max: [500, 500, 500],
                },
            ],
            mLeaf: vec![_BSP_LEAF::default(), _BSP_LEAF::default()],
            mCFVertex: vec![[0.0; 3], [-50.0, 0.0, 0.0], [50.0, 0.0, 0.0]],
            mCFLine: vec![
                _TOOL_COL_LINE::default(),
                _TOOL_COL_LINE {
                    attr: 0,
                    start_v: 1,
                    end_v: 2,
                    height: 30.0,
                    front: 0,
                    back: 0,
                },
            ],
            mCFLineId: vec![1],
            mCFLeaf: vec![
                _TOOL_COL_LEAF::default(),
                _TOOL_COL_LEAF {
                    start_id: 0,
                    line_num: 1,
                },
            ],
            ..Default::default()
        };
        bsp.SetCFNormal();
        sim.maps[0].m_Bsp = Arc::new(bsp);
        spawn_fighter(&mut sim, 2, 2, 2002, [0.0, 0.0, 20.0]); // Cora behind wall
        gate_out.clear();
        let req2 = _attack_gen_request_clzo {
            byID: 0,
            wIndex: 2,
            byAttPart: 0,
            wBulletSerial: 0xFFFF,
            wEffBulletSerial: 0xFFFF,
        };
        sim.pc_PlayAttack_Gen(0, &req2, &mut gate_out);
        assert_eq!(sim.players[2].m_dwHP, 100_000);
        let los_err = gate_out
            .iter()
            .filter_map(|c| c.frame_for_slot(0))
            .find(|f| (f.type0, f.type1) == (5, 6))
            .expect("blocked LoS must return [5, 6]");
        assert_eq!(los_err.payload[0] as i8, ATTACK_ERR_LINE_OF_SIGHT);
    }

    #[test]
    fn skill_and_force_attacks_enforce_cooldown_and_cost() {
        let mut sim = make_combat_world(WireMode::StatUncap32);
        spawn_fighter(&mut sim, 0, 0, 1001, [0.0, 0.0, 0.0]);
        spawn_fighter(&mut sim, 1, 2, 2002, [20.0, 0.0, 0.0]);
        let mut gate_out = Vec::new();

        let sk_req = _attack_skill_request_clzo {
            byID: 0,
            wIndex: 1,
            byEffectCode: 0,
            wSkillIndex: 3,
            wBulletSerial: 0xFFFF,
            zAreaPos: [20, 0],
            wConsumeItemSerial: [0xFFFF; 3],
            wEffBulletSerial: 0xFFFF,
        };
        sim.pc_PlayAttack_Skill(0, &sk_req, &mut gate_out);
        assert!(sim.players[0].m_dwFP < 10_000);
        assert!(sim.players[0].m_dwSP < 10_000);
        assert!(gate_out
            .iter()
            .filter_map(|c| c.frame_for_slot(0))
            .any(|f| (f.type0, f.type1) == (5, 8)));

        // Immediate repeat must be rejected by cooldown
        gate_out.clear();
        sim.pc_PlayAttack_Skill(0, &sk_req, &mut gate_out);
        let cd_err = gate_out
            .iter()
            .filter_map(|c| c.frame_for_slot(0))
            .find(|f| (f.type0, f.type1) == (5, 6))
            .expect("immediate recast must fail cooldown");
        assert_eq!(cd_err.payload[0] as i8, ATTACK_ERR_COOLDOWN);

        // Force attack
        gate_out.clear();
        let fr_req = _attack_force_request_clzo {
            byID: 0,
            wIndex: 1,
            zAreaPos: [20, 0],
            wForceSerial: 5,
            wConsumeItemSerial: [0xFFFF; 3],
            wEffBulletSerial: 0xFFFF,
        };
        sim.pc_PlayAttack_Force(0, &fr_req, &mut gate_out);
        assert!(gate_out
            .iter()
            .filter_map(|c| c.frame_for_slot(0))
            .any(|f| (f.type0, f.type1) == (5, 9)));
    }

    #[test]
    fn sfcont_apply_modify_expire_and_cancel_work_cleanly() {
        let mut sim = make_combat_world(WireMode::Vanilla415);
        spawn_fighter(&mut sim, 0, 0, 1001, [0.0, 0.0, 0.0]);
        let mut gate_out = Vec::new();

        assert!(sim.InsertSFContEffect(
            0,
            0,
            SF_CONT_CODE_ASSIST,
            1,
            12,
            5,
            60,
            1_000,
            0.25,
            0.10,
            false,
            &mut gate_out
        ));
        assert!((sim.players[0].calc_sfcont_modifiers().att_rate_mul - 1.25).abs() < 1e-5);
        assert!(gate_out
            .iter()
            .filter_map(|c| c.frame_for_slot(0))
            .any(|f| (f.type0, f.type1) == (17, 10)));

        // Cancel via [17, 110]
        gate_out.clear();
        sim.pc_EffectCancelRequest(
            0,
            &_effect_cancel_request_zocl {
                byContType: 1,
                byReserved: 0,
                wEffectCode: CalcEffectBit(1, 12),
                dwRawCode: 0,
            },
            &mut gate_out,
        );
        assert!((sim.players[0].calc_sfcont_modifiers().att_rate_mul - 1.0).abs() < 1e-5);
        assert!(gate_out
            .iter()
            .filter_map(|c| c.frame_for_slot(0))
            .any(|f| (f.type0, f.type1) == (17, 11)));

        // Re-insert and expire via UpdateSFCont_AllPlayers
        gate_out.clear();
        assert!(sim.InsertSFContEffect(
            0,
            0,
            SF_CONT_CODE_ASSIST,
            1,
            12,
            5,
            30,
            2_000,
            0.25,
            0.0,
            false,
            &mut gate_out
        ));
        gate_out.clear();
        sim.UpdateSFCont_AllPlayers(2_029, &mut gate_out);
        assert!(gate_out.is_empty());
        sim.UpdateSFCont_AllPlayers(2_030, &mut gate_out);
        assert!(gate_out
            .iter()
            .filter_map(|c| c.frame_for_slot(0))
            .any(|f| (f.type0, f.type1) == (17, 11)));
    }

    #[test]
    fn lethal_damage_triggers_die_broadcast_and_revival_restores_player() {
        let mut sim = make_combat_world(WireMode::StatUncap32);
        spawn_fighter(&mut sim, 0, 0, 1001, [0.0, 0.0, 0.0]);
        let mut gate_out = Vec::new();

        assert!(sim.apply_player_damage(0, 150_000, &mut gate_out));
        assert!(!sim.players[0].m_bLive);
        assert_eq!(sim.players[0].m_dwHP, 0);
        assert!(gate_out
            .iter()
            .filter_map(|c| c.frame_for_slot(0))
            .any(|f| (f.type0, f.type1) == (3, 23)));

        gate_out.clear();
        sim.pc_Revival(0, &mut gate_out);
        assert!(sim.players[0].m_bLive);
        assert_eq!(sim.players[0].m_dwHP, 50_000);
        assert!(gate_out
            .iter()
            .filter_map(|c| c.frame_for_slot(0))
            .any(|f| (f.type0, f.type1) == (3, 38)));
        assert!(gate_out
            .iter()
            .filter_map(|c| c.frame_for_slot(0))
            .any(|f| (f.type0, f.type1) == (11, 2)));
    }

    #[test]
    fn s2_l2_mastery_vitals_exp_levelup_class_change_and_death_exp_recovery() {
        let mut sim = make_combat_world(WireMode::Vanilla415);
        spawn_fighter(&mut sim, 0, 0, 1001, [0.0, 0.0, 0.0]);
        sim.players[0].m_byLevel = 1;
        sim.players[0].m_dExp = 0.0;
        sim.players[0].m_StatCum = [0; 80];
        sim.players[0].recalc_max_vitals(None);
        let base_hp = sim.players[0].m_dwMaxHP;
        let base_fp = sim.players[0].m_dwMaxFP;
        let base_sp = sim.players[0].m_dwMaxSP;

        // L2: raising mastery PT must increase weighted max HP/FP/SP
        sim.players[0].m_byLevel = 30;
        sim.players[0].m_StatCum[0] = 20_000;
        sim.players[0].m_StatCum[3] = 20_000;
        sim.players[0].m_StatCum[5] = 20_000;
        sim.players[0].recalc_max_vitals(None);
        assert!(sim.players[0].m_dwMaxHP > base_hp);
        assert!(sim.players[0].m_dwMaxFP > base_fp);
        assert!(sim.players[0].m_dwMaxSP > base_sp);
        assert!(sim.players[0].m_dwMaxHP > CPlayer::_CalcMaxHP(30, 1));

        // EXP + level-up + mob level-diff multiplier
        let mut gate_out = Vec::new();
        assert!(mob_level_diff_exp_multiplier(30, 10) < 0.5);
        assert!(mob_level_diff_exp_multiplier(30, 40) > 1.1);
        let req = exp_required_for_level(30);
        sim.grant_exp_and_check_levelup(0, req + 50.0, 30, &mut gate_out);
        assert_eq!(sim.players[0].m_byLevel, 31);
        assert!(gate_out.iter().filter_map(|c| c.frame_for_slot(0)).any(|f| (f.type0, f.type1) == (11, 1)));
        assert!(gate_out.iter().filter_map(|c| c.frame_for_slot(0)).any(|f| (f.type0, f.type1) == (11, 3)));
        assert!(gate_out.iter().filter_map(|c| c.frame_for_slot(0)).any(|f| (f.type0, f.type1) == (11, 13)));

        // Class select (lv >= 30), init class cost, init class reset
        gate_out.clear();
        sim.pc_SelectClassRequest(0, &4u16.to_le_bytes(), &mut gate_out);
        assert_eq!(sim.players[0].m_wClassRecordIndex, 4);
        assert!(gate_out.iter().filter_map(|c| c.frame_for_slot(0)).any(|f| (f.type0, f.type1) == (11, 7) && f.payload[0] == 0));

        gate_out.clear();
        sim.pc_InitClassCostRequest(0, &mut gate_out);
        assert!(gate_out.iter().filter_map(|c| c.frame_for_slot(0)).any(|f| (f.type0, f.type1) == (11, 27)));
        sim.players[0].m_dwDalant = 500_000;
        gate_out.clear();
        sim.pc_InitClassRequest(0, &mut gate_out);
        assert_eq!(sim.players[0].m_szClassCode, "BWB0");
        assert!(gate_out.iter().filter_map(|c| c.frame_for_slot(0)).any(|f| (f.type0, f.type1) == (11, 25) && f.payload[0] == 0));

        // Death EXP loss & recovery capsule ([7, 26] -> [7, 27])
        sim.players[0].m_dExp = 5_000.0;
        gate_out.clear();
        assert!(sim.apply_player_damage(0, sim.players[0].m_dwHP + 100, &mut gate_out));
        assert!(sim.players[0].m_dLossExp > 0.0);
        assert!(sim.players[0].m_dExp < 5_000.0);
        sim.pc_Revival(0, &mut gate_out);
        gate_out.clear();
        sim.pc_UseRecoverLossExpItemRequest(0, &mut gate_out);
        assert_eq!(sim.players[0].m_dLossExp, 0.0);
        assert!((sim.players[0].m_dExp - 5_000.0).abs() < 1e-3);
    }

    #[test]
    fn live_bug2_force_cast_resolves_force_item_to_force_dat_and_assist_category() {
        // Build minimal synthetic ForceItem.dat (452B) + force.dat (1088B):
        // ForceItem[5] has m_strForce_Codekey = "fr_vel" at offset 304 -> force.dat index 1 (NOT 0 = "fr_dark").
        let mut force_item_bytes = Vec::new();
        force_item_bytes.extend_from_slice(&6u32.to_le_bytes()); // record_count = 6
        force_item_bytes.extend_from_slice(&1u32.to_le_bytes()); // col_count
        force_item_bytes.extend_from_slice(&452u32.to_le_bytes()); // record_size = 452
        for i in 0..6u32 {
            let mut row = vec![0u8; 452];
            row[0..4].copy_from_slice(&i.to_le_bytes());
            let code = format!("fc_it{i}");
            row[4..4 + code.len()].copy_from_slice(code.as_bytes());
            if i == 5 {
                row[304..310].copy_from_slice(b"fr_vel");
            }
            force_item_bytes.extend_from_slice(&row);
        }

        let mut force_eff_bytes = Vec::new();
        force_eff_bytes.extend_from_slice(&2u32.to_le_bytes()); // record_count = 2
        force_eff_bytes.extend_from_slice(&1u32.to_le_bytes()); // col_count
        force_eff_bytes.extend_from_slice(&1088u32.to_le_bytes()); // record_size = 1088
        for (i, name, cont_type) in [(0u32, "fr_drk", 0i32), (1u32, "fr_vel", 1i32)] {
            let mut row = vec![0u8; 1088];
            row[0..4].copy_from_slice(&i.to_le_bytes());
            row[4..4 + name.len()].copy_from_slice(name.as_bytes());
            row[344..348].copy_from_slice(&1i32.to_le_bytes()); // m_bEnable
            row[624..628].copy_from_slice(&10i32.to_le_bytes()); // m_nNeedFP
            row[868..872].copy_from_slice(&cont_type.to_le_bytes()); // m_nContEffectType
            row[1056..1060].copy_from_slice(&120i32.to_le_bytes()); // m_nContEffectSec[0]
            force_eff_bytes.extend_from_slice(&row);
        }

        let mut tables = zs_data::tables::GameDataTables::default();
        tables.m_tblItemData[15] = zs_data::CRecordData::LoadRecordData_FromBytes(
            "ForceItem.dat",
            &force_item_bytes,
            Some(452),
        )
        .expect("valid ForceItem.dat");
        tables.m_tblEffectData[1] = zs_data::CRecordData::LoadRecordData_FromBytes(
            "force.dat",
            &force_eff_bytes,
            Some(1088),
        )
        .expect("valid force.dat");

        assert_eq!(tables.resolve_force_effect_index_from_item(5), Some(1));

        let mut sim = make_combat_world(WireMode::StatUncap32);
        sim.data_tables = Some(std::sync::Arc::new(tables));
        spawn_fighter(&mut sim, 0, 2, 2001, [0.0, 0.0, 0.0]); // Cora Male
        sim.users[0].m_bActive = true;

        // Place ForceItem[5] ("Velocity") in m_dbForce with item serial 0 (would previously hit force.dat[0] = "Dark"!)
        let reaver = crate::inventory::_STORAGE_LIST_db_con {
            m_bLoad: true,
            m_byTableCode: 15,
            m_wItemIndex: 5,
            m_wSerial: 10,
            ..Default::default()
        };
        sim.players[0].m_dbForce.m_pStorageList[0] = reaver;

        let mut gate_out = Vec::new();
        sim.pc_ForceRequest(
            0,
            &_force_request_clzo {
                wForceSerial: 10,
                idDst: zs_protocol::combat_wire::_CHRID {
                    byID: 0,
                    wIndex: 0,
                    dwSerial: 2001,
                },
                wConsumeItemSerial: [0xFFFF; 3],
                byAttackSerial: 0,
            },
            1_000,
            &mut gate_out,
        );

        // Must land in SF_CONT_CODE_ASSIST (1) with wEffectIndex == 1 ("fr_vel"), NOT 0 ("fr_drk")
        let slot = &sim.players[0].m_SFCont[SF_CONT_CODE_ASSIST][0];
        assert!(slot.m_bExist);
        assert_eq!(slot.m_wEffectIndex, 1);
        assert!(!sim.players[0].m_SFCont[SF_CONT_CODE_DAMAGE][0].m_bExist);
    }

    #[test]
    fn cora_force_0based_serials_zero_shift_and_right_click_buff_cancel() {
        // Native Cora Dark/Force rows:
        // FI[8] (icdms02, "8004") -> FD[4] ("8004", Vista / Broad Outlook)
        // FI[9] (icdms03, "8005") -> FD[5] ("8005", Velocity / Increase Speed)
        // FI[10] (icdhs01, "8006") -> FD[6] ("8006", Celerity)
        let mut fi = Vec::new();
        fi.extend_from_slice(&11u32.to_le_bytes());
        fi.extend_from_slice(&1u32.to_le_bytes());
        fi.extend_from_slice(&452u32.to_le_bytes());
        for i in 0u32..11 {
            let mut row = vec![0u8; 452];
            row[0..4].copy_from_slice(&i.to_le_bytes());
            let code = match i {
                8 => "icdms02",
                9 => "icdms03",
                10 => "icdhs01",
                _ => "fc_pad",
            };
            row[4..4 + code.len()].copy_from_slice(code.as_bytes());
            if let Some(key) = match i {
                8 => Some(b"8004"),
                9 => Some(b"8005"),
                10 => Some(b"8006"),
                _ => None,
            } {
                row[304..308].copy_from_slice(key);
            }
            fi.extend_from_slice(&row);
        }

        let mut fd = Vec::new();
        fd.extend_from_slice(&7u32.to_le_bytes());
        fd.extend_from_slice(&1u32.to_le_bytes());
        fd.extend_from_slice(&1088u32.to_le_bytes());
        for i in 0u32..7 {
            let mut row = vec![0u8; 1088];
            row[0..4].copy_from_slice(&i.to_le_bytes());
            let key = match i {
                4 => "8004",
                5 => "8005",
                6 => "8006",
                _ => "0000",
            };
            row[4..4 + key.len()].copy_from_slice(key.as_bytes());
            row[344..348].copy_from_slice(&1i32.to_le_bytes()); // m_bEnable
            row[624..628].copy_from_slice(&10i32.to_le_bytes()); // m_nNeedFP
            row[868..872].copy_from_slice(&1i32.to_le_bytes()); // m_nContEffectType = Assist
            row[1056..1060].copy_from_slice(&120i32.to_le_bytes()); // m_nContEffectSec[0]
            fd.extend_from_slice(&row);
        }

        let mut tables = zs_data::tables::GameDataTables::default();
        tables.m_tblItemData[15] =
            zs_data::CRecordData::LoadRecordData_FromBytes("ForceItem.dat", &fi, Some(452))
                .expect("ForceItem.dat");
        tables.m_tblEffectData[1] =
            zs_data::CRecordData::LoadRecordData_FromBytes("force.dat", &fd, Some(1088))
                .expect("force.dat");

        let mut sim = make_combat_world(WireMode::StatUncap32);
        sim.data_tables = Some(std::sync::Arc::new(tables));
        spawn_fighter(&mut sim, 0, 2, 2001, [0.0, 0.0, 0.0]); // Cora Male
        sim.users[0].m_bActive = true;

        // Populate 1 equipped weapon + 1 inven potion + 3 force reavers (Vista, Velocity, Celerity)
        // and run native AppointSerialStorageItem() -> 0-based sequential serials:
        // equip=0, inven=1, Force[0](Vista)=2, Force[1](Velocity)=3, Force[2](Celerity)=4
        sim.players[0].m_dbEquip.m_pStorageList[6] = crate::inventory::_STORAGE_LIST_db_con {
            m_bLoad: true,
            m_byStorageIndex: 6,
            m_byTableCode: 6,
            m_wItemIndex: 1,
            m_wSerial: crate::inventory::INVALID_ITEM_SERIAL,
            ..Default::default()
        };
        sim.players[0].m_dbInven.m_pStorageList[0] = crate::inventory::_STORAGE_LIST_db_con {
            m_bLoad: true,
            m_byStorageIndex: 0,
            m_byTableCode: 13,
            m_wItemIndex: 1,
            m_dwDur: 200,
            m_wSerial: crate::inventory::INVALID_ITEM_SERIAL,
            ..Default::default()
        };
        for (slot_i, fi_idx) in [(0usize, 8u16), (1, 9), (2, 10)] {
            sim.players[0].m_dbForce.m_pStorageList[slot_i] =
                crate::inventory::_STORAGE_LIST_db_con {
                    m_bLoad: true,
                    m_byStorageIndex: slot_i as u8,
                    m_byTableCode: 15,
                    m_wItemIndex: fi_idx,
                    m_wSerial: crate::inventory::INVALID_ITEM_SERIAL,
                    ..Default::default()
                };
        }
        sim.players[0].m_wNextItemSerial = 0;
        sim.players[0].AppointSerialStorageItem();

        assert_eq!(sim.players[0].m_dbEquip.m_pStorageList[6].m_wSerial, 0);
        assert!(sim.players[0].m_dbEquip.GetPtrFromSerial(0).is_some());
        assert_eq!(sim.players[0].m_dbInven.m_pStorageList[0].m_wSerial, 1);
        assert_eq!(sim.players[0].m_dbForce.m_pStorageList[0].m_wSerial, 2); // Vista (FI[8])
        assert_eq!(sim.players[0].m_dbForce.m_pStorageList[1].m_wSerial, 3); // Velocity (FI[9])
        assert_eq!(sim.players[0].m_dbForce.m_pStorageList[2].m_wSerial, 4); // Celerity (FI[10])

        let dst = zs_protocol::combat_wire::_CHRID {
            byID: 0,
            wIndex: 0,
            dwSerial: 2001,
        };

        // 1. Cast Velocity (client-assigned 0-based serial 3) -> [17, 10] must carry wEffectIndex == 5 (FD[5])
        let mut gate_out = Vec::new();
        sim.pc_ForceRequest(
            0,
            &_force_request_clzo {
                wForceSerial: 3,
                idDst: dst,
                wConsumeItemSerial: [0xFFFF; 3],
                byAttackSerial: 1,
            },
            1_000,
            &mut gate_out,
        );
        let add_vel = gate_out
            .iter()
            .find_map(|c| c.frame_for_slot(0).filter(|f| (f.type0, f.type1) == (17, 10)))
            .expect("expected [17, 10] effect_add_inform for Velocity");
        let vel_eff_code = u16::from_le_bytes([add_vel.payload[1], add_vel.payload[2]]);
        assert_eq!(vel_eff_code & 0x0FFF, 5, "Velocity must emit FD[5], not shifted +1");
        assert_eq!(sim.players[0].m_SFCont[SF_CONT_CODE_ASSIST][0].m_wEffectIndex, 5);

        // 2. Cast Celerity (client-assigned 0-based serial 4) -> [17, 10] must carry wEffectIndex == 6 (FD[6])
        gate_out.clear();
        sim.pc_ForceRequest(
            0,
            &_force_request_clzo {
                wForceSerial: 4,
                idDst: dst,
                wConsumeItemSerial: [0xFFFF; 3],
                byAttackSerial: 2,
            },
            2_000,
            &mut gate_out,
        );
        let add_cel = gate_out
            .iter()
            .find_map(|c| c.frame_for_slot(0).filter(|f| (f.type0, f.type1) == (17, 10)))
            .expect("expected [17, 10] effect_add_inform for Celerity");
        let cel_eff_code = u16::from_le_bytes([add_cel.payload[1], add_cel.payload[2]]);
        assert_eq!(cel_eff_code & 0x0FFF, 6, "Celerity must emit FD[6], not shifted +1");

        // 3. Right-click cancel Velocity via Synaptix.dll [17, 110] carrying hex m_strCode 0x8005
        gate_out.clear();
        let mut auth_out = Vec::new();
        let mut dqs_out = Vec::new();
        let cancel_frame = zs_protocol::stat_uncap::_effect_cancel_request_zocl {
            byContType: SF_CONT_CODE_ASSIST as u8,
            byReserved: 0,
            wEffectCode: 0x8005,
            dwRawCode: 0x8005,
        }
        .encode();
        sim.ClientLineAnalysis(
            0,
            [127, 0, 0, 1],
            &cancel_frame,
            &mut gate_out,
            &mut auth_out,
            &mut dqs_out,
        );
        assert!(
            !sim.players[0].m_SFCont[SF_CONT_CODE_ASSIST][0].m_bExist,
            "Velocity buff slot must be cleared by [17, 110]"
        );
        assert!(
            sim.players[0].m_SFCont[SF_CONT_CODE_ASSIST][1].m_bExist,
            "Celerity buff slot must remain active"
        );
        let rem_frame = gate_out
            .iter()
            .find_map(|c| c.frame_for_slot(0).filter(|f| (f.type0, f.type1) == (17, 11)))
            .expect("expected [17, 11] effect_remove_inform after right-click cancel");
        let rem_eff_code = u16::from_le_bytes([rem_frame.payload[0], rem_frame.payload[1]]);
        assert_eq!(rem_eff_code & 0x0FFF, 5);
    }

    #[test]
    fn playtest_bugs_3_4_5_gm_velocity_casts_lv7_boosts_speed_emits_result_expires_and_recasts() {
        let mut sim = make_combat_world(WireMode::Vanilla415);
        spawn_fighter(&mut sim, 0, 0, 3001, [0.0, 0.0, 0.0]);
        sim.users[0].m_bActive = true;

        // Build synthetic ForceItem.dat (row 0 -> code "8005") and force.dat (row 5 -> Velocity)
        let mut fi_raw = Vec::new();
        fi_raw.extend_from_slice(&1u32.to_le_bytes());
        fi_raw.extend_from_slice(&1u32.to_le_bytes());
        fi_raw.extend_from_slice(&372u32.to_le_bytes());
        let mut fi_row = vec![0u8; 372];
        fi_row[4..11].copy_from_slice(b"ifvel01");
        fi_row[304..308].copy_from_slice(b"8005");
        fi_raw.extend_from_slice(&fi_row);

        let mut fd_raw = Vec::new();
        fd_raw.extend_from_slice(&6u32.to_le_bytes());
        fd_raw.extend_from_slice(&1u32.to_le_bytes());
        fd_raw.extend_from_slice(&1088u32.to_le_bytes());
        for i in 0u32..6 {
            let mut row = vec![0u8; 1088];
            row[0..4].copy_from_slice(&i.to_le_bytes());
            if i == 5 {
                row[4..8].copy_from_slice(b"8005");
                row[624..628].copy_from_slice(&60i32.to_le_bytes()); // m_nNeedFP
                row[868..872].copy_from_slice(&1i32.to_le_bytes()); // m_nContEffectType = ASSIST
                // param[0] @ 876: code=1 (EFF_PLUS), idx=20 (MOVE_SPEED), vals=[1.0..2.0]
                row[876..880].copy_from_slice(&1i32.to_le_bytes());
                row[880..884].copy_from_slice(&20i32.to_le_bytes());
                let speeds = [1.0f32, 1.0, 1.2, 1.4, 1.6, 1.8, 2.0];
                for (k, sp) in speeds.iter().enumerate() {
                    row[884 + k * 4..888 + k * 4].copy_from_slice(&sp.to_le_bytes());
                }
                let durs = [90i32, 140, 210, 320, 480, 720, 1080];
                for (k, d) in durs.iter().enumerate() {
                    row[1056 + k * 4..1060 + k * 4].copy_from_slice(&d.to_le_bytes());
                }
            }
            fd_raw.extend_from_slice(&row);
        }

        let mut tables = zs_data::GameDataTables::default();
        tables.m_tblItemData[15] = zs_data::CRecordData::LoadRecordData_FromBytes(
            "ForceItem.dat",
            &fi_raw,
            None,
        )
        .expect("ForceItem");
        tables.m_tblEffectData[1] = zs_data::CRecordData::LoadRecordData_FromBytes(
            "force.dat",
            &fd_raw,
            Some(1088),
        )
        .expect("force.dat");
        sim.data_tables = Some(Arc::new(tables));

        // Give GM-maxed Velocity reaver (m_dwDur = 0x00FF_FFFF -> GetSFLevel == 7)
        sim.players[0].m_dbForce.m_pStorageList[0] = crate::inventory::_STORAGE_LIST_db_con {
            m_bLoad: true,
            m_byStorageIndex: 0,
            m_byTableCode: 15,
            m_wItemIndex: 0,
            m_dwDur: 0x00FF_FFFF,
            m_wSerial: 7,
            ..Default::default()
        };
        let dst = zs_protocol::combat_wire::_CHRID {
            byID: 0,
            wIndex: 0,
            dwSerial: 3001,
        };
        let req = _force_request_clzo {
            wForceSerial: 7,
            idDst: dst,
            wConsumeItemSerial: [0xFFFF; 3],
            byAttackSerial: 1,
        };

        // 1. Cast Velocity -> Lv 7, 1080s, [17, 2] result + [17, 10] add + calc_add_speed == +200
        let mut gate_out = Vec::new();
        sim.pc_ForceRequest(0, &req, 1_000, &mut gate_out);
        assert!(
            gate_out.iter().any(|c| c.frame_for_slot(0).is_some_and(|f| (f.type0, f.type1) == (17, 2) && f.payload[0] == 0)),
            "must emit [17, 2] _force_result_one_zocl with err=0"
        );
        let add = gate_out
            .iter()
            .find_map(|c| c.frame_for_slot(0).filter(|f| (f.type0, f.type1) == (17, 10)))
            .expect("must emit [17, 10] effect_add_inform");
        assert_eq!(add.payload[0], 7, "GM Velocity must cast as Lv 7");
        let dur_wire = u16::from_le_bytes([add.payload[3], add.payload[4]]);
        assert_eq!(dur_wire, 1080, "Velocity Lv 7 duration must be 1080s");
        assert_eq!(sim.players[0].calc_add_speed(), 200, "Velocity Lv 7 must add +200 (2.00) speed");

        // 2. Expire Velocity via UpdateSFCont_AllPlayers -> emits [17, 11] and resets speed to 0
        gate_out.clear();
        sim.UpdateSFCont_AllPlayers(2_080, &mut gate_out);
        assert!(
            gate_out.iter().any(|c| c.frame_for_slot(0).is_some_and(|f| (f.type0, f.type1) == (17, 11))),
            "expired buff must emit [17, 11]"
        );
        assert_eq!(sim.players[0].calc_add_speed(), 0);

        // 3. Recast immediately after expiry -> succeeds with fresh [17, 2] + [17, 10] and +200 speed
        gate_out.clear();
        sim.pc_ForceRequest(0, &req, 2_085, &mut gate_out);
        assert!(
            gate_out.iter().any(|c| c.frame_for_slot(0).is_some_and(|f| (f.type0, f.type1) == (17, 2) && f.payload[0] == 0)),
            "recast after expiry must emit [17, 2] err=0"
        );
        assert_eq!(sim.players[0].calc_add_speed(), 200);

        // 4. Skill & ClassSkill requests must always emit [17, 5] and [17, 8]
        let sk_req = _class_skill_request_clzo {
            wSkillIndex: 1,
            idDst: dst,
            wConsumeItemSerial: [0xFFFF; 3],
            byAttackSerial: 2,
        };
        gate_out.clear();
        sim.pc_SkillRequest(0, 0, &sk_req, 2_090, &mut gate_out);
        assert!(gate_out.iter().any(|c| c.frame_for_slot(0).is_some_and(|f| (f.type0, f.type1) == (17, 5) && f.payload[0] == 0)));
        gate_out.clear();
        sim.pc_SkillRequest(0, 2, &sk_req, 2_095, &mut gate_out);
        assert!(gate_out.iter().any(|c| c.frame_for_slot(0).is_some_and(|f| (f.type0, f.type1) == (17, 8) && f.payload[0] == 0)));
    }

    #[test]
    fn batch2_equip_effects_set_item_check_and_booster_fly_speed() {
        // Synthetic UpperItem (0, 540B): code "iubwa04", equip_speed=1.2 (SP drain, NOT move speed!),
        // def_fc=25.0, eff1=(16, 0.2) (native EFF_RATE 0x0A: +20% Max HP), eff2=(29, 50.0) (all 4 resists, NOT speed)
        let mut upper_raw = Vec::new();
        upper_raw.extend_from_slice(&1u32.to_le_bytes());
        upper_raw.extend_from_slice(&1u32.to_le_bytes());
        upper_raw.extend_from_slice(&540u32.to_le_bytes());
        let mut urow = vec![0u8; 540];
        urow[0..4].copy_from_slice(&0u32.to_le_bytes());
        urow[4..11].copy_from_slice(b"iubwa04");
        urow[348..352].copy_from_slice(&1.2f32.to_le_bytes()); // m_fEquipSpeed (SP drain multiplier)
        urow[384..388].copy_from_slice(&25.0f32.to_le_bytes());
        urow[408..412].copy_from_slice(&16i32.to_le_bytes()); // native eff_code 16: Max HP rate
        urow[412..416].copy_from_slice(&0.2f32.to_le_bytes());
        urow[416..420].copy_from_slice(&29i32.to_le_bytes()); // native eff_code 29: all 4 resists
        urow[420..424].copy_from_slice(&50.0f32.to_le_bytes());
        urow[444..448].copy_from_slice(&1i32.to_le_bytes());
        upper_raw.extend_from_slice(&urow);

        // Synthetic CloakItem (7, 544B): code "ikbb001", eff1=(27, 10.0) (NOT move speed!), booster_speed=8.0 @ 540
        let mut cloak_raw = Vec::new();
        cloak_raw.extend_from_slice(&1u32.to_le_bytes());
        cloak_raw.extend_from_slice(&1u32.to_le_bytes());
        cloak_raw.extend_from_slice(&544u32.to_le_bytes());
        let mut crow = vec![0u8; 544];
        crow[0..4].copy_from_slice(&0u32.to_le_bytes());
        crow[4..11].copy_from_slice(b"ikbb001");
        crow[408..412].copy_from_slice(&27i32.to_le_bytes()); // native EFF_PLUS(0x25), NOT move speed
        crow[412..416].copy_from_slice(&10.0f32.to_le_bytes());
        crow[444..448].copy_from_slice(&1i32.to_le_bytes());
        crow[540..544].copy_from_slice(&8.0f32.to_le_bytes());
        cloak_raw.extend_from_slice(&crow);

        // Synthetic SetItemEff.dat (1028B): 1-piece rule "0102" -> eff1=(6, 0.25) (+25% Atk), eff2=(12, 0.5) (+0.5 speed)
        let mut set_raw = Vec::new();
        set_raw.extend_from_slice(&1u32.to_le_bytes());
        set_raw.extend_from_slice(&1u32.to_le_bytes());
        set_raw.extend_from_slice(&1028u32.to_le_bytes());
        let mut srow = vec![0u8; 1028];
        srow[0..4].copy_from_slice(&0u32.to_le_bytes());
        srow[4..11].copy_from_slice(b"setwb01");
        srow[196..203].copy_from_slice(b"iubwa04"); // upper slot (132 + 64)
        srow[900..904].copy_from_slice(b"0102"); // 1 piece -> 2 effects
        srow[964..968].copy_from_slice(&6i32.to_le_bytes()); // native eff_code 6: All Attack rate %
        srow[968..972].copy_from_slice(&0.25f32.to_le_bytes()); // +25% atk
        srow[972..976].copy_from_slice(&12i32.to_le_bytes()); // native eff_code 12: EFF_PLUS(0x14) move speed
        srow[976..980].copy_from_slice(&0.5f32.to_le_bytes()); // +0.5 move speed -> +50 nAddSpeed
        set_raw.extend_from_slice(&srow);

        let mut tables = zs_data::tables::GameDataTables::default();
        tables.m_tblItemData[0] = zs_data::CRecordData::LoadRecordData_FromBytes("UpperItem.dat", &upper_raw, Some(540))
            .expect("valid UpperItem.dat");
        tables.m_tblItemData[7] = zs_data::CRecordData::LoadRecordData_FromBytes("CloakItem.dat", &cloak_raw, Some(544))
            .expect("valid CloakItem.dat");
        tables.m_tblSetItemEff = Some(
            zs_data::CRecordData::LoadRecordData_FromBytes("SetItemEff.dat", &set_raw, Some(1028))
                .expect("valid SetItemEff.dat"),
        );

        let mut sim = make_combat_world(WireMode::Vanilla415);
        sim.data_tables = Some(std::sync::Arc::new(tables));
        spawn_fighter(&mut sim, 0, 0, 4001, [0.0, 0.0, 0.0]);
        sim.players[0].recalc_max_vitals(sim.data_tables.as_deref());
        let base_hp = sim.players[0].m_dwMaxHP;
        let (base_atk, _, _, _) = sim.players[0].base_attack_profile(sim.data_tables.as_deref());
        let base_def = sim.players[0].base_defense_power();
        assert_eq!(sim.players[0].calc_add_speed(), 0);

        // Equip UpperItem[0] + CloakItem[0]
        sim.players[0].m_dbEquip.m_pStorageList[0] = crate::inventory::_STORAGE_LIST_db_con {
            m_bLoad: true,
            m_byStorageIndex: 0,
            m_byTableCode: 0,
            m_wItemIndex: 0,
            m_wSerial: 1,
            ..Default::default()
        };
        sim.players[0].m_dbEquip.m_pStorageList[7] = crate::inventory::_STORAGE_LIST_db_con {
            m_bLoad: true,
            m_byStorageIndex: 7,
            m_byTableCode: 7,
            m_wItemIndex: 0,
            m_wSerial: 2,
            ..Default::default()
        };

        let mut gate_out = Vec::new();
        sim.refresh_vitals_after_equip_change(0, &mut gate_out);
        assert!(sim.players[0].m_dwMaxHP > base_hp);
        assert!(gate_out.iter().any(|c| c.frame_for_slot(0).is_some_and(|f| (f.type0, f.type1) == (11, 3))));
        assert!(sim.players[0].base_defense_power() > base_def);
        let (boosted_atk, _, _, _) = sim.players[0].base_attack_profile(sim.data_tables.as_deref());
        assert!(boosted_atk > base_atk, "SetItemEff.dat eff_code=6 (+25% atk) must apply");
        // Only eff_code=12 (+0.5 -> +50) contributes to ground nAddSpeed; equip_speed=1.2, eff_code=27, eff_code=29 must NOT.
        assert_eq!(sim.players[0].calc_add_speed(), 50);
        assert_eq!(sim.players[0].m_fEquipTolBonus, [50.0, 50.0, 50.0, 50.0]);

        // Duplicate ring slots (ring1 = ring2 = "iibda01") must consume each equipped copy once
        let mut dup_slots: [String; 12] = std::array::from_fn(|_| "-1".to_string());
        dup_slots[9] = "iibda01".to_string();
        dup_slots[10] = "iibda01".to_string();
        assert_eq!(count_matched_set_pieces(&dup_slots, &["iibda01".to_string()]), 1);
        assert_eq!(
            count_matched_set_pieces(&dup_slots, &["iibda01".to_string(), "iibda01".to_string()]),
            2
        );

        // Native CPlayer::GetAddSpeed: fly mode (m_byMoveType == 2) with booster returns booster_speed * 100 (800), NOT 850
        sim.players[0].m_byMoveType = 2;
        assert_eq!(sim.players[0].calc_add_speed(), 800);
        assert_ne!(sim.players[0].compute_state_flag() & zs_protocol::move_wire::STATE_FLAG_FLY, 0);

        // [7, 45] SetItemCheckRequest -> [7, 46] byResult == 0, bySetEffectNum == 2
        gate_out.clear();
        sim.pc_SetItemCheckRequest(
            0,
            &zs_protocol::item_wire::_set_item_check_request_clzo {
                bSet: 1,
                dwSetIndex: 0,
                bySetItemNum: 1,
                bySetEffectNum: 2,
            },
            &mut gate_out,
        );
        let res = gate_out
            .iter()
            .find_map(|c| c.frame_for_slot(0).filter(|f| (f.type0, f.type1) == (7, 46)))
            .expect("expected [7, 46] set_item_check_result");
        assert_eq!(res.payload[0], 0);
        assert_eq!(res.payload[5], 2);

        // Unequip UpperItem -> bonuses revert cleanly
        sim.players[0].m_dbEquip.m_pStorageList[0] = crate::inventory::_STORAGE_LIST_db_con::default();
        sim.players[0].m_byMoveType = 1;
        sim.refresh_vitals_after_equip_change(0, &mut gate_out);
        assert_eq!(sim.players[0].m_dwMaxHP, base_hp);
        assert_eq!(sim.players[0].calc_add_speed(), 0);
    }
}
