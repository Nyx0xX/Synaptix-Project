//! Milestone 7 (`M7`) Guard Towers (`CGuardTower`) and Stealth Traps (`CTrap`)
//! placement validation, construction/arming, `O(active)` tick targeting/attack/trigger,
//! expiration, reclaim, and combat damage integration.
//!
//! Native provenance (`ZoneServer_Regular_1_0_x64 (Default).exe`, `ImageBase = 0x140000000`):
//! - `CPlayer::pc_MakeTowerRequest` @ `0x14006A9D0` (`[17, 18]` -> `[17, 19]` + `[3, 19]`)
//! - `CPlayer::pc_BackTowerRequest` @ `0x14006B340` (`[17, 20]` -> `[17, 21]` + `[3, 27]`)
//! - `CGuardTower::Create` @ `0x1400E28A0`, `Destroy` @ `0x1400E2A80`, `Attack` @ `0x1400E2BD0`,
//!   `Loop` @ `0x1400E2FA0`, `SetDamage` @ `0x1400E31E0`, `SendMsg_Attack` @ `0x1400E3C60` (`[5, 15]`)
//! - `CPlayer::pc_MakeTrapRequest` @ `0x14006B4B0` (`[17, 27]` -> `[17, 28]` + `[17, 29]` + `[3, 213]`)
//! - `CTrap::Create` @ `0x1400EEF10`, `Destroy` @ `0x1400EF0C0`, `Attack` @ `0x1400EF1A0`,
//!   `Loop` @ `0x1400EF5F0`, `SendMsg_Attack` @ `0x1400EFFB0` (`[5, 152]`),
//!   `SendMsg_AlterTranspar` @ `0x1400F0340` (`[4, 35]`)

#![allow(non_snake_case, non_camel_case_types)]

use zs_protocol::init_wire::float_to_short3;
use zs_protocol::monster_wire::OBJ_ID_MONSTER;
use zs_protocol::stat_uncap::_attack_dam_list_t_32;
use zs_protocol::summon_wire::{
    TOWER_DESTROY_BACK, TOWER_DESTROY_DIE, TOWER_DESTROY_EXPIRE, TRAP_DESTROY_BACK,
    TRAP_DESTROY_EXPIRE, TRAP_DESTROY_TRIGGER, _alter_tower_hp_zocl, _attack_tower_inform_zocl,
    _attack_trap_inform_zocl, _back_tower_request_clzo, _back_tower_result_zocl,
    _back_trap_request_clzo, _back_trap_result_zocl, _made_trap_num_inform_zocl,
    _make_tower_request_clzo, _make_tower_result_zocl, _make_trap_request_clzo,
    _make_trap_result_zocl, _tower_complete_inform_zocl, _tower_create_zocl, _tower_destroy_zocl,
    _tower_fixpositon_zocl, _trap_alter_transpar_inform_zocl, _trap_complete_inform_zocl,
    _trap_create_zocl, _trap_destroy_zocl, _trap_fixpositon_zocl,
};
use zs_protocol::MAX_PLAYER;

use crate::combat::{calc_gen_damage_params, GenDamageParams, SfContStatModifiers};
use crate::{CMainThread, ClientGateCommand};

/// Pre-allocated Guard Tower pool capacity.
pub const MAX_GUARD_TOWERS: usize = 1024;
/// Pre-allocated Trap pool capacity.
pub const MAX_TRAPS: usize = 2048;
/// Maximum simultaneous Guard Towers per player.
pub const MAX_TOWERS_PER_PLAYER: usize = 6;
/// Maximum simultaneous Traps per player.
pub const MAX_TRAPS_PER_PLAYER: usize = 10;

pub const TOWER_SERIAL_BASE: u32 = 0x5000_0001;
pub const TRAP_SERIAL_BASE: u32 = 0x6000_0001;

/// Maximum placement distance from player in RF units.
pub const MAX_PLACEMENT_RANGE: f32 = 120.0;
/// Construction/arming time in simulation ticks (`60` ticks = `3.0 s` @ 20 Hz).
pub const DEFAULT_BUILD_TICKS: u64 = 60;
/// Default tower/trap duration (`12,000` ticks = `10 min` @ 20 Hz).
pub const DEFAULT_DEPLOY_LIFETIME_TICKS: u64 = 12_000;

/// Native: `class CGuardTower` (`Create` @ `0x1400E28A0`, `Loop` @ `0x1400E2FA0`).
#[derive(Debug, Clone)]
pub struct CGuardTower {
    pub m_wIndex: u16,
    pub m_bLive: bool,
    pub m_dwObjSerial: u32,
    pub m_wMasterSlot: u16,
    pub m_dwMasterSerial: u32,
    pub m_byRaceCode: u8,
    pub m_wItemSerial: u16,
    pub m_wRecIndex: u16,
    pub m_wMapIndex: u16,
    pub m_fCurPos: [f32; 3],
    pub m_dwHP: u32,
    pub m_dwMaxHP: u32,
    pub m_fAttackRange: f32,
    pub m_fMinAF: f32,
    pub m_fMaxAF: f32,
    pub m_bComplete: bool,
    pub m_u64CompleteTick: u64,
    pub m_u64ExpireTick: u64,
    pub m_u64NextAttackTick: u64,
}

