//! Milestone 7 (`M7`) Cora Animus (`CAnimus`) summon, AI FSM (follow/attack/heal),
//! EXP & leveling, damage/death, and AOI fan-out engine.
//!
//! Native provenance (`ZoneServer_Regular_1_0_x64 (Default).exe`, `ImageBase = 0x140000000`):
//! - `CPlayer::pc_AnimusRecallRequest` @ `0x1400946A0` (RVA `0x946A0`, `[22, 1]` -> `[22, 2]`)
//! - `CPlayer::pc_AnimusReturnRequest` @ `0x140094E10` (RVA `0x94E10`, `[22, 3]` -> `[22, 4]`)
//! - `CPlayer::pc_AnimusCommandRequest` @ `0x140094EA0` (RVA `0x94EA0`, `[22, 5]` -> `[22, 6]`)
//! - `CPlayer::pc_AnimusTargetRequest` @ `0x140094F20` (RVA `0x94F20`, `[22, 7]` -> `[22, 8]`)
//! - `CAnimus::Create` @ `0x1400DD5F0`, `Destroy` @ `0x1400DD910`, `Loop` @ `0x1400DD9A0`
//! - `CAnimus::Attack` @ `0x1400DADD0`, `Heal` @ `0x1400DC200`, `AlterExp` @ `0x1400DA790`
//! - `CAnimus::SetDamage` @ `0x1400DE1A0`, `SendMsg_Create` @ `0x1400DEC70` (`[3, 18]`),
//!   `SendMsg_Destroy` @ `0x1400DEDA0` (`[3, 26]`), `SendMsg_Move` @ `0x1400DEE50` (`[4, 7]`),
//!   `SendMsg_FixPosition` @ `0x1400DEF60` (`[4, 13]`)

#![allow(non_snake_case, non_camel_case_types)]

use zs_protocol::combat_wire::{_alter_hp_inform_zocl, _attack_gen_result_zocl};
use zs_protocol::init_wire::{float_to_short3, _animus_download_result_zocl_list};
use zs_protocol::monster_wire::OBJ_ID_MONSTER;
use zs_protocol::stat_uncap::_attack_dam_list_t_32;
use zs_protocol::summon_wire::{
    ANIMUS_CMD_ATTACK, ANIMUS_CMD_FOLLOW, ANIMUS_CMD_GUARD, ANIMUS_DESTROY_DIE,
    ANIMUS_DESTROY_RETURN, OBJ_ID_ANIMUS, _animus_command_inform_zocl,
    _animus_command_request_clzo, _animus_create_zocl, _animus_destroy_zocl,
    _animus_exp_inform_zocl, _animus_fixpositon_zocl, _animus_fp_inform_zocl,
    _animus_hp_inform_zocl, _animus_move_zocl, _animus_recall_request_clzo,
    _animus_recall_result_zocl, _animus_return_result_zocl, _animus_target_request_clzo,
    _animus_target_result_zocl,
};
use zs_protocol::MAX_PLAYER;

use crate::combat::{calc_gen_damage_params, GenDamageParams, SfContStatModifiers};
use crate::{CMainThread, ClientGateCommand};

/// Maximum Animus slots per Cora character (`_ANIMUS_DB_BASE::m_List[4]`).
pub const MAX_ANIMUS_PER_PLAYER: usize = 4;
/// Base serial prefix for live world `CAnimus` entities (`0x3000_0001..`).
pub const ANIMUS_SERIAL_BASE: u32 = 0x3000_0001;
/// Animus class index for Inanna (healer Animus).
pub const ANIMUS_CLASS_INANNA: u8 = 3;
/// Maximum Animus level in AoP 4.15.
pub const MAX_ANIMUS_LEVEL: u8 = 65;

/// Persistent Animus charm slot stored on `CPlayer::m_AnimusSlots[4]`.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct AnimusSlotState {
    pub m_bExist: bool,
    pub m_wItemSerial: u16,
    /// `0=Paimon, 1=Hecate, 2=Inanna (or 3), 3=Isis` — `-1` when empty.
    pub m_sItemIndex: i8,
    pub m_byClass: u8,
    pub m_byLevel: u8,
    pub m_dwExp: u64,
    pub m_dwHP: u32,
    pub m_dwMaxHP: u32,
    pub m_dwFP: u32,
    pub m_dwMaxFP: u32,
    pub m_byCsMethod: u8,
    pub m_dwT: u32,
}

