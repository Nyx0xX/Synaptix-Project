//! Random numbers, continuous effect slots, item sets and the cloak booster.
//!
//! Native provenance (`ZoneServer_Regular_1_0_x64 (Default).exe.c`):
//! - `GetSFLevel` (`.c:46966`), `struct _sf_continous` (`.h:17885`)
//! - `CPlayer::GetAddSpeed` (`.c:60742`), `BreakCloakBooster` (`.c:60775`),
//!   `CEquipItemSFAgent::SetSFCont` (`.c:130752`)
//! - `pc_SetItemCheckRequest` (`.c:90011`), `CSetItemEffect::SetOnEffect` (`.c:313382`)
//!
//! Attacks are in `attack.rs`, `battle.rs` and `player_attack.rs`, skills and forces in
//! `effects.rs`, EXP, death and classes in `growth.rs`.

#![allow(non_snake_case, non_camel_case_types)]

use zs_data::GameDataTables;
use zs_protocol::combat_wire::{CalcEffectBit, _attack_error_result_zocl};
use zs_protocol::init_wire::float_to_short3;
use zs_protocol::move_wire::_player_move_zocl;
use zs_protocol::stat_uncap::_effect_cancel_request_zocl;
use zs_protocol::MAX_PLAYER;

use crate::battle::OBJ_ID_PLAYER;
use crate::effect_param::{plus, ContParam};
use crate::{CMainThread, CPlayer, ClientGateCommand};


/// Native `m_SFCont[2][8]` slot count per category (`.h:17885`, `UpdateSFCont` @ `0x14011B800`).
pub const MAX_SF_CONT_SLOTS: usize = 8;
/// Harmful / debuff continuous effect category (`m_SFCont[0]`, native `SF_CONT_CODE_DAMAGE = 0`).
pub const SF_CONT_CODE_DAMAGE: usize = 0;
/// Beneficial / buff continuous effect category (`m_SFCont[1]`, native `SF_CONT_CODE_ASSIST = 1`).
pub const SF_CONT_CODE_ASSIST: usize = 1;

/// `Skill.dat` row 47, code `AF1F1`: the Cloak Booster skill. Row 48 (`AF1F2`, Ride Mount) has the
/// same cloak flag, but SynaptixGuard's server module skips the fly state for it, and so do we.
pub const BOOSTER_SKILL_INDEX: u16 = 47;

#[inline]
pub(crate) fn is_booster_effect(exists: bool, effect_code: u8, effect_index: u16) -> bool {
    exists && effect_code == 0 && effect_index == BOOSTER_SKILL_INDEX
}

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
    /// Bonuses at the level of the cast.
    pub m_Params: Vec<ContParam>,
}

impl CPlayer {
    /// How many pieces of a set the player wears. Native: `CSetItemEffect::Check_EquipItem`
    /// (`.c:313550` area): 8 equipment and 7 embellishment slots.
    fn count_set_pieces(
        &self,
        tables: &zs_data::GameDataTables,
        set_def: &zs_data::m4_tables::SetItemEffSummary,
    ) -> usize {
        let codes: Vec<String> = self
            .m_dbEquip
            .m_pStorageList
            .iter()
            .take(8)
            .chain(self.m_dbEmbellish.m_pStorageList.iter())
            .filter(|s| s.m_bLoad)
            .filter_map(|s| tables.get_item_proto(s.m_byTableCode, s.m_wItemIndex))
            .map(|proto| proto.code.to_ascii_lowercase())
            .collect();
        count_matched_set_pieces(&set_def.slot_codes, &codes)
    }

    /// The sets that are switched on, with their `(m_nEffCode, m_fEffUnit)` pairs.
    pub(crate) fn active_sets(&self, tables: &GameDataTables) -> Vec<Vec<(i32, f32)>> {
        self.m_setCount
            .iter()
            .flatten()
            .filter_map(|on| {
                let def = tables.decode_set_item_eff(on.dwSetItem as usize)?;
                let count = usize::from(on.bySetEffectNum).min(def.eff_codes.len());
                Some((0..count).map(|i| (def.eff_codes[i], def.eff_units[i])).collect())
            })
            .collect()
    }

