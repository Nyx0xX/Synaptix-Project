//! Milestone 7 (`M7`) Bellato MAU (`CUnitFrame` / `CParkingUnit`) lifecycle engine:
//! purchase, sell, part tuning, repair, bullet/pack refill, delivery, return, mount/dismount,
//! unit combat (`pc_PlayAttack_Unit`), and configurable 0-HP destruction policy
//! (`SimConfig::mau_key_destroy_on_zero_hp`, default `false` = AoP 4.15 NPC-repairable).
//!
//! Native provenance (`ZoneServer_Regular_1_0_x64 (Default).exe`, `ImageBase = 0x140000000`):
//! - `CPlayer::pc_UnitFrameBuyRequest` @ `0x1400BD6E0` (`[23, 1]` -> `[23, 2]`)
//! - `CPlayer::pc_UnitSellRequest` @ `0x1400BDF00` (`[23, 3]` -> `[23, 4]`)
//! - `CPlayer::pc_UnitPartTuningRequest` @ `0x1400BE500` (`[23, 5]` -> `[23, 6]`)
//! - `CPlayer::pc_UnitFrameRepairRequest` @ `0x1400BF000` (`[23, 7]` -> `[23, 8]`)
//! - `CPlayer::pc_UnitBulletFillRequest` @ `0x1400BF5E0` (`[23, 9]` -> `[23, 10]`)
//! - `CPlayer::pc_UnitPackFillRequest` @ `0x1400BFD00` (`[23, 11]` -> `[23, 12]`)
//! - `CPlayer::pc_UnitBulletReplaceRequest` @ `0x1400C0430` (`[23, 23]` -> `[23, 24]`)
//! - `CPlayer::pc_UnitDeliveryRequest` @ `0x1400C0550` (`[23, 13]` -> `[23, 14]` + `[3, 21]`)
//! - `CPlayer::pc_UnitReturnRequest` @ `0x1400C0C20` (`[23, 15]` -> `[23, 16]` + `[3, 29]`)
//! - `CPlayer::pc_UnitTakeRequest` @ `0x1400C0DC0` (`[23, 17]` -> `[23, 18]` + `[3, 35]`)
//! - `CPlayer::pc_UnitLeaveRequest` @ `0x1400C1110` (`[23, 19]` -> `[23, 20]` + `[3, 35]`)
//! - `CPlayer::pc_PlayAttack_Unit` @ `0x1400560B0` (`[5, 4]` -> `[5, 10]`)
//! - `CPlayer::SendMsg_UnitDestroy` @ `0x14009F000` (`[23, 26]`)

#![allow(non_snake_case, non_camel_case_types)]

use zs_protocol::init_wire::{float_to_short3, _unit_download_result_zocl_list};
use zs_protocol::monster_wire::OBJ_ID_MONSTER;
use zs_protocol::stat_uncap::_attack_dam_list_t_32;
use zs_protocol::summon_wire::{
    MAX_UNIT_PARTS, MAX_UNIT_SLOTS, MAX_UNIT_SPARE_PACKS, _UNIT_DB_BASE_LIST,
    _attack_unit_request_clzo, _attack_unit_result_zocl, _other_unit_ride_change_zocl,
    _parkingunit_create_zocl, _parkingunit_destroy_zocl, _parkingunit_fixpositon_zocl,
    _unit_bullet_fill_request_clzo, _unit_bullet_fill_result_zocl,
    _unit_bullet_replace_request_clzo, _unit_bullet_replace_result_zocl,
    _unit_delivery_request_clzo, _unit_delivery_result_zocl, _unit_destroy_inform_zocl,
    _unit_frame_buy_request_clzo, _unit_frame_buy_result_zocl, _unit_frame_repair_request_clzo,
    _unit_frame_repair_result_zocl, _unit_leave_request_clzo, _unit_leave_result_zocl,
    _unit_pack_fill_request_clzo, _unit_pack_fill_result_zocl, _unit_part_tuning_request_clzo,
    _unit_part_tuning_result_zocl, _unit_return_result_zocl, _unit_sell_request_clzo,
    _unit_sell_result_zocl, _unit_take_result_zocl,
};
use zs_protocol::MAX_PLAYER;

use crate::combat::{calc_gen_damage_params, GenDamageParams};
use crate::{CMainThread, ClientGateCommand};

/// Base serial prefix for deployed `CParkingUnit` world entities (`0x4000_0001..`).
pub const PARKING_UNIT_SERIAL_BASE: u32 = 0x4000_0001;

/// Default MAU frame base price in Dalant when `.dat` table is absent in unit tests.
pub const DEFAULT_MAU_FRAME_PRICE: u32 = 150_000;
/// Default MAU max gauge (HP) per frame tier.
pub const DEFAULT_MAU_MAX_GAUGE: u32 = 60_000;
/// Default MAU part tuning price per part in Dalant.
pub const DEFAULT_MAU_PART_PRICE: u32 = 25_000;
/// Default MAU bullet refill cost in Dalant.
pub const DEFAULT_MAU_BULLET_PRICE: u32 = 5_000;
/// Default MAU delivery fee in Dalant.
pub const DEFAULT_MAU_DELIVERY_FEE: u32 = 1_000;