impl Default for AnimusSlotState {
    fn default() -> Self {
        Self {
            m_bExist: false,
            m_wItemSerial: 0xFFFF,
            m_sItemIndex: -1,
            m_byClass: 0,
            m_byLevel: 1,
            m_dwExp: 0,
            m_dwHP: 0,
            m_dwMaxHP: 0,
            m_dwFP: 0,
            m_dwMaxFP: 0,
            m_byCsMethod: 0,
            m_dwT: 0,
        }
    }
}

impl AnimusSlotState {
    /// Creates an initialized level-1 Animus charm slot.
    pub fn new_charm(item_serial: u16, item_index: i8, animus_class: u8, level: u8) -> Self {
        let lv = level.clamp(1, MAX_ANIMUS_LEVEL);
        let max_hp = calc_animus_max_hp(lv, animus_class);
        let max_fp = calc_animus_max_fp(lv);
        Self {
            m_bExist: true,
            m_wItemSerial: item_serial,
            m_sItemIndex: item_index,
            m_byClass: animus_class,
            m_byLevel: lv,
            m_dwExp: exp_for_animus_level(lv),
            m_dwHP: max_hp,
            m_dwMaxHP: max_hp,
            m_dwFP: max_fp,
            m_dwMaxFP: max_fp,
            m_byCsMethod: 0,
            m_dwT: 0,
        }
    }

    /// Converts to `[3, 15]` `_animus_download_result_zocl_list` (`18B`).
    pub fn to_download_wire(&self) -> _animus_download_result_zocl_list {
        let packed_param = ((self.m_dwHP.min(0xFFFF)) << 16) | (self.m_dwFP.min(0xFFFF));
        _animus_download_result_zocl_list {
            sItemIndex: self.m_sItemIndex,
            dwExp: self.m_dwExp,
            dwParam: packed_param,
            byCsMethod: self.m_byCsMethod,
            dwT: self.m_dwT,
        }
    }
}

/// Active world `CAnimus` entity (1:1 indexed by master player slot `0..MAX_PLAYER`).
/// Native: `class CAnimus` (`.h:21420`, `Create` @ `0x1400DD5F0`, `Loop` @ `0x1400DD9A0`).
#[derive(Debug, Clone)]
pub struct CAnimus {
    pub m_wIndex: u16,
    pub m_bLive: bool,
    pub m_dwObjSerial: u32,
    pub m_wMasterSlot: u16,
    pub m_dwMasterSerial: u32,
    pub m_bySlotIndex: u8,
    pub m_wItemSerial: u16,
    pub m_wRecIndex: u16,
    pub m_byClass: u8,
    pub m_byLevel: u8,
    pub m_dwExp: u64,
    pub m_dwHP: u32,
    pub m_dwMaxHP: u32,
    pub m_dwFP: u32,
    pub m_dwMaxFP: u32,
    pub m_wMapIndex: u16,
    pub m_fCurPos: [f32; 3],
    pub m_byCommand: u8,
    pub m_target_obj_id: u8,
    pub m_target_slot: Option<u16>,
    pub m_target_serial: u32,
    pub m_u64NextActTick: u64,
    pub m_u64LastMoveTick: u64,
}

impl CAnimus {
    pub fn empty(slot: u16) -> Self {
        Self {
            m_wIndex: slot,
            m_bLive: false,
            m_dwObjSerial: 0,
            m_wMasterSlot: slot,
            m_dwMasterSerial: 0,
            m_bySlotIndex: 0xFF,
            m_wItemSerial: 0xFFFF,
            m_wRecIndex: 0,
            m_byClass: 0,
            m_byLevel: 1,
            m_dwExp: 0,
            m_dwHP: 0,
            m_dwMaxHP: 0,
            m_dwFP: 0,
            m_dwMaxFP: 0,
            m_wMapIndex: 0,
            m_fCurPos: [0.0; 3],
            m_byCommand: ANIMUS_CMD_FOLLOW,
            m_target_obj_id: 0xFF,
            m_target_slot: None,
            m_target_serial: 0,
            m_u64NextActTick: 0,
            m_u64LastMoveTick: 0,
        }
    }