    /// Native: `CPlayer::GetAddSpeed` (`.c:60742`) in hundredths: the booster speed while flying
    /// with it, bonus 20 otherwise.
    pub fn calc_add_speed(&self) -> i16 {
        let bonus = if self.m_byMoveType == 2 && self.booster_effect_slot().is_some() {
            self.m_fBoosterSpeedBonus
        } else {
            self.m_EP.plus(plus::MOVE_SPEED)
        };
        (bonus * 100.0)
            .round()
            .clamp(f32::from(i16::MIN), f32::from(i16::MAX)) as i16
    }

    /// Native: `CPlayer::GetMoveSpeed` (`.c:57870`) of a character on foot.
    pub(crate) fn move_speed(&self, tables: Option<&GameDataTables>) -> f32 {
        // The carrier of the stone in a guild battle (`.c:57915`).
        if self.m_bCarryingGravityStone {
            return 3.0;
        }
        let row = tables
            .and_then(|t| t.player_character_row(self.m_byRaceCode))
            .unwrap_or_default();
        match self.m_byMoveType {
            0 => row.m_fMoveWalkRate,
            1 | 2 => row.m_fMoveRunRate + f32::from(self.calc_add_speed()) / 100.0,
            _ => 0.0,
        }
    }

    /// Empties the effect slots and the auras (death, reset).
    pub fn clear_all_sfcont(&mut self) {
        for list in self.m_SFCont.iter_mut().chain(self.m_SFContAura.iter_mut()) {
            list.fill(_sf_continous::default());
        }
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

/// One active set of a player. Native: `CSetItemEffect::m_setCount[6]`.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct SetOnInfo {
    pub dwSetItem: u32,
    pub bySetItemNum: u8,
    pub bySetEffectNum: u8,
}

/// Native `[7, 46]` result codes (`pc_SetItemCheckRequest`, `.c:90011`).
const SET_RESULT_ON: u8 = 0;
const SET_RESULT_OFF: u8 = 1;
const SET_RESULT_NO_SET: u8 = 2;
const SET_RESULT_MISSING_PIECES: u8 = 3;
const SET_RESULT_BAD_TIER: u8 = 4;
const SET_RESULT_NOT_ON: u8 = 6;
const SET_RESULT_CHANGED: u8 = 8;

/// `true` if the rule has exactly this `(pieces, effects)` pair.
fn set_rule_has_tier(eff_rule: &str, pieces: u8, effects: u8) -> bool {
    let wanted = format!("{pieces:02}{effects:02}");
    pieces > 0
        && eff_rule
            .trim()
            .as_bytes()
            .chunks_exact(4)
            .any(|pair| pair == wanted.as_bytes())
}

impl CMainThread {
    /// `[5, 6]`. Who was moving stands still after it, and the players around are told so with
    /// `[4, 30]` (`.c:71756-71763`, `.c:165333`).
    pub(crate) fn emit_attack_error(&mut self, slot: u16, code: i8, gate_out: &mut Vec<ClientGateCommand>) {
        tracing::debug!(slot, code, "attack rejected");
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _attack_error_result_zocl { sFailureCode: code }.encode(),
        });
        let idx = usize::from(slot);
        if self.players[idx].m_bMove {
            self.players[idx].m_bMove = false;
            let p = &self.players[idx];
            let mut body = vec![crate::battle::OBJ_ID_PLAYER];
            body.extend(p.m_dwAvatorSerial.to_le_bytes());
            let pos = zs_protocol::init_wire::float_to_short3(p.m_fCurPos);
            body.extend(pos.iter().flat_map(|v| v.to_le_bytes()));
            gate_out.push(ClientGateCommand::CircleReport {
                recipients: self.current_aoi_for_slot(slot),
                except_slot: Some(slot),
                frame: zs_protocol::frame::RfFrame::new(4, 30, body),
            });
        }
    }

    pub(crate) fn gather_combat_aoi(&self, slot: u16) -> zs_world::PlayerBitset {
        let idx = usize::from(slot);
        let mut aoi = zs_world::PlayerBitset::EMPTY;
        if idx >= MAX_PLAYER {
            return aoi;
        }
        let p = &self.players[idx];
        if let Some(map) = self.maps.get(usize::from(p.m_wMapIndex)) {
            if let Some((sx, sy, _)) = map.GetSectorIndex(p.m_fCurPos[0], p.m_fCurPos[2]) {
                let near = map.gather_aoi_players(sx, sy);
                aoi = self.keep_layer(usize::from(p.m_wMapIndex), p.m_wMapLayer, near);
            }
        }
        aoi = self.audience(slot, aoi);
        aoi.insert(slot);
        aoi
    }

    /// Native: `CPlayer::BreakCloakBooster` (`.c:60775`). Does nothing while no booster runs.
    /// SynaptixGuard hooks it to end a ride too.
    pub fn break_cloak_booster(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        self.dismount(slot, gate_out);
        let effect_slot = self
            .players
            .get(usize::from(slot))
            .and_then(CPlayer::booster_effect_slot);
        if let Some(effect_slot) = effect_slot {
            tracing::debug!(slot, "cloak booster ended early");
            self.remove_effect(OBJ_ID_PLAYER, slot, SF_CONT_CODE_ASSIST, effect_slot, false, gate_out);
        }
    }

    /// Native: `CEquipItemSFAgent::SetSFCont(7, NULL)` (`.c:130752`): back to running, and a new
    /// move packet so that everybody drops the booster speed at once.
    pub(crate) fn end_booster_flight(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let idx = usize::from(slot);
        self.players[idx].m_byMoveType = 1;
        self.SenseState(slot, gate_out);
        self.resend_move(slot, gate_out);
    }

    /// A moving player gets a new move packet, so everybody sees the new speed at once.
    pub(crate) fn resend_move(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let p = &self.players[usize::from(slot)];
        if !p.m_bMapIn || !p.m_bMove {
            return;
        }
        let frame = _player_move_zocl {
            dwSerial: p.m_dwAvatorSerial,
            zCur: float_to_short3(p.m_fCurPos),
            zTar: [p.m_fTarPos[0] as i16, p.m_fTarPos[2] as i16],
            nAddSpeed: p.calc_add_speed(),
            byDirect: p.m_byMoveDirect,
        }
        .encode();
        gate_out.push(ClientGateCommand::CircleReport {
            recipients: self.gather_combat_aoi(slot),
            except_slot: None,
            frame,
        });
    }

    /// SynaptixGuard `[17, 110]` right-click buff cancel (`_effect_cancel_request_zocl`).
    /// Only allows cancelling beneficial buffs (`SF_CONT_CODE_ASSIST = 1`).
    /// Like `SynaptixGuard/src/server/mods/RightClickBuff.cpp:156-291`: first every own effect and
    /// every aura by its exact code, then the same again by the low 12 bits.
    pub fn pc_EffectCancelRequest(
        &mut self,
        slot: u16,
        req: &_effect_cancel_request_zocl,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || req.byContType > 1 || req.byReserved != 0 {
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

        // Exact: the code of the effect, its low half, or the packed table index.
        let exact = |s: &_sf_continous| {
            let code = resolve_hex_code(s.m_byEffectCode, s.m_wEffectIndex);
            CalcEffectBit(u16::from(s.m_byEffectCode), s.m_wEffectIndex) == req_code
                || (dw_raw != 0 && code == dw_raw)
                || (code & 0xFFFF != 0 && (code & 0xFFFF) as u16 == req_code)
        };
        // Loose: the low 12 bits, with 0xF for any kind of effect.
        let loose = |s: &_sf_continous| {
            let code = resolve_hex_code(s.m_byEffectCode, s.m_wEffectIndex);
            let kind_fits = |kind: u32| req_eff == 0x000F || u32::from(req_eff) == kind;
            (code != 0 && (code & 0x0FFF) as u16 == req_idx && kind_fits((code >> 12) & 0x000F))
                || (s.m_wEffectIndex == req_idx && kind_fits(u32::from(s.m_byEffectCode)))
        };
        let me = &self.players[idx];
        let lists = [(false, &me.m_SFCont), (true, &me.m_SFContAura)];
        let find = |fits: &dyn Fn(&_sf_continous) -> bool| {
            lists.iter().find_map(|(aura, list)| {
                let at = list[SF_CONT_CODE_ASSIST].iter().position(|s| s.m_bExist && fits(s))?;
                Some((*aura, at))
            })
        };
        let matched = find(&exact).or_else(|| find(&loose));

        tracing::info!(
            slot,
            cont_type = req.byContType,
            effect_code = format_args!("{:#06x}", req_code),
            raw_code = format_args!("{:#010x}", dw_raw),
            matched_slot = ?matched,
            "RightClickBuff [17,110] received"
        );

        if let Some((aura, at)) = matched {
            self.remove_effect(OBJ_ID_PLAYER, slot, SF_CONT_CODE_ASSIST, at, aura, gate_out);
        }
    }

    /// Native: `CPlayer::pc_SetItemCheckRequest` (`[7, 45]` -> `[7, 46]` `_set_item_check_result_zocl`).
    /// (`.c:90011`, `CSetItemEffect::SetOnEffect` `.c:313382`).
    ///
    /// The client counts the pieces itself and asks after each equip change and once at login, so
    /// the server never sends `[7, 46]` on its own. The client acts on codes 0, 1 and 8 only
    /// (`sub_568250`). The PvP grade check (`IsEquipAbleGrade`) is missing: this server has no
    /// PvP grade yet.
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
        let set_def = self
            .data_tables
            .as_deref()
            .and_then(|t| t.decode_set_item_eff(req.dwSetIndex as usize));
        let p = &mut self.players[idx];
        let on_slot = p
            .m_setCount
            .iter()
            .position(|s| s.is_some_and(|s| s.dwSetItem == req.dwSetIndex));
        let wanted = SetOnInfo {
            dwSetItem: req.dwSetIndex,
            bySetItemNum: req.bySetItemNum,
            bySetEffectNum: req.bySetEffectNum,
        };
        let mut matched = 0;
        let result = match set_def {
            None => SET_RESULT_NO_SET,
            Some(_) if req.bSet == 0 => match on_slot {
                Some(i) if p.m_setCount[i] == Some(wanted) => {
                    p.m_setCount[i] = None;
                    SET_RESULT_OFF
                }
                _ => SET_RESULT_NOT_ON,
            },
            Some(def) => {
                matched = self
                    .data_tables
                    .as_deref()
                    .map_or(0, |t| p.count_set_pieces(t, &def));
                if matched < usize::from(req.bySetItemNum) {
                    SET_RESULT_MISSING_PIECES
                } else if !set_rule_has_tier(&def.eff_rule, req.bySetItemNum, req.bySetEffectNum) {
                    SET_RESULT_BAD_TIER
                } else if let Some(i) = on_slot {
                    if p.m_setCount[i] == Some(wanted) {
                        // Native answers 5 (`.c:313440`). The client ignores 5, but it also
                        // clears its own set list at every `[3, 2]` (login, gate, teleport,
                        // `sub_4189D0`) and asks again, so the tooltip would lose the effect.
                        // Code 0 is safe to repeat: the client removes the old count first.
                        SET_RESULT_ON
                    } else {
                        p.m_setCount[i] = Some(wanted);
                        SET_RESULT_CHANGED
                    }
                } else {
                    // Native ignores a failed attach when all six entries are in use.
                    if let Some(free) = p.m_setCount.iter_mut().find(|s| s.is_none()) {
                        *free = Some(wanted);
                    }
                    SET_RESULT_ON
                }
            }
        };
        tracing::info!(
            slot,
            set_index = req.dwSetIndex,
            on = req.bSet,
            pieces = req.bySetItemNum,
            matched_pieces = matched,
            active_eff_count = req.bySetEffectNum,
            reply_ret = result,
            "[7, 45] set effect request"
        );
        self.refresh_vitals_after_equip_change(slot, gate_out);
        let known = result != SET_RESULT_NO_SET;
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: zs_protocol::item_wire::_set_item_check_result_zocl {
                byResult: result,
                dwSetIndex: if known { req.dwSetIndex } else { 0 },
                bySetEffectNum: if known { req.bySetEffectNum } else { 0 },
            }
            .encode(),
        });
    }
}

#[cfg(test)]
#[path = "combat_tests.rs"]
mod tests;