/// Bellato MAU key slot persisted on `CPlayer::m_UnitSlots[4]`.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct UnitKeySlot {
    pub m_bySlotIndex: u8,
    pub m_byFrame: u8,
    pub m_wKeySerial: u16,
    pub m_dwGauge: u32,
    pub m_dwMaxGauge: u32,
    pub m_byPart: [u8; MAX_UNIT_PARTS],
    pub m_dwBullet: [u32; 2],
    pub m_dwSpare: [u32; MAX_UNIT_SPARE_PACKS],
    pub m_nPullingFee: i32,
    pub m_dwCutTime: u32,
    pub m_wBooster: u16,
    pub m_bDestroyed: bool,
}

impl Default for UnitKeySlot {
    fn default() -> Self {
        Self {
            m_bySlotIndex: 0,
            m_byFrame: 0xFF,
            m_wKeySerial: 0xFFFF,
            m_dwGauge: 0,
            m_dwMaxGauge: DEFAULT_MAU_MAX_GAUGE,
            m_byPart: [0xFF; MAX_UNIT_PARTS],
            m_dwBullet: [0; 2],
            m_dwSpare: [0; MAX_UNIT_SPARE_PACKS],
            m_nPullingFee: 0,
            m_dwCutTime: 0,
            m_wBooster: 0,
            m_bDestroyed: false,
        }
    }
}

impl UnitKeySlot {
    #[inline]
    pub fn is_occupied(&self) -> bool {
        self.m_byFrame != 0xFF && !self.m_bDestroyed
    }

    pub fn to_db_wire(&self) -> _UNIT_DB_BASE_LIST {
        _UNIT_DB_BASE_LIST {
            bySlotIndex: self.m_bySlotIndex,
            byFrame: if self.m_bDestroyed {
                0xFF
            } else {
                self.m_byFrame
            },
            dwGauge: self.m_dwGauge,
            byPart: self.m_byPart,
            dwBullet: self.m_dwBullet,
            dwSpare: self.m_dwSpare,
            nPullingFee: self.m_nPullingFee,
            dwCutTime: self.m_dwCutTime,
            wBooster: self.m_wBooster,
        }
    }

    pub fn to_download_wire(&self) -> _unit_download_result_zocl_list {
        _unit_download_result_zocl_list {
            bySlotIndex: self.m_bySlotIndex,
            UnitData: self.to_db_wire().to_bytes(),
        }
    }
}

/// Active parked Bellato MAU in the world (`class CParkingUnit`, `Create` @ `0x1401100F0`).
#[derive(Debug, Clone)]
pub struct CParkingUnit {
    pub m_wIndex: u16,
    pub m_bLive: bool,
    pub m_dwObjSerial: u32,
    pub m_wOwnerSlot: u16,
    pub m_dwOwnerSerial: u32,
    pub m_byUnitSlotIndex: u8,
    pub m_byFrame: u8,
    pub m_byPart: [u8; MAX_UNIT_PARTS],
    pub m_wMapIndex: u16,
    pub m_fCurPos: [f32; 3],
}

impl CParkingUnit {
    pub fn empty(slot: u16) -> Self {
        Self {
            m_wIndex: slot,
            m_bLive: false,
            m_dwObjSerial: 0,
            m_wOwnerSlot: slot,
            m_dwOwnerSerial: 0,
            m_byUnitSlotIndex: 0xFF,
            m_byFrame: 0xFF,
            m_byPart: [0xFF; MAX_UNIT_PARTS],
            m_wMapIndex: 0,
            m_fCurPos: [0.0; 3],
        }
    }

    pub fn clear(&mut self) {
        let idx = self.m_wIndex;
        *self = Self::empty(idx);
    }
}

#[inline]
fn money_array_dalant(dalant: u32) -> [u32; 7] {
    [dalant, 0, 0, 0, 0, 0, 0]
}

