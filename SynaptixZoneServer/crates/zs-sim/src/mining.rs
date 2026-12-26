//! Milestone 8 (`M8`) Mining (`pc_MineStart`, `pc_MineCancle`, `pc_MineComplete`)
//! and Ore Cutting (`pc_OreCutting`, `pc_OreIntoBag`, `pc_CuttingComplete`).
//!
//! Native provenance (`ZoneServer_Regular_1_0_x64 (Default).exe`, `ImageBase = 0x140000000`):
//! - `CNetworkEX::MineStartRequest` @ `0x1401659A0` -> `CPlayer::pc_MineStart` @ `0x140095870` (`[14, 1]` -> `[14, 2]`)
//! - `CNetworkEX::MineCancleRequest` @ `0x140165B90` -> `CPlayer::pc_MineCancle` @ `0x140095E60` (`[14, 3]` -> `[14, 4]`)
//! - `CPlayer::pc_MineComplete` @ `0x140095ED0` -> `SendMsg_MineCompleteResult` @ `0x14009FFA0` (`[14, 6]`)
//! - `CPlayer::pc_OreCutting` @ `0x140096640` -> `SendMsg_OreCuttingResult` @ `0x1400A0090` (`[14, 9]` -> `[14, 10]`)
//! - `COreCuttingTable::GetOreIndexFromRate` @ `0x140097740`

#![allow(non_snake_case, non_camel_case_types)]

use zs_protocol::chipwar_wire::{
    _cutting_complete_request_clzo, _mine_cancle_result_zocl, _mine_complete_result_zocl,
    _mine_start_request_clzo, _mine_start_result_zocl, _ore_cutting_request_clzo,
    _ore_cutting_result_zocl, _ore_cutting_result_zocl_list, _ore_into_bag_request_clzo,
    _ore_into_bag_result_zocl,
};
use zs_protocol::MAX_PLAYER;

use crate::inventory::_STORAGE_LIST_db_con;
use crate::{CMainThread, ClientGateCommand};

/// Default mining cycle duration (`100` ticks = `5.0 s` @ 20 Hz).
pub const DEFAULT_MINE_CYCLE_TICKS: u64 = 100;
/// Dalant processing fee per ore unit cut at the Ore Refiner NPC.
pub const ORE_CUTTING_FEE_PER_UNIT: u32 = 250;
/// Item table code for raw Ore (`tbl_code_ore = 14`).
pub const TBL_CODE_ORE: u8 = 14;
/// Item table code for refined Resources / Talics (`tbl_code_res = 15`).
pub const TBL_CODE_RES: u8 = 15;

/// Per-player active mining & ore-cutting buffer state stored on `CPlayer`.
#[derive(Debug, Clone, Default)]
pub struct PlayerMiningState {
    pub m_bMining: bool,
    pub m_byMineIndex: u8,
    pub m_byOreIndex: u8,
    pub m_wBatterySerial: u16,
    pub m_u64CompleteTick: u64,
    /// Pending refined resource outputs `(wResIndex, amount)` awaiting `[14, 11]` `OreIntoBag`.
    pub m_PendingCutResources: Vec<(u16, u8)>,
}