impl CGuardTower {
    pub fn empty(slot: u16) -> Self {
        Self {
            m_wIndex: slot,
            m_bLive: false,
            m_dwObjSerial: 0,
            m_wMasterSlot: u16::MAX,
            m_dwMasterSerial: 0,
            m_byRaceCode: 0,
            m_wItemSerial: 0xFFFF,
            m_wRecIndex: 0,
            m_wMapIndex: 0,
            m_fCurPos: [0.0; 3],
            m_dwHP: 0,
            m_dwMaxHP: 0,
            m_fAttackRange: 180.0,
            m_fMinAF: 120.0,
            m_fMaxAF: 180.0,
            m_bComplete: false,
            m_u64CompleteTick: 0,
            m_u64ExpireTick: 0,
            m_u64NextAttackTick: 0,
        }
    }

    pub fn clear(&mut self) {
        let idx = self.m_wIndex;
        *self = Self::empty(idx);
    }
}

/// Native: `class CTrap` (`Create` @ `0x1400EEF10`, `Loop` @ `0x1400EF5F0`).
#[derive(Debug, Clone)]
pub struct CTrap {
    pub m_wIndex: u16,
    pub m_bLive: bool,
    pub m_dwObjSerial: u32,
    pub m_wMasterSlot: u16,
    pub m_dwMasterSerial: u32,
    pub m_byRaceCode: u8,
    pub m_wItemSerial: u16,
    pub m_wRecIndex: u16,
    pub m_wMapIndex: u16,
    pub m_fCurPos: [f32; 3],
    pub m_fReactionDist: f32,
    pub m_fBlastRadius: f32,
    pub m_fMinAF: f32,
    pub m_fMaxAF: f32,
    pub m_bComplete: bool,
    pub m_bTranspar: bool,
    pub m_u64CompleteTick: u64,
    pub m_u64ExpireTick: u64,
}

impl CTrap {
    pub fn empty(slot: u16) -> Self {
        Self {
            m_wIndex: slot,
            m_bLive: false,
            m_dwObjSerial: 0,
            m_wMasterSlot: u16::MAX,
            m_dwMasterSerial: 0,
            m_byRaceCode: 0,
            m_wItemSerial: 0xFFFF,
            m_wRecIndex: 0,
            m_wMapIndex: 0,
            m_fCurPos: [0.0; 3],
            m_fReactionDist: 40.0,
            m_fBlastRadius: 65.0,
            m_fMinAF: 220.0,
            m_fMaxAF: 340.0,
            m_bComplete: false,
            m_bTranspar: false,
            m_u64CompleteTick: 0,
            m_u64ExpireTick: 0,
        }
    }

    pub fn clear(&mut self) {
        let idx = self.m_wIndex;
        *self = Self::empty(idx);
    }
}

#[inline]
fn dist_xz(a: [f32; 3], b: [f32; 3]) -> f32 {
    let dx = a[0] - b[0];
    let dz = a[2] - b[2];
    (dx * dx + dz * dz).sqrt()
}