    pub fn clear(&mut self) {
        let idx = self.m_wIndex;
        *self = Self::empty(idx);
    }
}

#[inline]
pub fn calc_animus_max_hp(level: u8, animus_class: u8) -> u32 {
    let lv = u32::from(level.max(1));
    let mul = match animus_class {
        0 => 220, // Paimon (tank)
        ANIMUS_CLASS_INANNA => 130,
        _ => 150, // Hecate / Isis
    };
    400u32.saturating_add(lv.saturating_mul(mul))
}

#[inline]
pub fn calc_animus_max_fp(level: u8) -> u32 {
    let lv = u32::from(level.max(1));
    200u32.saturating_add(lv.saturating_mul(60))
}

#[inline]
pub fn exp_for_animus_level(level: u8) -> u64 {
    let lv = u64::from(level.saturating_sub(1));
    lv.saturating_mul(lv).saturating_mul(250)
}

#[inline]
pub fn animus_level_from_exp(exp: u64) -> u8 {
    let mut lv = 1u8;
    while lv < MAX_ANIMUS_LEVEL && exp >= exp_for_animus_level(lv + 1) {
        lv += 1;
    }
    lv
}

#[inline]
fn dist_xz(a: [f32; 3], b: [f32; 3]) -> f32 {
    let dx = a[0] - b[0];
    let dz = a[2] - b[2];
    (dx * dx + dz * dz).sqrt()
}