impl CMainThread {
    /// Native: `CPlayer::pc_MineStart` @ `0x140095870` (`[14, 1]` -> `[14, 2]`).
    pub fn pc_MineStart(
        &mut self,
        slot: u16,
        req: &_mine_start_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bMapIn || !self.players[idx].m_bLive {
            return;
        }
        let race = self.players[idx].race_index();
        if !self.can_enter_core_mine(race) {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _mine_start_result_zocl { byErrCode: 2 }.encode(),
            });
            return;
        }
        if self.players[idx].m_Mining.m_bMining {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _mine_start_result_zocl { byErrCode: 1 }.encode(),
            });
            return;
        }
        // Verify battery item exists in inventory if serial != 0xFFFF
        if req.wBatterySerial != 0xFFFF {
            let has_bat = self.players[idx]
                .m_dbInven
                .find_by_serial(req.wBatterySerial)
                .is_some_and(|i| self.players[idx].m_dbInven.m_pStorageList[i].m_dwDur > 0);
            if !has_bat {
                gate_out.push(ClientGateCommand::SendFrame {
                    slot,
                    frame: _mine_start_result_zocl { byErrCode: 3 }.encode(),
                });
                return;
            }
        }

        self.players[idx].m_Mining.m_bMining = true;
        self.players[idx].m_Mining.m_byMineIndex = req.byMineIndex;
        self.players[idx].m_Mining.m_byOreIndex = req.byOreIndex;
        self.players[idx].m_Mining.m_wBatterySerial = req.wBatterySerial;
        self.players[idx].m_Mining.m_u64CompleteTick =
            self.tick_count.saturating_add(DEFAULT_MINE_CYCLE_TICKS);

        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _mine_start_result_zocl { byErrCode: 0 }.encode(),
        });
    }

    /// Native: `CPlayer::pc_MineCancle` @ `0x140095E60` (`[14, 3]` -> `[14, 4]`).
    pub fn pc_MineCancle(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER {
            return;
        }
        self.players[idx].m_Mining.m_bMining = false;
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _mine_cancle_result_zocl { sDum: 0 }.encode(),
        });
    }

    /// Native: `CPlayer::pc_MineComplete` @ `0x140095ED0` (`[14, 6]`).
    pub fn pc_MineComplete(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_Mining.m_bMining {
            return;
        }
        let ore_index = self.players[idx].m_Mining.m_byOreIndex;
        let bat_serial = self.players[idx].m_Mining.m_wBatterySerial;

        // Deduct 1 durability from battery if present
        let mut bat_left_dur = 0u16;
        if bat_serial != 0xFFFF {
            if let Some(bat_slot) = self.players[idx].m_dbInven.find_by_serial(bat_serial) {
                let item = &mut self.players[idx].m_dbInven.m_pStorageList[bat_slot];
                item.m_dwDur = item.m_dwDur.saturating_sub(1);
                bat_left_dur = item.m_dwDur.min(u64::from(u16::MAX)) as u16;
                if item.m_dwDur == 0 {
                    self.players[idx].m_Mining.m_bMining = false;
                }
            } else {
                self.players[idx].m_Mining.m_bMining = false;
            }
        }

        // Add or stack 1 unit of raw ore into inventory
        let cap = self.players[idx].active_inven_capacity();
        let existing_ore = self.players[idx].m_dbInven.m_pStorageList[..cap]
            .iter()
            .position(|c| {
                c.m_bLoad
                    && c.m_byTableCode == TBL_CODE_ORE
                    && c.m_wItemIndex == u16::from(ore_index)
                    && c.m_dwDur < crate::inventory::MAX_OVERLAP_STACK
            });

        let (ore_serial, ore_dur) = if let Some(s) = existing_ore {
            let item = &mut self.players[idx].m_dbInven.m_pStorageList[s];
            item.m_dwDur = item.m_dwDur.saturating_add(1);
            (item.m_wSerial, item.m_dwDur.min(crate::inventory::MAX_OVERLAP_STACK) as u8)
        } else if let Some(empty) = self.players[idx].m_dbInven.find_empty_slot(cap) {
            let ser = self.players[idx].GetNewItemSerial();
            self.players[idx].m_dbInven.m_pStorageList[empty] = _STORAGE_LIST_db_con {
                m_bLoad: true,
                m_byStorageIndex: empty as u8,
                m_byTableCode: TBL_CODE_ORE,
                m_wItemIndex: u16::from(ore_index),
                m_dwDur: 1,
                m_dwLv: 0,
                m_wSerial: ser,
                m_bLock: false,
                m_byClientIndex: empty as u8,
                m_byCsMethod: 0,
                m_dwT: 0,
            };
            (ser, 1)
        } else {
            self.players[idx].m_Mining.m_bMining = false;
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _mine_complete_result_zocl {
                    byErrCode: 4, // inventory full
                    ..Default::default()
                }
                .encode(),
            });
            return;
        };

        if self.players[idx].m_Mining.m_bMining {
            self.players[idx].m_Mining.m_u64CompleteTick =
                self.tick_count.saturating_add(DEFAULT_MINE_CYCLE_TICKS);
        }

        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _mine_complete_result_zocl {
                byErrCode: 0,
                wEquipLeftDur: 100,
                wBatteryLeftDur: bat_left_dur,
                byOreIndex: ore_index,
                wOreSerial: ore_serial,
                byOreDur: ore_dur,
            }
            .encode(),
        });
    }

    /// Non-blocking per-tick mining completion sweep.
    pub fn tick_player_mining(&mut self, gate_out: &mut Vec<ClientGateCommand>) {
        let now = self.tick_count;
        let mut ready_slots = Vec::new();
        for slot in 0..MAX_PLAYER as u16 {
            let p = &self.players[usize::from(slot)];
            if p.m_bMapIn && p.m_bLive && p.m_Mining.m_bMining && now >= p.m_Mining.m_u64CompleteTick
            {
                ready_slots.push(slot);
            }
        }
        for slot in ready_slots {
            self.pc_MineComplete(slot, gate_out);
        }
    }

    /// Native: `CPlayer::pc_OreCutting` @ `0x140096640` (`[14, 9]` -> `[14, 10]`).
    /// Consumes `byProcessNum` ore units + Dalant processing fee and yields refined resources
    /// using `OreCutting.dat` record count when loaded (or deterministic fallback rates).
    pub fn pc_OreCutting(
        &mut self,
        slot: u16,
        req: &_ore_cutting_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bMapIn || !self.players[idx].m_bLive {
            return;
        }
        let count = req.byProcessNum.clamp(1, crate::inventory::MAX_OVERLAP_STACK as u8);
        let Some(inv_idx) = self.players[idx].m_dbInven.find_by_serial(req.wOreSerial) else {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _ore_cutting_result_zocl {
                    byErrCode: 1,
                    ..Default::default()
                }
                .encode(),
            });
            return;
        };
        let ore_item = &self.players[idx].m_dbInven.m_pStorageList[inv_idx];
        if !ore_item.m_bLoad || ore_item.m_byTableCode != TBL_CODE_ORE || ore_item.m_dwDur < u64::from(count)
        {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _ore_cutting_result_zocl {
                    byErrCode: 2,
                    ..Default::default()
                }
                .encode(),
            });
            return;
        }
        let fee = ORE_CUTTING_FEE_PER_UNIT.saturating_mul(u32::from(count));
        if self.players[idx].m_dwDalant < fee {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _ore_cutting_result_zocl {
                    byErrCode: 3,
                    ..Default::default()
                }
                .encode(),
            });
            return;
        }

        let ore_index = ore_item.m_wItemIndex;
        let left_ore = ore_item.m_dwDur.saturating_sub(u64::from(count));
        if left_ore == 0 {
            self.players[idx].m_dbInven.m_pStorageList[inv_idx] = _STORAGE_LIST_db_con::default();
        } else {
            self.players[idx].m_dbInven.m_pStorageList[inv_idx].m_dwDur = left_ore;
        }
        self.players[idx].m_dwDalant = self.players[idx].m_dwDalant.saturating_sub(fee);
        let left_dalant = self.players[idx].m_dwDalant;

        // Deterministic roll against `OreCutting.dat` pool size (or 16 default refined resource IDs)
        let pool_mod = self
            .data_tables
            .as_deref()
            .map(|t| t.m_tblOreCutting.record_count().clamp(4, 64) as u32)
            .unwrap_or(16);

        let mut res_list = Vec::new();
        for _ in 0..count {
            let res_idx = ((ore_index as u32 * 3 + self.m_CombatRng.next_range_u32(pool_mod))
                % pool_mod) as u16;
            if let Some(entry) = res_list
                .iter_mut()
                .find(|e: &&mut _ore_cutting_result_zocl_list| e.wResIndex == res_idx)
            {
                entry.byAddAmount = entry.byAddAmount.saturating_add(1);
            } else {
                res_list.push(_ore_cutting_result_zocl_list {
                    wResIndex: res_idx,
                    byAddAmount: 1,
                });
            }
        }

        self.players[idx].m_Mining.m_PendingCutResources = res_list
            .iter()
            .map(|e| (e.wResIndex, e.byAddAmount))
            .collect();

        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _ore_cutting_result_zocl {
                byErrCode: 0,
                byLeftNum: left_ore.min(crate::inventory::MAX_OVERLAP_STACK) as u8,
                dwLeftDalant: left_dalant,
                dwConsumDalant: fee,
                ResList: res_list,
            }
            .encode(),
        });
    }

    /// Native: `CNetworkEX::OreIntoBagRequest` (`[14, 11]` -> `[14, 12]`).
    pub fn pc_OreIntoBag(
        &mut self,
        slot: u16,
        req: &_ore_into_bag_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bMapIn {
            return;
        }
        let Some(pos) = self.players[idx]
            .m_Mining
            .m_PendingCutResources
            .iter()
            .position(|&(res_id, amt)| res_id == req.wResIndex && amt >= req.byAddAmount)
        else {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _ore_into_bag_result_zocl {
                    byErrCode: 1,
                    ..Default::default()
                }
                .encode(),
            });
            return;
        };

        let cap = self.players[idx].active_inven_capacity();
        let Some(empty) = self.players[idx].m_dbInven.find_empty_slot(cap) else {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _ore_into_bag_result_zocl {
                    byErrCode: 2,
                    ..Default::default()
                }
                .encode(),
            });
            return;
        };

        let rem = self.players[idx].m_Mining.m_PendingCutResources[pos]
            .1
            .saturating_sub(req.byAddAmount);
        if rem == 0 {
            self.players[idx].m_Mining.m_PendingCutResources.remove(pos);
        } else {
            self.players[idx].m_Mining.m_PendingCutResources[pos].1 = rem;
        }

        let new_serial = self.players[idx].GetNewItemSerial();
        self.players[idx].m_dbInven.m_pStorageList[empty] = _STORAGE_LIST_db_con {
            m_bLoad: true,
            m_byStorageIndex: empty as u8,
            m_byTableCode: TBL_CODE_RES,
            m_wItemIndex: req.wResIndex,
            m_dwDur: u64::from(req.byAddAmount.max(1)),
            m_dwLv: 0,
            m_wSerial: new_serial,
            m_bLock: false,
            m_byClientIndex: empty as u8,
            m_byCsMethod: 0,
            m_dwT: 0,
        };

        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _ore_into_bag_result_zocl {
                byErrCode: 0,
                wNewSerial: new_serial,
                byCsMethod: 0,
                dwT: 0,
            }
            .encode(),
        });
    }

    /// Native: `CNetworkEX::CuttingCompleteRequest` (`[14, 13]`).
    pub fn pc_CuttingComplete(&mut self, slot: u16, _req: &_cutting_complete_request_clzo) {
        let idx = usize::from(slot);
        if idx < MAX_PLAYER {
            self.players[idx].m_Mining.m_PendingCutResources.clear();
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::combat::CombatRng;
    use crate::SimConfig;

    #[test]
    fn mining_cycle_ore_cutting_and_move_into_bag() {
        let mut sim = CMainThread::new(SimConfig::default(), Vec::new());
        sim.m_CombatRng = CombatRng::new(77);
        sim.players[0].m_bLoad = true;
        sim.players[0].m_bLive = true;
        sim.players[0].m_bMapIn = true;
        sim.players[0].m_dwDalant = 50_000;

        // Place mining battery (serial 90, dur 10) in slot 0
        sim.players[0].m_dbInven.m_pStorageList[0] = _STORAGE_LIST_db_con {
            m_bLoad: true,
            m_byStorageIndex: 0,
            m_byTableCode: 16,
            m_wItemIndex: 1,
            m_dwDur: 10,
            m_wSerial: 90,
            ..Default::default()
        };

        let mut out = Vec::new();
        sim.pc_MineStart(
            0,
            &_mine_start_request_clzo {
                byMineIndex: 1,
                byOreIndex: 2,
                wBatterySerial: 90,
            },
            &mut out,
        );
        assert!(sim.players[0].m_Mining.m_bMining);
        assert_eq!(out[0].frame_for_slot(0).unwrap().payload[0], 0);

        // Advance ticks to complete 1 mining cycle
        sim.tick_count = DEFAULT_MINE_CYCLE_TICKS;
        out.clear();
        sim.tick_player_mining(&mut out);
        assert_eq!(sim.players[0].m_dbInven.m_pStorageList[0].m_dwDur, 9);
        assert!(out
            .iter()
            .filter_map(|c| c.frame_for_slot(0))
            .any(|f| (f.type0, f.type1) == (14, 6) && f.payload[0] == 0));

        // Find mined ore serial & cut it
        let ore_serial = sim.players[0]
            .m_dbInven
            .m_pStorageList
            .iter()
            .find(|c| c.m_bLoad && c.m_byTableCode == TBL_CODE_ORE)
            .map(|c| c.m_wSerial)
            .unwrap();
        out.clear();
        sim.pc_OreCutting(
            0,
            &_ore_cutting_request_clzo {
                byCuttingHouse: 0,
                wOreSerial: ore_serial,
                byProcessNum: 1,
            },
            &mut out,
        );
        assert_eq!(sim.players[0].m_dwDalant, 50_000 - ORE_CUTTING_FEE_PER_UNIT);
        assert!(!sim.players[0].m_Mining.m_PendingCutResources.is_empty());

        let (res_idx, amt) = sim.players[0].m_Mining.m_PendingCutResources[0];
        out.clear();
        sim.pc_OreIntoBag(
            0,
            &_ore_into_bag_request_clzo {
                wResIndex: res_idx,
                wSerial: 0,
                byAddAmount: amt,
            },
            &mut out,
        );
        assert!(out
            .iter()
            .filter_map(|c| c.frame_for_slot(0))
            .any(|f| (f.type0, f.type1) == (14, 12) && f.payload[0] == 0));
    }
}