impl CMainThread {
    /// Native: `CPlayer::pc_MakeTowerRequest` @ `0x14006A9D0` (`[17, 18]` -> `[17, 19]` + `[3, 19]`).
    pub fn pc_MakeTowerRequest(
        &mut self,
        slot: u16,
        req: &_make_tower_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bMapIn || !self.players[idx].m_bLive {
            return;
        }
        let target_pos = [
            f32::from(req.zPos[0]),
            f32::from(req.zPos[1]),
            f32::from(req.zPos[2]),
        ];
        if dist_xz(self.players[idx].m_fCurPos, target_pos) > MAX_PLACEMENT_RANGE {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _make_tower_result_zocl {
                    byErrCode: 1,
                    dwTowerObjSerial: 0,
                    wLeftFP: self.players[idx].m_dwFP.min(u32::from(u16::MAX)) as u16,
                }
                .encode(),
            });
            return;
        }

        let master_serial = self.players[idx].m_dwAvatorSerial;
        let owned_count = self
            .active_tower_slots
            .iter()
            .filter(|&&ts| {
                let t = &self.guard_towers[usize::from(ts)];
                t.m_bLive && t.m_dwMasterSerial == master_serial
            })
            .count();
        if owned_count >= MAX_TOWERS_PER_PLAYER {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _make_tower_result_zocl {
                    byErrCode: 2,
                    dwTowerObjSerial: 0,
                    wLeftFP: self.players[idx].m_dwFP.min(u32::from(u16::MAX)) as u16,
                }
                .encode(),
            });
            return;
        }

        // Locate and consume tower item in player's inventory
        let inv_pos = self.players[idx]
            .m_dbInven
            .m_pStorageList
            .iter()
            .position(|it| it.m_bLoad && it.m_wSerial == req.wTowerItemSerial);
        let Some(inv_idx) = inv_pos else {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _make_tower_result_zocl {
                    byErrCode: 3,
                    dwTowerObjSerial: 0,
                    wLeftFP: self.players[idx].m_dwFP.min(u32::from(u16::MAX)) as u16,
                }
                .encode(),
            });
            return;
        };

        let Some(t_slot) = self.free_tower_slots.pop() else {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _make_tower_result_zocl {
                    byErrCode: 4,
                    dwTowerObjSerial: 0,
                    wLeftFP: self.players[idx].m_dwFP.min(u32::from(u16::MAX)) as u16,
                }
                .encode(),
            });
            return;
        };

        let rec_index = self.players[idx].m_dbInven.m_pStorageList[inv_idx].m_wItemIndex;
        let saved_hp = self.players[idx].m_dbInven.m_pStorageList[inv_idx].m_dwDur as u32;
        self.players[idx].m_dbInven.m_pStorageList[inv_idx].clear_preserving_index();

        let max_hp = 25_000u32;
        let cur_hp = if saved_hp > 1 {
            saved_hp.min(max_hp)
        } else {
            max_hp
        };
        let map_idx = self.players[idx].m_wMapIndex;
        let race = self.players[idx].race_index();
        let serial = self.next_tower_serial;
        self.next_tower_serial = self
            .next_tower_serial
            .wrapping_add(1)
            .max(TOWER_SERIAL_BASE);

        self.guard_towers[usize::from(t_slot)] = CGuardTower {
            m_wIndex: t_slot,
            m_bLive: true,
            m_dwObjSerial: serial,
            m_wMasterSlot: slot,
            m_dwMasterSerial: master_serial,
            m_byRaceCode: race,
            m_wItemSerial: req.wTowerItemSerial,
            m_wRecIndex: rec_index,
            m_wMapIndex: map_idx,
            m_fCurPos: target_pos,
            m_dwHP: cur_hp,
            m_dwMaxHP: max_hp,
            m_fAttackRange: 180.0,
            m_fMinAF: 120.0,
            m_fMaxAF: 190.0,
            m_bComplete: false,
            m_u64CompleteTick: self.tick_count.saturating_add(DEFAULT_BUILD_TICKS),
            m_u64ExpireTick: self.tick_count.saturating_add(DEFAULT_DEPLOY_LIFETIME_TICKS),
            m_u64NextAttackTick: self.tick_count.saturating_add(DEFAULT_BUILD_TICKS),
        };
        self.active_tower_slots.push(t_slot);

        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _make_tower_result_zocl {
                byErrCode: 0,
                dwTowerObjSerial: serial,
                wLeftFP: self.players[idx].m_dwFP.min(u32::from(u16::MAX)) as u16,
            }
            .encode(),
        });

        let aoi = self.gather_entity_aoi(map_idx, target_pos, Some(slot));
        gate_out.push(ClientGateCommand::CircleReport {
            recipients: aoi,
            except_slot: None,
            frame: _tower_create_zocl {
                wIndex: t_slot,
                wRecIndex: rec_index,
                dwSerial: serial,
                zPos: req.zPos,
                dwMasterSerial: master_serial,
            }
            .encode(),
        });
    }

    /// Native: `CPlayer::pc_BackTowerRequest` @ `0x14006B340` (`[17, 20]` -> `[17, 21]` + `[3, 27]`).
    pub fn pc_BackTowerRequest(
        &mut self,
        slot: u16,
        req: &_back_tower_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bMapIn {
            return;
        }
        let master_serial = self.players[idx].m_dwAvatorSerial;
        let found = self.active_tower_slots.iter().copied().find(|&ts| {
            let t = &self.guard_towers[usize::from(ts)];
            t.m_bLive && t.m_dwObjSerial == req.dwTowerObjSerial && t.m_dwMasterSerial == master_serial
        });
        let Some(t_slot) = found else {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _back_tower_result_zocl {
                    byErrCode: 1,
                    wItemSerial: 0xFFFF,
                    dwLeftHP: 0,
                }
                .encode_for_mode(self.cfg.wire_mode),
            });
            return;
        };

        let left_hp = self.guard_towers[usize::from(t_slot)].m_dwHP;
        let item_serial = self.guard_towers[usize::from(t_slot)].m_wItemSerial;
        let rec_index = self.guard_towers[usize::from(t_slot)].m_wRecIndex;

        // Return tower item to first empty inventory slot with remaining HP
        if let Some(empty_inv) = self.players[idx]
            .m_dbInven
            .m_pStorageList
            .iter_mut()
            .find(|it| !it.m_bLoad)
        {
            empty_inv.m_bLoad = true;
            empty_inv.m_byTableCode = 24; // tbl_code_tower
            empty_inv.m_wItemIndex = rec_index;
            empty_inv.m_wSerial = item_serial;
            empty_inv.m_dwDur = u64::from(left_hp);
        }

        self.destroy_tower(t_slot, TOWER_DESTROY_BACK, gate_out);
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _back_tower_result_zocl {
                byErrCode: 0,
                wItemSerial: item_serial,
                dwLeftHP: left_hp,
            }
            .encode_for_mode(self.cfg.wire_mode),
        });
    }

    /// Native: `CGuardTower::SetDamage` @ `0x1400E31E0`.
    pub fn apply_tower_damage(
        &mut self,
        tower_slot: u16,
        damage: u32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let t_idx = usize::from(tower_slot);
        if t_idx >= self.guard_towers.len() || !self.guard_towers[t_idx].m_bLive {
            return false;
        }
        let new_hp = self.guard_towers[t_idx].m_dwHP.saturating_sub(damage);
        self.guard_towers[t_idx].m_dwHP = new_hp;
        let master_slot = self.guard_towers[t_idx].m_wMasterSlot;
        let item_serial = self.guard_towers[t_idx].m_wItemSerial;
        if usize::from(master_slot) < MAX_PLAYER && self.players[usize::from(master_slot)].m_bMapIn {
            gate_out.push(ClientGateCommand::SendFrame {
                slot: master_slot,
                frame: _alter_tower_hp_zocl {
                    wItemSerial: item_serial,
                    dwLeftHP: new_hp,
                }
                .encode_for_mode(self.cfg.wire_mode),
            });
        }
        if new_hp == 0 {
            self.destroy_tower(tower_slot, TOWER_DESTROY_DIE, gate_out);
            return true;
        }
        false
    }

    /// Native: `CGuardTower::Destroy` @ `0x1400E2A80` + `SendMsg_Destroy` @ `0x1400E3BA0` (`[3, 27]`).
    pub fn destroy_tower(
        &mut self,
        tower_slot: u16,
        destroy_code: u8,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let t_idx = usize::from(tower_slot);
        if t_idx >= self.guard_towers.len() || !self.guard_towers[t_idx].m_bLive {
            return;
        }
        let t = self.guard_towers[t_idx].clone();
        self.guard_towers[t_idx].clear();
        self.active_tower_slots.retain(|&s| s != tower_slot);
        self.free_tower_slots.push(tower_slot);

        let owner_opt = (usize::from(t.m_wMasterSlot) < MAX_PLAYER).then_some(t.m_wMasterSlot);
        let aoi = self.gather_entity_aoi(t.m_wMapIndex, t.m_fCurPos, owner_opt);
        gate_out.push(ClientGateCommand::CircleReport {
            recipients: aoi,
            except_slot: None,
            frame: _tower_destroy_zocl {
                wIndex: tower_slot,
                dwSerial: t.m_dwObjSerial,
                byDestroyCode: destroy_code,
                dwMasterSerial: t.m_dwMasterSerial,
            }
            .encode(),
        });
    }

    /// Non-blocking `O(active)` tick for all live `CGuardTower` entities (`CGuardTower::Loop` @ `0x1400E2FA0`).
    pub fn tick_active_towers(&mut self, gate_out: &mut Vec<ClientGateCommand>) {
        let slots: Vec<u16> = self.active_tower_slots.clone();
        let now_tick = self.tick_count;
        let wire_mode = self.cfg.wire_mode;

        for t_slot in slots {
            let t_idx = usize::from(t_slot);
            if t_idx >= self.guard_towers.len() || !self.guard_towers[t_idx].m_bLive {
                continue;
            }
            if now_tick >= self.guard_towers[t_idx].m_u64ExpireTick {
                self.destroy_tower(t_slot, TOWER_DESTROY_EXPIRE, gate_out);
                continue;
            }
            if !self.guard_towers[t_idx].m_bComplete {
                if now_tick >= self.guard_towers[t_idx].m_u64CompleteTick {
                    self.guard_towers[t_idx].m_bComplete = true;
                    let serial = self.guard_towers[t_idx].m_dwObjSerial;
                    let master_serial = self.guard_towers[t_idx].m_dwMasterSerial;
                    let map_idx = self.guard_towers[t_idx].m_wMapIndex;
                    let pos = self.guard_towers[t_idx].m_fCurPos;
                    let owner_opt = (usize::from(self.guard_towers[t_idx].m_wMasterSlot) < MAX_PLAYER)
                        .then_some(self.guard_towers[t_idx].m_wMasterSlot);
                    let aoi = self.gather_entity_aoi(map_idx, pos, owner_opt);
                    gate_out.push(ClientGateCommand::CircleReport {
                        recipients: aoi,
                        except_slot: None,
                        frame: _tower_complete_inform_zocl {
                            dwTowerObjSerial: serial,
                            dwMasterSerial: master_serial,
                        }
                        .encode(),
                    });
                }
                continue;
            }
            if now_tick < self.guard_towers[t_idx].m_u64NextAttackTick {
                continue;
            }
            self.guard_towers[t_idx].m_u64NextAttackTick = now_tick.saturating_add(30); // 1.5s cadence

            let map_idx = self.guard_towers[t_idx].m_wMapIndex;
            let pos = self.guard_towers[t_idx].m_fCurPos;
            let range = self.guard_towers[t_idx].m_fAttackRange;
            let master_slot = self.guard_towers[t_idx].m_wMasterSlot;

            // Find nearest live monster in range
            let mut best_mon: Option<(u16, f32)> = None;
            for &m_slot in &self.active_monster_slots {
                let m = &self.monsters[usize::from(m_slot)];
                if !m.m_bLive || m.m_wMapIndex != map_idx {
                    continue;
                }
                let d = dist_xz(pos, m.m_fCurPos);
                if d <= range && best_mon.is_none_or(|(_, bd)| d < bd) {
                    best_mon = Some((m_slot, d));
                }
            }

            if let Some((mon_slot, _)) = best_mon {
                let (def_pwr, def_mods, mon_serial) = self.monster_def_profile(mon_slot);
                let roll = calc_gen_damage_params(
                    &GenDamageParams {
                        min_af: self.guard_towers[t_idx].m_fMinAF,
                        max_af: self.guard_towers[t_idx].m_fMaxAF,
                        skill_mul: 1.0,
                        attacker_mods: SfContStatModifiers::default(),
                        defender_def: def_pwr,
                        defender_mods: def_mods,
                        element_property: 0,
                    },
                    &mut self.m_CombatRng,
                );
                let t_serial = self.guard_towers[t_idx].m_dwObjSerial;
                if roll.damage > 0 && usize::from(master_slot) < MAX_PLAYER {
                    self.apply_monster_damage(mon_slot, master_slot, roll.damage, gate_out);
                }
                let owner_opt = (usize::from(master_slot) < MAX_PLAYER).then_some(master_slot);
                let aoi = self.gather_entity_aoi(map_idx, pos, owner_opt);
                gate_out.push(ClientGateCommand::CircleReport {
                    recipients: aoi,
                    except_slot: None,
                    frame: _attack_tower_inform_zocl {
                        dwAtterSerial: t_serial,
                        byAttackPart: 0,
                        bCritical: roll.critical,
                        byDstID: OBJ_ID_MONSTER,
                        dwDstSerial: mon_serial,
                        dwDamage: roll.damage,
                    }
                    .encode_for_mode(wire_mode),
                });
            }
        }
    }

    /// Native: `CPlayer::pc_MakeTrapRequest` @ `0x14006B4B0` (`[17, 27]` -> `[17, 28]` + `[17, 29]` + `[3, 213]`).
    pub fn pc_MakeTrapRequest(
        &mut self,
        slot: u16,
        req: &_make_trap_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bMapIn || !self.players[idx].m_bLive {
            return;
        }
        let target_pos = [
            f32::from(req.zPos[0]),
            f32::from(req.zPos[1]),
            f32::from(req.zPos[2]),
        ];
        if dist_xz(self.players[idx].m_fCurPos, target_pos) > MAX_PLACEMENT_RANGE {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _make_trap_result_zocl {
                    byErrCode: 1,
                    dwTrapObjSerial: 0,
                    wLeftFP: self.players[idx].m_dwFP.min(u32::from(u16::MAX)) as u16,
                }
                .encode(),
            });
            return;
        }

        let master_serial = self.players[idx].m_dwAvatorSerial;
        let owned_count = self
            .active_trap_slots
            .iter()
            .filter(|&&ts| {
                let tr = &self.traps[usize::from(ts)];
                tr.m_bLive && tr.m_dwMasterSerial == master_serial
            })
            .count();
        if owned_count >= MAX_TRAPS_PER_PLAYER {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _make_trap_result_zocl {
                    byErrCode: 2,
                    dwTrapObjSerial: 0,
                    wLeftFP: self.players[idx].m_dwFP.min(u32::from(u16::MAX)) as u16,
                }
                .encode(),
            });
            return;
        }

        let inv_pos = self.players[idx]
            .m_dbInven
            .m_pStorageList
            .iter()
            .position(|it| it.m_bLoad && it.m_wSerial == req.wTrapItemSerial);
        let Some(inv_idx) = inv_pos else {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _make_trap_result_zocl {
                    byErrCode: 3,
                    dwTrapObjSerial: 0,
                    wLeftFP: self.players[idx].m_dwFP.min(u32::from(u16::MAX)) as u16,
                }
                .encode(),
            });
            return;
        };

        let Some(tr_slot) = self.free_trap_slots.pop() else {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _make_trap_result_zocl {
                    byErrCode: 4,
                    dwTrapObjSerial: 0,
                    wLeftFP: self.players[idx].m_dwFP.min(u32::from(u16::MAX)) as u16,
                }
                .encode(),
            });
            return;
        };

        let rec_index = self.players[idx].m_dbInven.m_pStorageList[inv_idx].m_wItemIndex;
        if self.players[idx].m_dbInven.m_pStorageList[inv_idx].m_dwDur > 1 {
            self.players[idx].m_dbInven.m_pStorageList[inv_idx].m_dwDur -= 1;
        } else {
            self.players[idx].m_dbInven.m_pStorageList[inv_idx].clear_preserving_index();
        }

        let map_idx = self.players[idx].m_wMapIndex;
        let race = self.players[idx].race_index();
        let serial = self.next_trap_serial;
        self.next_trap_serial = self.next_trap_serial.wrapping_add(1).max(TRAP_SERIAL_BASE);

        self.traps[usize::from(tr_slot)] = CTrap {
            m_wIndex: tr_slot,
            m_bLive: true,
            m_dwObjSerial: serial,
            m_wMasterSlot: slot,
            m_dwMasterSerial: master_serial,
            m_byRaceCode: race,
            m_wItemSerial: req.wTrapItemSerial,
            m_wRecIndex: rec_index,
            m_wMapIndex: map_idx,
            m_fCurPos: target_pos,
            m_fReactionDist: 40.0,
            m_fBlastRadius: 65.0,
            m_fMinAF: 220.0,
            m_fMaxAF: 340.0,
            m_bComplete: false,
            m_bTranspar: false,
            m_u64CompleteTick: self.tick_count.saturating_add(DEFAULT_BUILD_TICKS),
            m_u64ExpireTick: self.tick_count.saturating_add(DEFAULT_DEPLOY_LIFETIME_TICKS),
        };
        self.active_trap_slots.push(tr_slot);

        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _make_trap_result_zocl {
                byErrCode: 0,
                dwTrapObjSerial: serial,
                wLeftFP: self.players[idx].m_dwFP.min(u32::from(u16::MAX)) as u16,
            }
            .encode(),
        });
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _made_trap_num_inform_zocl {
                byNum: (owned_count + 1) as u8,
            }
            .encode(),
        });

        let aoi = self.gather_entity_aoi(map_idx, target_pos, Some(slot));
        gate_out.push(ClientGateCommand::CircleReport {
            recipients: aoi,
            except_slot: None,
            frame: _trap_create_zocl {
                wRecIndex: rec_index,
                wIndex: tr_slot,
                dwSerial: serial,
                zPos: req.zPos,
                dwMasterSerial: master_serial,
                byRaceCode: race,
            }
            .encode(),
        });
    }

    /// Native: `CNetworkEX::BackTrapRequest` @ `0x14015B090` (`[17, 38]` -> `[17, 39]` + `[3, 208]`).
    pub fn pc_BackTrapRequest(
        &mut self,
        slot: u16,
        req: &_back_trap_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bMapIn {
            return;
        }
        let master_serial = self.players[idx].m_dwAvatorSerial;
        let found = self.active_trap_slots.iter().copied().find(|&ts| {
            let tr = &self.traps[usize::from(ts)];
            tr.m_bLive && tr.m_dwObjSerial == req.dwTrapObjSerial && tr.m_dwMasterSerial == master_serial
        });
        let Some(tr_slot) = found else {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _back_trap_result_zocl { byErrCode: 1 }.encode(),
            });
            return;
        };
        self.destroy_trap(tr_slot, TRAP_DESTROY_BACK, gate_out);
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _back_trap_result_zocl { byErrCode: 0 }.encode(),
        });
    }

    /// Native: `CTrap::Destroy` @ `0x1400EF0C0` + `SendMsg_Destroy` @ `0x1400EFEB0` (`[3, 208]`).
    pub fn destroy_trap(
        &mut self,
        trap_slot: u16,
        destroy_code: u8,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let t_idx = usize::from(trap_slot);
        if t_idx >= self.traps.len() || !self.traps[t_idx].m_bLive {
            return;
        }
        let tr = self.traps[t_idx].clone();
        self.traps[t_idx].clear();
        self.active_trap_slots.retain(|&s| s != trap_slot);
        self.free_trap_slots.push(trap_slot);

        let owner_opt = (usize::from(tr.m_wMasterSlot) < MAX_PLAYER).then_some(tr.m_wMasterSlot);
        let aoi = self.gather_entity_aoi(tr.m_wMapIndex, tr.m_fCurPos, owner_opt);
        gate_out.push(ClientGateCommand::CircleReport {
            recipients: aoi,
            except_slot: None,
            frame: _trap_destroy_zocl {
                dwSerial: tr.m_dwObjSerial,
                byDestroyCode: destroy_code,
            }
            .encode(),
        });
    }

    /// Non-blocking `O(active)` tick for all live `CTrap` entities (`CTrap::Loop` @ `0x1400EF5F0`).
    pub fn tick_active_traps(&mut self, gate_out: &mut Vec<ClientGateCommand>) {
        let slots: Vec<u16> = self.active_trap_slots.clone();
        let now_tick = self.tick_count;
        let wire_mode = self.cfg.wire_mode;

        for tr_slot in slots {
            let t_idx = usize::from(tr_slot);
            if t_idx >= self.traps.len() || !self.traps[t_idx].m_bLive {
                continue;
            }
            if now_tick >= self.traps[t_idx].m_u64ExpireTick {
                self.destroy_trap(tr_slot, TRAP_DESTROY_EXPIRE, gate_out);
                continue;
            }
            if !self.traps[t_idx].m_bComplete {
                if now_tick >= self.traps[t_idx].m_u64CompleteTick {
                    self.traps[t_idx].m_bComplete = true;
                    self.traps[t_idx].m_bTranspar = true;
                    let serial = self.traps[t_idx].m_dwObjSerial;
                    let map_idx = self.traps[t_idx].m_wMapIndex;
                    let pos = self.traps[t_idx].m_fCurPos;
                    let owner_opt = (usize::from(self.traps[t_idx].m_wMasterSlot) < MAX_PLAYER)
                        .then_some(self.traps[t_idx].m_wMasterSlot);
                    let aoi = self.gather_entity_aoi(map_idx, pos, owner_opt);
                    gate_out.push(ClientGateCommand::CircleReport {
                        recipients: aoi,
                        except_slot: None,
                        frame: _trap_complete_inform_zocl {
                            dwTrapObjSerial: serial,
                        }
                        .encode(),
                    });
                    gate_out.push(ClientGateCommand::CircleReport {
                        recipients: aoi,
                        except_slot: None,
                        frame: _trap_alter_transpar_inform_zocl {
                            dwTrapSerial: serial,
                            bTranspar: true,
                        }
                        .encode(),
                    });
                }
                continue;
            }

            // Armed stealth trap: check if any hostile monster enters reaction radius
            let map_idx = self.traps[t_idx].m_wMapIndex;
            let pos = self.traps[t_idx].m_fCurPos;
            let react_r = self.traps[t_idx].m_fReactionDist;
            let blast_r = self.traps[t_idx].m_fBlastRadius;
            let master_slot = self.traps[t_idx].m_wMasterSlot;

            let triggered = self.active_monster_slots.iter().any(|&m_slot| {
                let m = &self.monsters[usize::from(m_slot)];
                m.m_bLive && m.m_wMapIndex == map_idx && dist_xz(pos, m.m_fCurPos) <= react_r
            });
            if !triggered {
                continue;
            }

            let targets: Vec<u16> = self
                .active_monster_slots
                .iter()
                .copied()
                .filter(|&m_slot| {
                    let m = &self.monsters[usize::from(m_slot)];
                    m.m_bLive && m.m_wMapIndex == map_idx && dist_xz(pos, m.m_fCurPos) <= blast_r
                })
                .take(32)
                .collect();

            let mut dam_list = Vec::with_capacity(targets.len());
            let mut any_crit = false;
            let min_af = self.traps[t_idx].m_fMinAF;
            let max_af = self.traps[t_idx].m_fMaxAF;
            let tr_serial = self.traps[t_idx].m_dwObjSerial;

            for m_slot in targets {
                let (def_pwr, def_mods, mon_serial) = self.monster_def_profile(m_slot);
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
                any_crit |= roll.critical;
                if roll.damage > 0 && usize::from(master_slot) < MAX_PLAYER {
                    self.apply_monster_damage(m_slot, master_slot, roll.damage, gate_out);
                }
                dam_list.push(_attack_dam_list_t_32 {
                    byDstID: OBJ_ID_MONSTER,
                    dwDstSerial: mon_serial,
                    dwDamage: roll.damage,
                    bActive: 0,
                    dwActiveDamage: 0,
                });
            }

            let owner_opt = (usize::from(master_slot) < MAX_PLAYER).then_some(master_slot);
            let aoi = self.gather_entity_aoi(map_idx, pos, owner_opt);
            gate_out.push(ClientGateCommand::CircleReport {
                recipients: aoi,
                except_slot: None,
                frame: _attack_trap_inform_zocl {
                    dwAtterSerial: tr_serial,
                    bCritical: any_crit,
                    DamList: dam_list,
                }
                .encode_for_mode(wire_mode),
            });
            self.destroy_trap(tr_slot, TRAP_DESTROY_TRIGGER, gate_out);
        }
    }

    /// Sends `[4, 14]` `_tower_fixpositon_zocl` and `[4, 168]` `_trap_fixpositon_zocl` on `pc_NewPosStart`.
    pub fn send_aoi_towers_and_traps_to_player(
        &self,
        slot: u16,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bMapIn {
            return;
        }
        let map_idx = self.players[idx].m_wMapIndex;
        let my_race = self.players[idx].race_index();
        let now_tick = self.tick_count;

        for &ts in &self.active_tower_slots {
            let t = &self.guard_towers[usize::from(ts)];
            if !t.m_bLive || t.m_wMapIndex != map_idx {
                continue;
            }
            let left_sec = (t.m_u64CompleteTick.saturating_sub(now_tick) / 20) as u16;
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _tower_fixpositon_zocl {
                    wRecIndex: t.m_wRecIndex,
                    wIndex: t.m_wIndex,
                    dwSerial: t.m_dwObjSerial,
                    zCur: float_to_short3(t.m_fCurPos),
                    wCompLeftSec: left_sec,
                    dwMasterSerial: t.m_dwMasterSerial,
                }
                .encode(),
            });
        }

        for &ts in &self.active_trap_slots {
            let tr = &self.traps[usize::from(ts)];
            if !tr.m_bLive || tr.m_wMapIndex != map_idx {
                continue;
            }
            // Stealth traps are hidden from enemy races unless unstealthed
            if tr.m_bTranspar && tr.m_byRaceCode != my_race {
                continue;
            }
            let left_sec = (tr.m_u64CompleteTick.saturating_sub(now_tick) / 20) as u16;
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _trap_fixpositon_zocl {
                    wRecIndex: tr.m_wRecIndex,
                    wIndex: tr.m_wIndex,
                    dwSerial: tr.m_dwObjSerial,
                    zCur: float_to_short3(tr.m_fCurPos),
                    wCompLeftSec: left_sec,
                    dwMasterSerial: tr.m_dwMasterSerial,
                    bTranspar: tr.m_bTranspar,
                    byRaceCode: tr.m_byRaceCode,
                }
                .encode(),
            });
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::SimConfig;

    #[test]
    fn guard_tower_place_complete_attack_and_reclaim() {
        let mut sim = CMainThread::new(SimConfig::default(), Vec::new());
        sim.m_CombatRng = crate::combat::CombatRng::new(42);
        sim.players[0].m_bLoad = true;
        sim.players[0].m_bLive = true;
        sim.players[0].m_bMapIn = true;
        sim.players[0].m_dwAvatorSerial = 3001;
        sim.players[0].m_fCurPos = [100.0, 0.0, 100.0];
        sim.players[0].m_dbInven.m_pStorageList[0].m_bLoad = true;
        sim.players[0].m_dbInven.m_pStorageList[0].m_wSerial = 501;
        sim.players[0].m_dbInven.m_pStorageList[0].m_wItemIndex = 3;
        sim.players[0].m_dbInven.m_pStorageList[0].m_dwDur = 25_000;

        let mut gate_out = Vec::new();
        sim.pc_MakeTowerRequest(
            0,
            &_make_tower_request_clzo {
                wSkillIndex: 0,
                zPos: [120, 0, 100],
                wTowerItemSerial: 501,
                wConsumeItemSerial: [0xFFFF; 3],
                Material: Vec::new(),
            },
            &mut gate_out,
        );
        assert_eq!(sim.active_tower_slots.len(), 1);
        assert!(!sim.players[0].m_dbInven.m_pStorageList[0].m_bLoad);
        let t_slot = sim.active_tower_slots[0];
        let t_serial = sim.guard_towers[usize::from(t_slot)].m_dwObjSerial;

        // Complete construction
        sim.tick_count = DEFAULT_BUILD_TICKS + 1;
        gate_out.clear();
        sim.tick_active_towers(&mut gate_out);
        assert!(sim.guard_towers[usize::from(t_slot)].m_bComplete);
        assert!(gate_out
            .iter()
            .any(|c| c.frame_for_slot(0).is_some_and(|f| (f.type0, f.type1) == (17, 23))));

        // Spawn monster within tower range and verify tower attacks it
        let mon_slot = sim
            .spawn_monster(0, 0, [150.0, 0.0, 100.0], None, None, &mut gate_out)
            .unwrap();
        let initial_hp = sim.monsters[usize::from(mon_slot)].m_dwHP;
        sim.tick_count += 40;
        gate_out.clear();
        sim.tick_active_towers(&mut gate_out);
        assert!(sim.monsters[usize::from(mon_slot)].m_dwHP < initial_hp);
        assert!(gate_out
            .iter()
            .any(|c| c.frame_for_slot(0).is_some_and(|f| (f.type0, f.type1) == (5, 15))));

        // Reclaim tower back to inventory
        gate_out.clear();
        sim.pc_BackTowerRequest(
            0,
            &_back_tower_request_clzo {
                dwTowerObjSerial: t_serial,
            },
            &mut gate_out,
        );
        assert!(sim.active_tower_slots.is_empty());
        assert!(sim.players[0].m_dbInven.m_pStorageList[0].m_bLoad);
    }

    #[test]
    fn trap_place_stealth_trigger_and_expire() {
        let mut sim = CMainThread::new(SimConfig::default(), Vec::new());
        sim.m_CombatRng = crate::combat::CombatRng::new(42);
        sim.players[0].m_bLoad = true;
        sim.players[0].m_bLive = true;
        sim.players[0].m_bMapIn = true;
        sim.players[0].m_dwAvatorSerial = 4001;
        sim.players[0].m_fCurPos = [200.0, 0.0, 200.0];
        sim.players[0].m_dbInven.m_pStorageList[0].m_bLoad = true;
        sim.players[0].m_dbInven.m_pStorageList[0].m_wSerial = 601;
        sim.players[0].m_dbInven.m_pStorageList[0].m_wItemIndex = 2;
        sim.players[0].m_dbInven.m_pStorageList[0].m_dwDur = 2;

        let mut gate_out = Vec::new();
        sim.pc_MakeTrapRequest(
            0,
            &_make_trap_request_clzo {
                wSkillIndex: 0,
                zPos: [220, 0, 200],
                wTrapItemSerial: 601,
                wConsumeItemSerial: [0xFFFF; 3],
            },
            &mut gate_out,
        );
        assert_eq!(sim.active_trap_slots.len(), 1);
        assert_eq!(sim.players[0].m_dbInven.m_pStorageList[0].m_dwDur, 1);

        // Arm trap (stealth bTranspar = true)
        sim.tick_count = DEFAULT_BUILD_TICKS + 1;
        gate_out.clear();
        sim.tick_active_traps(&mut gate_out);
        let tr_slot = sim.active_trap_slots[0];
        assert!(sim.traps[usize::from(tr_slot)].m_bTranspar);
        assert!(gate_out
            .iter()
            .any(|c| c.frame_for_slot(0).is_some_and(|f| (f.type0, f.type1) == (4, 35))));

        // Monster walks into reaction radius -> trap triggers AoE damage and despawns
        let mon_slot = sim
            .spawn_monster(0, 0, [225.0, 0.0, 200.0], None, None, &mut gate_out)
            .unwrap();
        let initial_hp = sim.monsters[usize::from(mon_slot)].m_dwHP;
        gate_out.clear();
        sim.tick_active_traps(&mut gate_out);
        assert!(sim.monsters[usize::from(mon_slot)].m_dwHP < initial_hp);
        assert!(sim.active_trap_slots.is_empty());
        assert!(gate_out
            .iter()
            .any(|c| c.frame_for_slot(0).is_some_and(|f| (f.type0, f.type1) == (5, 152))));
        assert!(gate_out
            .iter()
            .any(|c| c.frame_for_slot(0).is_some_and(|f| (f.type0, f.type1) == (3, 208))));

        // Place second trap and verify expiration cleanup
        sim.pc_MakeTrapRequest(
            0,
            &_make_trap_request_clzo {
                wSkillIndex: 0,
                zPos: [215, 0, 200],
                wTrapItemSerial: 601,
                wConsumeItemSerial: [0xFFFF; 3],
            },
            &mut gate_out,
        );
        assert_eq!(sim.active_trap_slots.len(), 1);
        sim.tick_count += DEFAULT_DEPLOY_LIFETIME_TICKS + 10;
        sim.tick_active_traps(&mut gate_out);
        assert!(sim.active_trap_slots.is_empty());
    }
}