impl CMainThread {
    /// Native: `CPlayer::pc_AnimusRecallRequest` @ `0x1400946A0` (`[22, 1]` -> `[22, 2]` + `[3, 18]`).
    pub fn pc_AnimusRecallRequest(
        &mut self,
        slot: u16,
        req: &_animus_recall_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bMapIn || !self.players[idx].m_bLive {
            return;
        }
        let wire_mode = self.cfg.wire_mode;
        // Cora race only (`race_index() == 1`)
        if self.players[idx].race_index() != 1 {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _animus_recall_result_zocl {
                    byResultCode: 1,
                    ..Default::default()
                }
                .encode_for_mode(wire_mode),
            });
            return;
        }
        if self.animus[idx].m_bLive {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _animus_recall_result_zocl {
                    byResultCode: 2,
                    ..Default::default()
                }
                .encode_for_mode(wire_mode),
            });
            return;
        }

        let target_item_serial = (req.dwAnimusItemSerial & 0xFFFF) as u16;
        let found_slot = self.players[idx]
            .m_AnimusSlots
            .iter()
            .position(|a| a.m_bExist && a.m_wItemSerial == target_item_serial);

        let Some(a_slot) = found_slot else {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _animus_recall_result_zocl {
                    byResultCode: 3,
                    ..Default::default()
                }
                .encode_for_mode(wire_mode),
            });
            return;
        };

        let summon_fp_cost = 20u32;
        if self.players[idx].m_dwFP < summon_fp_cost {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _animus_recall_result_zocl {
                    byResultCode: 4,
                    ..Default::default()
                }
                .encode_for_mode(wire_mode),
            });
            return;
        }
        self.players[idx].m_dwFP = self.players[idx].m_dwFP.saturating_sub(summon_fp_cost);
        let left_fp = self.players[idx].m_dwFP;
        let master_serial = self.players[idx].m_dwAvatorSerial;
        let map_idx = self.players[idx].m_wMapIndex;
        let mut spawn_pos = self.players[idx].m_fCurPos;
        spawn_pos[0] += 15.0;

        let charm = self.players[idx].m_AnimusSlots[a_slot];
        let hp = if charm.m_dwHP == 0 {
            charm.m_dwMaxHP.max(1)
        } else {
            charm.m_dwHP.min(charm.m_dwMaxHP.max(1))
        };
        let fp = charm.m_dwFP.min(charm.m_dwMaxFP.max(1));

        let serial = self.next_animus_serial;
        self.next_animus_serial = self
            .next_animus_serial
            .wrapping_add(1)
            .max(ANIMUS_SERIAL_BASE);

        self.animus[idx] = CAnimus {
            m_wIndex: slot,
            m_bLive: true,
            m_dwObjSerial: serial,
            m_wMasterSlot: slot,
            m_dwMasterSerial: master_serial,
            m_bySlotIndex: a_slot as u8,
            m_wItemSerial: charm.m_wItemSerial,
            m_wRecIndex: u16::from(charm.m_byClass),
            m_byClass: charm.m_byClass,
            m_byLevel: charm.m_byLevel.max(1),
            m_dwExp: charm.m_dwExp,
            m_dwHP: hp,
            m_dwMaxHP: charm.m_dwMaxHP.max(1),
            m_dwFP: fp,
            m_dwMaxFP: charm.m_dwMaxFP.max(1),
            m_wMapIndex: map_idx,
            m_fCurPos: spawn_pos,
            m_byCommand: ANIMUS_CMD_FOLLOW,
            m_target_obj_id: 0xFF,
            m_target_slot: None,
            m_target_serial: 0,
            m_u64NextActTick: self.tick_count.saturating_add(10),
            m_u64LastMoveTick: self.tick_count,
        };
        if !self.active_animus_slots.contains(&slot) {
            self.active_animus_slots.push(slot);
        }

        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _animus_recall_result_zocl {
                byResultCode: 0,
                dwAnimusSerial: serial,
                dwAnimusHP: hp,
                dwAnimusFP: fp,
                dwAnimusExp: charm.m_dwExp,
                dwLeftFP: left_fp,
            }
            .encode_for_mode(wire_mode),
        });

        let aoi = self.gather_entity_aoi(map_idx, spawn_pos, Some(slot));
        gate_out.push(ClientGateCommand::CircleReport {
            recipients: aoi,
            except_slot: None,
            frame: _animus_create_zocl {
                wIndex: slot,
                wRecIndex: u16::from(charm.m_byClass),
                dwSerial: serial,
                zPos: float_to_short3(spawn_pos),
                byLv: charm.m_byLevel.max(1),
                dwMasterSerial: master_serial,
            }
            .encode(),
        });
    }

    /// Native: `CPlayer::pc_AnimusReturnRequest` @ `0x140094E10` (`[22, 3]` -> `[22, 4]` + `[3, 26]`).
    pub fn pc_AnimusReturnRequest(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        self.despawn_animus(slot, ANIMUS_DESTROY_RETURN, gate_out);
    }

    /// Native: `CAnimus::Destroy` @ `0x1400DD910` + `SendMsg_Destroy` @ `0x1400DEDA0` (`[3, 26]`).
    pub fn despawn_animus(
        &mut self,
        slot: u16,
        destroy_code: u8,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.animus[idx].m_bLive {
            return;
        }
        let a = self.animus[idx].clone();
        // Sync current HP/FP/EXP/level back to player's persistent Animus slot.
        let a_slot = usize::from(a.m_bySlotIndex);
        if a_slot < MAX_ANIMUS_PER_PLAYER && self.players[idx].m_AnimusSlots[a_slot].m_bExist {
            let st = &mut self.players[idx].m_AnimusSlots[a_slot];
            st.m_dwHP = a.m_dwHP;
            st.m_dwMaxHP = a.m_dwMaxHP;
            st.m_dwFP = a.m_dwFP;
            st.m_dwMaxFP = a.m_dwMaxFP;
            st.m_dwExp = a.m_dwExp;
            st.m_byLevel = a.m_byLevel;
        }

        self.animus[idx].clear();
        self.active_animus_slots.retain(|&s| s != slot);

        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _animus_return_result_zocl {
                byResultCode: 0,
                wAnimusItemSerial: a.m_wItemSerial,
                byReturnType: destroy_code,
            }
            .encode(),
        });

        let aoi = self.gather_entity_aoi(a.m_wMapIndex, a.m_fCurPos, Some(slot));
        gate_out.push(ClientGateCommand::CircleReport {
            recipients: aoi,
            except_slot: None,
            frame: _animus_destroy_zocl {
                wIndex: slot,
                dwSerial: a.m_dwObjSerial,
                byDestroyCode: destroy_code,
            }
            .encode(),
        });
    }

    /// Native: `CPlayer::pc_AnimusCommandRequest` @ `0x140094EA0` (`[22, 5]` -> `[22, 6]`).
    pub fn pc_AnimusCommandRequest(
        &mut self,
        slot: u16,
        req: &_animus_command_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.animus[idx].m_bLive {
            return;
        }
        let cmd = match req.byCommandCode {
            ANIMUS_CMD_ATTACK => ANIMUS_CMD_ATTACK,
            ANIMUS_CMD_GUARD => ANIMUS_CMD_GUARD,
            _ => ANIMUS_CMD_FOLLOW,
        };
        self.animus[idx].m_byCommand = cmd;
        if cmd == ANIMUS_CMD_FOLLOW {
            self.animus[idx].m_target_slot = None;
            self.animus[idx].m_target_obj_id = 0xFF;
        }
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _animus_command_inform_zocl { byStateCode: cmd }.encode(),
        });
    }

    /// Native: `CPlayer::pc_AnimusTargetRequest` @ `0x140094F20` (`[22, 7]` -> `[22, 8]`).
    pub fn pc_AnimusTargetRequest(
        &mut self,
        slot: u16,
        req: &_animus_target_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.animus[idx].m_bLive {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _animus_target_result_zocl { byResultCode: 1 }.encode(),
            });
            return;
        }
        self.animus[idx].m_target_obj_id = req.byObjectID;
        self.animus[idx].m_target_slot = Some(req.wObjectIndex);
        self.animus[idx].m_target_serial = req.dwObjectSerial;
        self.animus[idx].m_byCommand = ANIMUS_CMD_ATTACK;
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _animus_target_result_zocl { byResultCode: 0 }.encode(),
        });
    }

    /// Native: `CAnimus::AlterExp` @ `0x1400DA790` + `SendMsg_AnimusExpInform` (`[22, 11]`).
    pub fn award_animus_exp(
        &mut self,
        slot: u16,
        gain_exp: u64,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.animus[idx].m_bLive || gain_exp == 0 {
            return;
        }
        let a = &mut self.animus[idx];
        a.m_dwExp = a.m_dwExp.saturating_add(gain_exp);
        let new_lv = animus_level_from_exp(a.m_dwExp);
        if new_lv > a.m_byLevel {
            a.m_byLevel = new_lv;
            a.m_dwMaxHP = calc_animus_max_hp(new_lv, a.m_byClass);
            a.m_dwMaxFP = calc_animus_max_fp(new_lv);
            a.m_dwHP = a.m_dwMaxHP;
            a.m_dwFP = a.m_dwMaxFP;
        }
        let item_serial = a.m_wItemSerial;
        let exp = a.m_dwExp;
        let a_slot = usize::from(a.m_bySlotIndex);
        if a_slot < MAX_ANIMUS_PER_PLAYER && self.players[idx].m_AnimusSlots[a_slot].m_bExist {
            let st = &mut self.players[idx].m_AnimusSlots[a_slot];
            st.m_dwExp = exp;
            st.m_byLevel = a.m_byLevel;
            st.m_dwMaxHP = a.m_dwMaxHP;
            st.m_dwHP = a.m_dwHP;
            st.m_dwMaxFP = a.m_dwMaxFP;
            st.m_dwFP = a.m_dwFP;
        }
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _animus_exp_inform_zocl {
                wAnimusItemSerial: item_serial,
                dwExp: exp,
            }
            .encode(),
        });
    }

    /// Native: `CAnimus::SetDamage` @ `0x1400DE1A0`.
    pub fn apply_animus_damage(
        &mut self,
        slot: u16,
        damage: u32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.animus[idx].m_bLive {
            return false;
        }
        let new_hp = self.animus[idx].m_dwHP.saturating_sub(damage);
        self.animus[idx].m_dwHP = new_hp;
        let item_serial = self.animus[idx].m_wItemSerial;
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _animus_hp_inform_zocl {
                wAnimusItemSerial: item_serial,
                dwLeftHP: new_hp,
            }
            .encode_for_mode(self.cfg.wire_mode),
        });
        if new_hp == 0 {
            self.despawn_animus(slot, ANIMUS_DESTROY_DIE, gate_out);
            return true;
        }
        false
    }

    /// Sends `[4, 13]` `_animus_fixpositon_zocl` for all live Animus on the player's map (`pc_NewPosStart`).
    pub fn send_aoi_animus_to_player(&self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bMapIn {
            return;
        }
        let map_idx = self.players[idx].m_wMapIndex;
        let my_pos = self.players[idx].m_fCurPos;
        for &a_slot in &self.active_animus_slots {
            let a = &self.animus[usize::from(a_slot)];
            if !a.m_bLive || a.m_wMapIndex != map_idx {
                continue;
            }
            if dist_xz(a.m_fCurPos, my_pos) <= 450.0 {
                gate_out.push(ClientGateCommand::SendFrame {
                    slot,
                    frame: _animus_fixpositon_zocl {
                        wRecIndex: a.m_wRecIndex,
                        wIndex: a.m_wIndex,
                        dwSerial: a.m_dwObjSerial,
                        zCur: float_to_short3(a.m_fCurPos),
                        byLv: a.m_byLevel,
                        wLastEffectCode: 0xFFFF,
                        dwMasterSerial: a.m_dwMasterSerial,
                    }
                    .encode(),
                });
            }
        }
    }

    /// Non-blocking `O(active)` tick for all live `CAnimus` entities (`CAnimus::Loop` @ `0x1400DD9A0`).
    pub fn tick_active_animus(&mut self, gate_out: &mut Vec<ClientGateCommand>) {
        let slots: Vec<u16> = self.active_animus_slots.clone();
        let now_tick = self.tick_count;
        let wire_mode = self.cfg.wire_mode;

        for slot in slots {
            let idx = usize::from(slot);
            if idx >= MAX_PLAYER || !self.animus[idx].m_bLive {
                continue;
            }
            if !self.players[idx].m_bMapIn || !self.players[idx].m_bLive {
                self.despawn_animus(slot, ANIMUS_DESTROY_RETURN, gate_out);
                continue;
            }

            let master_pos = self.players[idx].m_fCurPos;
            let master_map = self.players[idx].m_wMapIndex;
            if self.animus[idx].m_wMapIndex != master_map {
                self.despawn_animus(slot, ANIMUS_DESTROY_RETURN, gate_out);
                continue;
            }

            // 1. Follow master if drifting beyond 45 units (throttled to every 4 ticks / 200ms)
            let cur_pos = self.animus[idx].m_fCurPos;
            let master_dist = dist_xz(cur_pos, master_pos);
            if master_dist > 45.0 && now_tick >= self.animus[idx].m_u64LastMoveTick.saturating_add(4)
            {
                let step = 12.0f32.min(master_dist - 20.0).max(0.0);
                let ratio = if master_dist > 0.001 {
                    step / master_dist
                } else {
                    0.0
                };
                let next_pos = [
                    cur_pos[0] + (master_pos[0] - cur_pos[0]) * ratio,
                    master_pos[1],
                    cur_pos[2] + (master_pos[2] - cur_pos[2]) * ratio,
                ];
                self.animus[idx].m_fCurPos = next_pos;
                self.animus[idx].m_u64LastMoveTick = now_tick;
                let serial = self.animus[idx].m_dwObjSerial;
                let aoi = self.gather_entity_aoi(master_map, next_pos, Some(slot));
                gate_out.push(ClientGateCommand::CircleReport {
                    recipients: aoi,
                    except_slot: None,
                    frame: _animus_move_zocl {
                        dwSerial: serial,
                        zCur: float_to_short3(cur_pos),
                        zTar: [next_pos[0] as i16, next_pos[2] as i16],
                        fSpeed: 6.0,
                    }
                    .encode(),
                });
            }

            if now_tick < self.animus[idx].m_u64NextActTick {
                continue;
            }
            self.animus[idx].m_u64NextActTick = now_tick.saturating_add(20); // 1.0s cadence

            // 2. Inanna heals injured master (`CAnimus::Heal` @ `0x1400DC200`)
            if self.animus[idx].m_byClass == ANIMUS_CLASS_INANNA {
                let m_hp = self.players[idx].m_dwHP;
                let m_max = self.players[idx].m_dwMaxHP;
                if m_hp < m_max && self.animus[idx].m_dwFP >= 10 {
                    let heal_amt = 60u32.saturating_add(u32::from(self.animus[idx].m_byLevel) * 18);
                    let new_hp = m_hp.saturating_add(heal_amt).min(m_max);
                    self.players[idx].m_dwHP = new_hp;
                    self.animus[idx].m_dwFP = self.animus[idx].m_dwFP.saturating_sub(10);
                    let a_fp = self.animus[idx].m_dwFP;
                    let item_serial = self.animus[idx].m_wItemSerial;
                    gate_out.push(ClientGateCommand::SendFrame {
                        slot,
                        frame: _alter_hp_inform_zocl { dwHP: new_hp }.encode_for_mode(wire_mode),
                    });
                    gate_out.push(ClientGateCommand::SendFrame {
                        slot,
                        frame: _animus_fp_inform_zocl {
                            wAnimusItemSerial: item_serial,
                            dwLeftFP: a_fp,
                        }
                        .encode_for_mode(wire_mode),
                    });
                    self.award_animus_exp(slot, 35, gate_out);
                }
                continue;
            }

            // 3. Offensive Animus attacks designated monster target (`CAnimus::Attack` @ `0x1400DADD0`)
            if self.animus[idx].m_byCommand == ANIMUS_CMD_ATTACK
                && self.animus[idx].m_target_obj_id == OBJ_ID_MONSTER
            {
                let Some(mon_slot) = self.animus[idx].m_target_slot else {
                    continue;
                };
                let m_idx = usize::from(mon_slot);
                if m_idx >= self.monsters.len()
                    || !self.monsters[m_idx].m_bLive
                    || self.monsters[m_idx].m_wMapIndex != master_map
                {
                    self.animus[idx].m_target_slot = None;
                    continue;
                }
                let mon_pos = self.monsters[m_idx].m_fCurPos;
                if dist_xz(self.animus[idx].m_fCurPos, mon_pos) > 160.0 {
                    continue;
                }
                let lv = f32::from(self.animus[idx].m_byLevel.max(1));
                let min_af = 25.0 + lv * 9.0;
                let max_af = 40.0 + lv * 13.0;
                let (def_pwr, def_mods, mon_serial) = self.monster_def_profile(mon_slot);
                let roll = calc_gen_damage_params(
                    &GenDamageParams {
                        min_af,
                        max_af,
                        skill_mul: 1.0,
                        attacker_mods: SfContStatModifiers::default(),
                        defender_def: def_pwr,
                        defender_mods: def_mods,
                        element_property: 0,
                    },
                    &mut self.m_CombatRng,
                );
                let a_serial = self.animus[idx].m_dwObjSerial;
                if roll.damage > 0 {
                    self.apply_monster_damage(mon_slot, slot, roll.damage, gate_out);
                    self.award_animus_exp(slot, u64::from(roll.damage).max(25), gate_out);
                }
                let aoi = self.gather_entity_aoi(master_map, self.animus[idx].m_fCurPos, Some(slot));
                gate_out.push(ClientGateCommand::CircleReport {
                    recipients: aoi,
                    except_slot: None,
                    frame: _attack_gen_result_zocl {
                        byAtterID: OBJ_ID_ANIMUS,
                        dwAtterSerial: a_serial,
                        byAttackPart: 0,
                        wBulletIndex: 0xFFFF,
                        bCritical: roll.critical,
                        bWPActive: false,
                        DamList: vec![_attack_dam_list_t_32 {
                            byDstID: OBJ_ID_MONSTER,
                            dwDstSerial: mon_serial,
                            dwDamage: roll.damage,
                            bActive: 0,
                            dwActiveDamage: 0,
                        }],
                    }
                    .encode_for_mode(wire_mode),
                });
            }
        }
    }

    /// Shared AOI helper for M7 world entities (`CAnimus`, `CParkingUnit`, `CGuardTower`, `CTrap`).
    pub(crate) fn gather_entity_aoi(
        &self,
        map_idx: u16,
        pos: [f32; 3],
        owner_slot: Option<u16>,
    ) -> zs_world::PlayerBitset {
        let mut aoi = zs_world::PlayerBitset::EMPTY;
        if let Some(map) = self.maps.get(usize::from(map_idx)) {
            if let Some((sx, sy, _)) = map.GetSectorIndex(pos[0], pos[2]) {
                aoi = map.gather_aoi_players(sx, sy);
            }
        }
        if let Some(s) = owner_slot {
            aoi.insert(s);
        }
        aoi
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::SimConfig;

    #[test]
    fn animus_recall_attack_levelup_and_return() {
        let mut sim = CMainThread::new(SimConfig::default(), Vec::new());
        sim.m_CombatRng = crate::combat::CombatRng::new(42);
        sim.players[0].m_bLoad = true;
        sim.players[0].m_bLive = true;
        sim.players[0].m_bMapIn = true;
        sim.players[0].m_byRaceCode = 2; // Cora
        sim.players[0].m_dwAvatorSerial = 1001;
        sim.players[0].m_dwFP = 500;
        sim.players[0].m_fCurPos = [100.0, 0.0, 100.0];
        sim.players[0].m_AnimusSlots[0] = AnimusSlotState::new_charm(77, 0, 1, 1);

        let mut gate_out = Vec::new();
        sim.pc_AnimusRecallRequest(
            0,
            &_animus_recall_request_clzo {
                dwAnimusItemSerial: 77,
                wAnimusClientHP: 500,
                wAnimusClientFP: 200,
            },
            &mut gate_out,
        );
        assert!(sim.animus[0].m_bLive);
        assert_eq!(sim.active_animus_slots, vec![0]);
        assert!(gate_out
            .iter()
            .any(|c| c.frame_for_slot(0).is_some_and(|f| (f.type0, f.type1) == (22, 2))));
        assert!(gate_out
            .iter()
            .any(|c| c.frame_for_slot(0).is_some_and(|f| (f.type0, f.type1) == (3, 18))));

        // Spawn a monster nearby and direct Animus to attack it
        let mon_slot = sim.spawn_monster(0, 0, [130.0, 0.0, 100.0], None, None, &mut gate_out).unwrap();
        let mon_serial = sim.monsters[usize::from(mon_slot)].m_dwObjSerial;
        sim.pc_AnimusTargetRequest(
            0,
            &_animus_target_request_clzo {
                byObjectID: OBJ_ID_MONSTER,
                wObjectIndex: mon_slot,
                dwObjectSerial: mon_serial,
            },
            &mut gate_out,
        );
        sim.tick_count = 30;
        gate_out.clear();
        sim.tick_active_animus(&mut gate_out);
        assert!(sim.animus[0].m_dwExp > 0);
        assert!(gate_out
            .iter()
            .any(|c| c.frame_for_slot(0).is_some_and(|f| (f.type0, f.type1) == (5, 7))));

        // Award enough EXP to level up from 1 -> >= 3
        sim.award_animus_exp(0, 1_500, &mut gate_out);
        assert!(sim.animus[0].m_byLevel >= 3);

        // Return Animus and verify persistent slot synced
        gate_out.clear();
        sim.pc_AnimusReturnRequest(0, &mut gate_out);
        assert!(!sim.animus[0].m_bLive);
        assert!(sim.active_animus_slots.is_empty());
        assert!(sim.players[0].m_AnimusSlots[0].m_byLevel >= 3);
        assert!(gate_out
            .iter()
            .any(|c| c.frame_for_slot(0).is_some_and(|f| (f.type0, f.type1) == (3, 26))));
    }
}