impl CMainThread {
    /// Native: `CPlayer::pc_UnitFrameBuyRequest` @ `0x1400BD6E0` (`[23, 1]` -> `[23, 2]`).
    pub fn pc_UnitFrameBuyRequest(
        &mut self,
        slot: u16,
        req: &_unit_frame_buy_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bMapIn || !self.players[idx].m_bLive {
            return;
        }
        // Bellato race only (`race_index() == 0`)
        if self.players[idx].race_index() != 0 {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _unit_frame_buy_result_zocl {
                    byRetCode: 1,
                    ..Default::default()
                }
                .encode(),
            });
            return;
        }
        let Some(free_slot) = self.players[idx]
            .m_UnitSlots
            .iter()
            .position(|u| !u.is_occupied())
        else {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _unit_frame_buy_result_zocl {
                    byRetCode: 2,
                    ..Default::default()
                }
                .encode(),
            });
            return;
        };

        let price = DEFAULT_MAU_FRAME_PRICE;
        if self.players[idx].m_dwDalant < price {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _unit_frame_buy_result_zocl {
                    byRetCode: 3,
                    ..Default::default()
                }
                .encode(),
            });
            return;
        }
        self.players[idx].m_dwDalant = self.players[idx].m_dwDalant.saturating_sub(price);
        let key_serial = self.players[idx].GetNewItemSerial();
        let max_gauge = DEFAULT_MAU_MAX_GAUGE.saturating_add(u32::from(req.byFrameCode) * 15_000);
        self.players[idx].m_UnitSlots[free_slot] = UnitKeySlot {
            m_bySlotIndex: free_slot as u8,
            m_byFrame: req.byFrameCode,
            m_wKeySerial: key_serial,
            m_dwGauge: max_gauge,
            m_dwMaxGauge: max_gauge,
            m_byPart: [0; MAX_UNIT_PARTS],
            m_dwBullet: [500, 500],
            m_dwSpare: [0; MAX_UNIT_SPARE_PACKS],
            m_nPullingFee: 0,
            m_dwCutTime: 0,
            m_wBooster: 500,
            m_bDestroyed: false,
        };
        let left_dalant = self.players[idx].m_dwDalant;

        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _unit_frame_buy_result_zocl {
                byRetCode: 0,
                byFrameCode: req.byFrameCode,
                byAddUnitSlot: free_slot as u8,
                byKeyIndex: req.byFrameCode,
                wKeySerial: key_serial,
                dwLeftMoney: money_array_dalant(left_dalant),
                dwConsumMoney: money_array_dalant(price),
            }
            .encode(),
        });
    }

    /// Native: `CPlayer::pc_UnitSellRequest` @ `0x1400BDF00` (`[23, 3]` -> `[23, 4]`).
    pub fn pc_UnitSellRequest(
        &mut self,
        slot: u16,
        req: &_unit_sell_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        let u_slot = usize::from(req.bySlotIndex);
        if idx >= MAX_PLAYER || u_slot >= MAX_UNIT_SLOTS || !self.players[idx].m_bMapIn {
            return;
        }
        if !self.players[idx].m_UnitSlots[u_slot].is_occupied()
            || self.players[idx].m_MountedUnitSlot == Some(req.bySlotIndex)
        {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _unit_sell_result_zocl {
                    byRetCode: 1,
                    bySlotIndex: req.bySlotIndex,
                    ..Default::default()
                }
                .encode(),
            });
            return;
        }
        let refund = DEFAULT_MAU_FRAME_PRICE / 2;
        let key_serial = self.players[idx].m_UnitSlots[u_slot].m_wKeySerial;
        self.players[idx].m_UnitSlots[u_slot] = UnitKeySlot {
            m_bySlotIndex: req.bySlotIndex,
            ..Default::default()
        };
        self.players[idx].m_dwDalant = self.players[idx].m_dwDalant.saturating_add(refund);
        let left_dalant = self.players[idx].m_dwDalant;

        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _unit_sell_result_zocl {
                byRetCode: 0,
                bySlotIndex: req.bySlotIndex,
                wKeySerial: key_serial,
                dwNonPayDalant: 0,
                nAddMoney: [refund as i32, 0, 0, 0, 0, 0, 0],
                dwLeftMoney: money_array_dalant(left_dalant),
            }
            .encode(),
        });
    }

    /// Native: `CPlayer::pc_UnitPartTuningRequest` @ `0x1400BE500` (`[23, 5]` -> `[23, 6]`).
    pub fn pc_UnitPartTuningRequest(
        &mut self,
        slot: u16,
        req: &_unit_part_tuning_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        let u_slot = usize::from(req.bySlotIndex);
        if idx >= MAX_PLAYER || u_slot >= MAX_UNIT_SLOTS || !self.players[idx].m_bMapIn {
            return;
        }
        if !self.players[idx].m_UnitSlots[u_slot].is_occupied() {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _unit_part_tuning_result_zocl {
                    byRetCode: 1,
                    bySlotIndex: req.bySlotIndex,
                    ..Default::default()
                }
                .encode(),
            });
            return;
        }
        let cost = (req.TuningList.len() as u32).saturating_mul(DEFAULT_MAU_PART_PRICE);
        if self.players[idx].m_dwDalant < cost {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _unit_part_tuning_result_zocl {
                    byRetCode: 2,
                    bySlotIndex: req.bySlotIndex,
                    ..Default::default()
                }
                .encode(),
            });
            return;
        }
        self.players[idx].m_dwDalant = self.players[idx].m_dwDalant.saturating_sub(cost);
        let unit = &mut self.players[idx].m_UnitSlots[u_slot];
        for td in &req.TuningList {
            let p_idx = usize::from(td.byPartCode);
            if p_idx < MAX_UNIT_PARTS {
                unit.m_byPart[p_idx] = td.byPartIndex;
            }
        }
        let parts = unit.m_byPart;
        let bullets = unit.m_dwBullet;
        let left_dalant = self.players[idx].m_dwDalant;

        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _unit_part_tuning_result_zocl {
                byRetCode: 0,
                bySlotIndex: req.bySlotIndex,
                byPart: parts,
                dwBullet: bullets,
                nCost: [cost as i32, 0, 0, 0, 0, 0, 0],
                dwLeftMoney: money_array_dalant(left_dalant),
            }
            .encode(),
        });
    }

    /// Native: `CPlayer::pc_UnitFrameRepairRequest` @ `0x1400BF000` (`[23, 7]` -> `[23, 8]`).
    pub fn pc_UnitFrameRepairRequest(
        &mut self,
        slot: u16,
        req: &_unit_frame_repair_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        let u_slot = usize::from(req.bySlotIndex);
        if idx >= MAX_PLAYER || u_slot >= MAX_UNIT_SLOTS || !self.players[idx].m_bMapIn {
            return;
        }
        let unit = &self.players[idx].m_UnitSlots[u_slot];
        if !unit.is_occupied() {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _unit_frame_repair_result_zocl {
                    byRetCode: 1,
                    bySlotIndex: req.bySlotIndex,
                    ..Default::default()
                }
                .encode(),
            });
            return;
        }
        let missing_hp = unit.m_dwMaxGauge.saturating_sub(unit.m_dwGauge);
        let repair_cost = missing_hp / 2;
        if self.players[idx].m_dwDalant < repair_cost {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _unit_frame_repair_result_zocl {
                    byRetCode: 2,
                    bySlotIndex: req.bySlotIndex,
                    dwNewGauge: unit.m_dwGauge,
                    dwConsumDalant: 0,
                    dwLeftDalant: self.players[idx].m_dwDalant,
                }
                .encode(),
            });
            return;
        }
        self.players[idx].m_dwDalant = self.players[idx].m_dwDalant.saturating_sub(repair_cost);
        let max_g = self.players[idx].m_UnitSlots[u_slot].m_dwMaxGauge;
        self.players[idx].m_UnitSlots[u_slot].m_dwGauge = max_g;
        let left_dalant = self.players[idx].m_dwDalant;

        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _unit_frame_repair_result_zocl {
                byRetCode: 0,
                bySlotIndex: req.bySlotIndex,
                dwNewGauge: max_g,
                dwConsumDalant: repair_cost,
                dwLeftDalant: left_dalant,
            }
            .encode(),
        });
    }

    /// Native: `CPlayer::pc_UnitBulletFillRequest` @ `0x1400BF5E0` (`[23, 9]` -> `[23, 10]`).
    pub fn pc_UnitBulletFillRequest(
        &mut self,
        slot: u16,
        req: &_unit_bullet_fill_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        let u_slot = usize::from(req.bySlotIndex);
        if idx >= MAX_PLAYER || u_slot >= MAX_UNIT_SLOTS || !self.players[idx].m_bMapIn {
            return;
        }
        if !self.players[idx].m_UnitSlots[u_slot].is_occupied()
            || self.players[idx].m_dwDalant < DEFAULT_MAU_BULLET_PRICE
        {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _unit_bullet_fill_result_zocl {
                    byRetCode: 1,
                    bySlotIndex: req.bySlotIndex,
                    ..Default::default()
                }
                .encode(),
            });
            return;
        }
        self.players[idx].m_dwDalant = self.players[idx]
            .m_dwDalant
            .saturating_sub(DEFAULT_MAU_BULLET_PRICE);
        let unit = &mut self.players[idx].m_UnitSlots[u_slot];
        for i in 0..2 {
            if req.wBulletIndex[i] != 0xFFFF {
                unit.m_dwBullet[i] = 1_000;
            }
        }
        let left = self.players[idx].m_dwDalant;
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _unit_bullet_fill_result_zocl {
                byRetCode: 0,
                bySlotIndex: req.bySlotIndex,
                wBulletIndex: req.wBulletIndex,
                dwComsumMoney: money_array_dalant(DEFAULT_MAU_BULLET_PRICE),
                dwLeftMoney: money_array_dalant(left),
            }
            .encode(),
        });
    }

    /// Native: `CPlayer::pc_UnitPackFillRequest` @ `0x1400BFD00` (`[23, 11]` -> `[23, 12]`).
    pub fn pc_UnitPackFillRequest(
        &mut self,
        slot: u16,
        req: &_unit_pack_fill_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        let u_slot = usize::from(req.bySlotIndex);
        if idx >= MAX_PLAYER || u_slot >= MAX_UNIT_SLOTS || !self.players[idx].m_bMapIn {
            return;
        }
        let cost = (req.List.len() as u32).saturating_mul(DEFAULT_MAU_BULLET_PRICE);
        if !self.players[idx].m_UnitSlots[u_slot].is_occupied()
            || self.players[idx].m_dwDalant < cost
        {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _unit_pack_fill_result_zocl {
                    byRetCode: 1,
                    bySlotIndex: req.bySlotIndex,
                    ..Default::default()
                }
                .encode(),
            });
            return;
        }
        self.players[idx].m_dwDalant = self.players[idx].m_dwDalant.saturating_sub(cost);
        let unit = &mut self.players[idx].m_UnitSlots[u_slot];
        for item in &req.List {
            let sp = usize::from(item.bySpareIndex);
            if sp < MAX_UNIT_SPARE_PACKS {
                unit.m_dwSpare[sp] = 1_000;
            }
        }
        let left = self.players[idx].m_dwDalant;
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _unit_pack_fill_result_zocl {
                byRetCode: 0,
                bySlotIndex: req.bySlotIndex,
                dwComsumMoney: money_array_dalant(cost),
                dwLeftMoney: money_array_dalant(left),
                List: req.List.clone(),
            }
            .encode(),
        });
    }

    /// Native: `CPlayer::pc_UnitBulletReplaceRequest` @ `0x1400C0430` (`[23, 23]` -> `[23, 24]`).
    pub fn pc_UnitBulletReplaceRequest(
        &mut self,
        slot: u16,
        req: &_unit_bullet_replace_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        let u_slot = usize::from(req.bySlotIndex);
        let sp = usize::from(req.byPackIndex);
        let bp = usize::from(req.byBulletPart);
        if idx >= MAX_PLAYER
            || u_slot >= MAX_UNIT_SLOTS
            || sp >= MAX_UNIT_SPARE_PACKS
            || bp >= 2
            || !self.players[idx].m_UnitSlots[u_slot].is_occupied()
            || self.players[idx].m_UnitSlots[u_slot].m_dwSpare[sp] == 0
        {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _unit_bullet_replace_result_zocl { byRetCode: 1 }.encode(),
            });
            return;
        }
        let unit = &mut self.players[idx].m_UnitSlots[u_slot];
        let spare_amt = unit.m_dwSpare[sp];
        unit.m_dwSpare[sp] = 0;
        unit.m_dwBullet[bp] = spare_amt;
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _unit_bullet_replace_result_zocl { byRetCode: 0 }.encode(),
        });
    }

    /// Native: `CPlayer::pc_UnitDeliveryRequest` @ `0x1400C0550` (`[23, 13]` -> `[23, 14]` + `[3, 21]`).
    pub fn pc_UnitDeliveryRequest(
        &mut self,
        slot: u16,
        req: &_unit_delivery_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        let u_slot = usize::from(req.bySlotIndex);
        if idx >= MAX_PLAYER || u_slot >= MAX_UNIT_SLOTS || !self.players[idx].m_bMapIn {
            return;
        }
        let unit = self.players[idx].m_UnitSlots[u_slot];
        if !unit.is_occupied()
            || unit.m_dwGauge == 0
            || self.parking_units[idx].m_bLive
            || self.players[idx].m_MountedUnitSlot.is_some()
            || self.players[idx].m_dwDalant < DEFAULT_MAU_DELIVERY_FEE
        {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _unit_delivery_result_zocl {
                    byRetCode: 1,
                    bySlotIndex: req.bySlotIndex,
                    ..Default::default()
                }
                .encode(),
            });
            return;
        }

        self.players[idx].m_dwDalant = self.players[idx]
            .m_dwDalant
            .saturating_sub(DEFAULT_MAU_DELIVERY_FEE);
        let left_dalant = self.players[idx].m_dwDalant;
        let owner_serial = self.players[idx].m_dwAvatorSerial;
        let map_idx = self.players[idx].m_wMapIndex;
        let spawn_pos = [
            f32::from(req.zUnitNewPos[0]),
            f32::from(req.zUnitNewPos[1]),
            f32::from(req.zUnitNewPos[2]),
        ];

        let serial = self.next_parking_unit_serial;
        self.next_parking_unit_serial = self
            .next_parking_unit_serial
            .wrapping_add(1)
            .max(PARKING_UNIT_SERIAL_BASE);

        self.parking_units[idx] = CParkingUnit {
            m_wIndex: slot,
            m_bLive: true,
            m_dwObjSerial: serial,
            m_wOwnerSlot: slot,
            m_dwOwnerSerial: owner_serial,
            m_byUnitSlotIndex: req.bySlotIndex,
            m_byFrame: unit.m_byFrame,
            m_byPart: unit.m_byPart,
            m_wMapIndex: map_idx,
            m_fCurPos: spawn_pos,
        };
        if !self.active_parking_unit_slots.contains(&slot) {
            self.active_parking_unit_slots.push(slot);
        }

        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _unit_delivery_result_zocl {
                byRetCode: 0,
                bySlotIndex: req.bySlotIndex,
                byTransDistCode: 0,
                dwParkingUnitSerial: serial,
                dwPayDalant: DEFAULT_MAU_DELIVERY_FEE,
                dwLeftDalant: left_dalant,
            }
            .encode(),
        });

        let aoi = self.gather_entity_aoi(map_idx, spawn_pos, Some(slot));
        gate_out.push(ClientGateCommand::CircleReport {
            recipients: aoi,
            except_slot: None,
            frame: _parkingunit_create_zocl {
                wObjIndex: slot,
                dwObjSerial: serial,
                byCreateType: 0,
                byFrame: unit.m_byFrame,
                byPart: unit.m_byPart,
                dwOwerSerial: owner_serial,
                zPos: req.zUnitNewPos,
                byTransDistCode: 0,
            }
            .encode(),
        });
    }

    /// Native: `CPlayer::pc_UnitReturnRequest` @ `0x1400C0C20` (`[23, 15]` -> `[23, 16]` + `[3, 29]`).
    pub fn pc_UnitReturnRequest(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.parking_units[idx].m_bLive {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _unit_return_result_zocl {
                    byRetCode: 1,
                    dwPayDalant: 0,
                    dwNewDalant: if idx < MAX_PLAYER {
                        self.players[idx].m_dwDalant
                    } else {
                        0
                    },
                }
                .encode(),
            });
            return;
        }
        self.despawn_parking_unit(slot, 0, gate_out);
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _unit_return_result_zocl {
                byRetCode: 0,
                dwPayDalant: 0,
                dwNewDalant: self.players[idx].m_dwDalant,
            }
            .encode(),
        });
    }

    /// Native: `CParkingUnit::Destroy` @ `0x140110230` + `SendMsg_Destroy` @ `0x1401104D0` (`[3, 29]`).
    pub fn despawn_parking_unit(
        &mut self,
        slot: u16,
        destroy_code: u8,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.parking_units[idx].m_bLive {
            return;
        }
        let pu = self.parking_units[idx].clone();
        self.parking_units[idx].clear();
        self.active_parking_unit_slots.retain(|&s| s != slot);

        let aoi = self.gather_entity_aoi(pu.m_wMapIndex, pu.m_fCurPos, Some(slot));
        gate_out.push(ClientGateCommand::CircleReport {
            recipients: aoi,
            except_slot: None,
            frame: _parkingunit_destroy_zocl {
                wObjIndex: slot,
                dwObjSerial: pu.m_dwObjSerial,
                byDestroyCode: destroy_code,
            }
            .encode(),
        });
    }

    /// Native: `CPlayer::pc_UnitTakeRequest` @ `0x1400C0DC0` (`[23, 17]` -> `[23, 18]` + `[3, 35]`).
    pub fn pc_UnitTakeRequest(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER
            || !self.players[idx].m_bMapIn
            || !self.players[idx].m_bLive
            || !self.parking_units[idx].m_bLive
            || self.players[idx].m_MountedUnitSlot.is_some()
        {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _unit_take_result_zocl { byRetCode: 1 }.encode(),
            });
            return;
        }
        let unit_slot = self.parking_units[idx].m_byUnitSlotIndex;
        let unit_serial = self.parking_units[idx].m_dwObjSerial;
        let unit_pos = self.parking_units[idx].m_fCurPos;
        if usize::from(unit_slot) >= MAX_UNIT_SLOTS
            || self.players[idx].m_UnitSlots[usize::from(unit_slot)].m_dwGauge == 0
        {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _unit_take_result_zocl { byRetCode: 2 }.encode(),
            });
            return;
        }

        self.break_cloak_booster(slot, gate_out);
        self.despawn_parking_unit(slot, 1, gate_out);
        self.players[idx].m_MountedUnitSlot = Some(unit_slot);
        self.players[idx].m_wEquipVer = self.players[idx].m_wEquipVer.wrapping_add(1);
        self.players[idx].m_fCurPos = unit_pos;

        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _unit_take_result_zocl { byRetCode: 0 }.encode(),
        });

        let aoi = self.gather_entity_aoi(
            self.players[idx].m_wMapIndex,
            self.players[idx].m_fCurPos,
            Some(slot),
        );
        gate_out.push(ClientGateCommand::CircleReport {
            recipients: aoi,
            except_slot: None,
            frame: _other_unit_ride_change_zocl {
                wIndex: slot,
                dwSerial: self.players[idx].m_dwAvatorSerial,
                wEquipVer: self.players[idx].m_wEquipVer,
                bTake: true,
                dwUnitSerial: unit_serial,
                zNewPos: float_to_short3(unit_pos),
            }
            .encode(),
        });
    }

    /// Native: `CPlayer::pc_UnitLeaveRequest` @ `0x1400C1110` (`[23, 19]` -> `[23, 20]` + `[3, 21]` + `[3, 35]`).
    pub fn pc_UnitLeaveRequest(
        &mut self,
        slot: u16,
        req: &_unit_leave_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bMapIn {
            return;
        }
        let Some(unit_slot) = self.players[idx].m_MountedUnitSlot.take() else {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _unit_leave_result_zocl { byRetCode: 1 }.encode(),
            });
            return;
        };

        let unit = self.players[idx].m_UnitSlots[usize::from(unit_slot)];
        let owner_serial = self.players[idx].m_dwAvatorSerial;
        let map_idx = self.players[idx].m_wMapIndex;
        let park_pos = self.players[idx].m_fCurPos;
        let player_new_pos = [
            f32::from(req.zPlayerNewPos[0]),
            f32::from(req.zPlayerNewPos[1]),
            f32::from(req.zPlayerNewPos[2]),
        ];
        self.players[idx].m_fCurPos = player_new_pos;
        self.players[idx].m_wEquipVer = self.players[idx].m_wEquipVer.wrapping_add(1);

        let serial = self.next_parking_unit_serial;
        self.next_parking_unit_serial = self
            .next_parking_unit_serial
            .wrapping_add(1)
            .max(PARKING_UNIT_SERIAL_BASE);

        self.parking_units[idx] = CParkingUnit {
            m_wIndex: slot,
            m_bLive: true,
            m_dwObjSerial: serial,
            m_wOwnerSlot: slot,
            m_dwOwnerSerial: owner_serial,
            m_byUnitSlotIndex: unit_slot,
            m_byFrame: unit.m_byFrame,
            m_byPart: unit.m_byPart,
            m_wMapIndex: map_idx,
            m_fCurPos: park_pos,
        };
        if !self.active_parking_unit_slots.contains(&slot) {
            self.active_parking_unit_slots.push(slot);
        }

        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _unit_leave_result_zocl { byRetCode: 0 }.encode(),
        });

        let aoi = self.gather_entity_aoi(map_idx, park_pos, Some(slot));
        gate_out.push(ClientGateCommand::CircleReport {
            recipients: aoi,
            except_slot: None,
            frame: _parkingunit_create_zocl {
                wObjIndex: slot,
                dwObjSerial: serial,
                byCreateType: 1,
                byFrame: unit.m_byFrame,
                byPart: unit.m_byPart,
                dwOwerSerial: owner_serial,
                zPos: float_to_short3(park_pos),
                byTransDistCode: 0,
            }
            .encode(),
        });
        gate_out.push(ClientGateCommand::CircleReport {
            recipients: aoi,
            except_slot: None,
            frame: _other_unit_ride_change_zocl {
                wIndex: slot,
                dwSerial: owner_serial,
                wEquipVer: self.players[idx].m_wEquipVer,
                bTake: false,
                dwUnitSerial: serial,
                zNewPos: req.zPlayerNewPos,
            }
            .encode(),
        });
    }

    /// Applies incoming combat damage to a mounted Bellato MAU's gauge (`dwGauge`).
    ///
    /// **Owner-Locked Decision #5 (`SimConfig::mau_key_destroy_on_zero_hp`):**
    /// - `false` (default, AoP 4.15 NPC-repairable): gauge drops to `0`, pilot is force-dismounted
    ///   (`[3, 35]` `bTake=false`), and the MAU key remains intact in `m_UnitSlots[slot]` (`m_bDestroyed = false`)
    ///   so the player can repair it at the Unit NPC via `pc_UnitFrameRepairRequest`.
    /// - `true` (classic destroy on 0 HP): gauge drops to `0`, pilot is force-dismounted, key is permanently
    ///   destroyed (`m_byFrame = 0xFF`, `m_bDestroyed = true`), and `[23, 26]` `_unit_destroy_inform_zocl` is emitted.
    pub fn apply_mau_damage(
        &mut self,
        slot: u16,
        damage: u32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER {
            return false;
        }
        let Some(unit_slot) = self.players[idx].m_MountedUnitSlot else {
            return false;
        };
        let u_idx = usize::from(unit_slot);
        if u_idx >= MAX_UNIT_SLOTS {
            return false;
        }
        let new_gauge = self.players[idx].m_UnitSlots[u_idx]
            .m_dwGauge
            .saturating_sub(damage);
        self.players[idx].m_UnitSlots[u_idx].m_dwGauge = new_gauge;

        if new_gauge > 0 {
            return false;
        }

        // Force-dismount pilot on 0 HP
        self.players[idx].m_MountedUnitSlot = None;
        self.players[idx].m_wEquipVer = self.players[idx].m_wEquipVer.wrapping_add(1);
        let owner_serial = self.players[idx].m_dwAvatorSerial;
        let pos = self.players[idx].m_fCurPos;
        let map_idx = self.players[idx].m_wMapIndex;

        let aoi = self.gather_entity_aoi(map_idx, pos, Some(slot));
        gate_out.push(ClientGateCommand::CircleReport {
            recipients: aoi,
            except_slot: None,
            frame: _other_unit_ride_change_zocl {
                wIndex: slot,
                dwSerial: owner_serial,
                wEquipVer: self.players[idx].m_wEquipVer,
                bTake: false,
                dwUnitSerial: 0,
                zNewPos: float_to_short3(pos),
            }
            .encode(),
        });

        if self.cfg.mau_key_destroy_on_zero_hp {
            self.players[idx].m_UnitSlots[u_idx].m_byFrame = 0xFF;
            self.players[idx].m_UnitSlots[u_idx].m_bDestroyed = true;
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _unit_destroy_inform_zocl {
                    bySlotIndex: unit_slot,
                }
                .encode(),
            });
        }
        true
    }

    /// Native: `CPlayer::pc_PlayAttack_Unit` @ `0x1400560B0` (`[5, 4]` -> `[5, 10]`).
    pub fn pc_PlayAttack_Unit(
        &mut self,
        slot: u16,
        req: &_attack_unit_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bMapIn || !self.players[idx].m_bLive {
            return;
        }
        let Some(unit_slot) = self.players[idx].m_MountedUnitSlot else {
            return;
        };
        let u_idx = usize::from(unit_slot);
        let wp = usize::from(req.byWeaponPart.min(1));
        if self.players[idx].m_UnitSlots[u_idx].m_dwBullet[wp] == 0 {
            return;
        }

        let is_monster = req.byID == OBJ_ID_MONSTER;
        let check_res = if is_monster {
            self.validate_monster_target(slot, req.wIndex, 220.0)
        } else {
            self.validate_pvp_target(slot, req.wIndex, 220.0)
        };
        if check_res.is_err() {
            return;
        }

        self.players[idx].m_UnitSlots[u_idx].m_dwBullet[wp] =
            self.players[idx].m_UnitSlots[u_idx].m_dwBullet[wp].saturating_sub(1);
        let frame_tier = f32::from(self.players[idx].m_UnitSlots[u_idx].m_byFrame) + 1.0;
        let arm_tier = f32::from(self.players[idx].m_UnitSlots[u_idx].m_byPart[3]) + 1.0;
        let min_af = 120.0 * frame_tier + 35.0 * arm_tier;
        let max_af = min_af * 1.35;
        let att_mods = self.players[idx].calc_sfcont_modifiers();
        let att_serial = self.players[idx].m_dwAvatorSerial;

        let (def_pwr, def_mods, dst_serial) = if is_monster {
            self.monster_def_profile(req.wIndex)
        } else {
            let d = usize::from(req.wIndex);
            (
                self.players[d].base_defense_power(),
                self.players[d].calc_sfcont_modifiers(),
                self.players[d].m_dwAvatorSerial,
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
                element_property: 0,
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

        let aoi = self.gather_entity_aoi(
            self.players[idx].m_wMapIndex,
            self.players[idx].m_fCurPos,
            Some(slot),
        );
        gate_out.push(ClientGateCommand::CircleReport {
            recipients: aoi,
            except_slot: None,
            frame: _attack_unit_result_zocl {
                dwAtterSerial: att_serial,
                byWeaponPart: req.byWeaponPart,
                wWeaponIndex: u16::from(self.players[idx].m_UnitSlots[u_idx].m_byPart[3]),
                wBulletIndex: 0,
                byAttackPart: 0,
                bCritical: roll.critical,
                DamList: vec![_attack_dam_list_t_32 {
                    byDstID: req.byID,
                    dwDstSerial: dst_serial,
                    dwDamage: roll.damage,
                    bActive: 0,
                    dwActiveDamage: 0,
                }],
            }
            .encode_for_mode(self.cfg.wire_mode),
        });
    }

    /// Sends `[4, 16]` `_parkingunit_fixpositon_zocl` for all parked MAUs on the player's map.
    pub fn send_aoi_parking_units_to_player(
        &self,
        slot: u16,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bMapIn {
            return;
        }
        let map_idx = self.players[idx].m_wMapIndex;
        for &pu_slot in &self.active_parking_unit_slots {
            let pu = &self.parking_units[usize::from(pu_slot)];
            if !pu.m_bLive || pu.m_wMapIndex != map_idx {
                continue;
            }
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _parkingunit_fixpositon_zocl {
                    wObjIndex: pu.m_wIndex,
                    dwObjSerial: pu.m_dwObjSerial,
                    byFrame: pu.m_byFrame,
                    byPart: pu.m_byPart,
                    zPos: float_to_short3(pu.m_fCurPos),
                    dwMasterSerial: pu.m_dwOwnerSerial,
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
    use zs_protocol::summon_wire::_tuning_data;

    fn setup_bellato_player(mau_destroy: bool) -> CMainThread {
        let cfg = SimConfig {
            mau_key_destroy_on_zero_hp: mau_destroy,
            ..SimConfig::default()
        };
        let mut sim = CMainThread::new(cfg, Vec::new());
        sim.players[0].m_bLoad = true;
        sim.players[0].m_bLive = true;
        sim.players[0].m_bMapIn = true;
        sim.players[0].m_byRaceCode = 0; // Bellato
        sim.players[0].m_dwAvatorSerial = 2001;
        sim.players[0].m_dwDalant = 1_000_000;
        sim.players[0].m_fCurPos = [100.0, 0.0, 100.0];
        sim
    }

    #[test]
    fn mau_buy_tune_deliver_mount_dismount_and_repairable_zero_hp() {
        let mut sim = setup_bellato_player(false); // Owner default: NPC-repairable!
        let mut gate_out = Vec::new();

        // Buy Goliath frame (code 0)
        sim.pc_UnitFrameBuyRequest(
            0,
            &_unit_frame_buy_request_clzo {
                byFrameCode: 0,
                bUseNPCLinkIntem: 0,
            },
            &mut gate_out,
        );
        assert!(sim.players[0].m_UnitSlots[0].is_occupied());

        // Tune Arms (part 3 -> index 5)
        sim.pc_UnitPartTuningRequest(
            0,
            &_unit_part_tuning_request_clzo {
                bySlotIndex: 0,
                bUseNPCLinkIntem: 0,
                TuningList: vec![_tuning_data {
                    byPartCode: 3,
                    byPartIndex: 5,
                }],
            },
            &mut gate_out,
        );
        assert_eq!(sim.players[0].m_UnitSlots[0].m_byPart[3], 5);

        // Deliver & Mount
        sim.pc_UnitDeliveryRequest(
            0,
            &_unit_delivery_request_clzo {
                bySlotIndex: 0,
                dwStoreIndex: 0,
                zUnitNewPos: [105, 0, 100],
                bUseNPCLinkIntem: 0,
            },
            &mut gate_out,
        );
        assert!(sim.parking_units[0].m_bLive);
        sim.pc_UnitTakeRequest(0, &mut gate_out);
        assert_eq!(sim.players[0].m_MountedUnitSlot, Some(0));
        assert!(!sim.parking_units[0].m_bLive);

        // Reduce MAU gauge to 0 HP under default policy (`mau_key_destroy_on_zero_hp = false`)
        gate_out.clear();
        let zeroed = sim.apply_mau_damage(0, 999_999, &mut gate_out);
        assert!(zeroed);
        assert_eq!(sim.players[0].m_MountedUnitSlot, None);
        assert_eq!(sim.players[0].m_UnitSlots[0].m_dwGauge, 0);
        assert!(!sim.players[0].m_UnitSlots[0].m_bDestroyed);
        assert!(sim.players[0].m_UnitSlots[0].is_occupied());
        assert!(!gate_out
            .iter()
            .any(|c| c.frame_for_slot(0).is_some_and(|f| (f.type0, f.type1) == (23, 26))));

        // Verify NPC repair restores full gauge!
        sim.pc_UnitFrameRepairRequest(
            0,
            &_unit_frame_repair_request_clzo {
                bySlotIndex: 0,
                bUseNPCLinkIntem: 0,
                bUnitRepairOut: 0,
            },
            &mut gate_out,
        );
        assert_eq!(
            sim.players[0].m_UnitSlots[0].m_dwGauge,
            sim.players[0].m_UnitSlots[0].m_dwMaxGauge
        );
    }

    #[test]
    fn mau_classic_destroy_on_zero_hp_when_configured_true() {
        let mut sim = setup_bellato_player(true); // Classic destroy on 0 HP
        let mut gate_out = Vec::new();
        sim.pc_UnitFrameBuyRequest(
            0,
            &_unit_frame_buy_request_clzo {
                byFrameCode: 1,
                bUseNPCLinkIntem: 0,
            },
            &mut gate_out,
        );
        sim.pc_UnitDeliveryRequest(
            0,
            &_unit_delivery_request_clzo {
                bySlotIndex: 0,
                dwStoreIndex: 0,
                zUnitNewPos: [105, 0, 100],
                bUseNPCLinkIntem: 0,
            },
            &mut gate_out,
        );
        sim.pc_UnitTakeRequest(0, &mut gate_out);

        gate_out.clear();
        let zeroed = sim.apply_mau_damage(0, 999_999, &mut gate_out);
        assert!(zeroed);
        assert_eq!(sim.players[0].m_MountedUnitSlot, None);
        assert!(sim.players[0].m_UnitSlots[0].m_bDestroyed);
        assert!(!sim.players[0].m_UnitSlots[0].is_occupied());
        assert!(gate_out
            .iter()
            .any(|c| c.frame_for_slot(0).is_some_and(|f| (f.type0, f.type1) == (23, 26))));
    }
}
