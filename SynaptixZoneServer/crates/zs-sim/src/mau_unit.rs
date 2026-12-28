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

use zs_data::native_rows::UnitBulletRow;
use zs_protocol::init_wire::{float_to_short3, _unit_download_result_zocl_list};
use zs_protocol::combat_wire::_alter_hp_inform_zocl;
use zs_protocol::frame::RfFrame;
use zs_protocol::summon_wire::{
    MAX_UNIT_PARTS, MAX_UNIT_SPARE_PACKS, _UNIT_DB_BASE_LIST,
    _other_unit_ride_change_zocl,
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

use crate::battle::dist_flat;
use crate::inventory::{_STORAGE_LIST_db_con, STORAGE_POS_INVEN};
use crate::player_attack::{join_unit_bullet, split_unit_bullet};
use crate::{CMainThread, CPlayer, ClientGateCommand};

/// Base serial prefix for deployed `CParkingUnit` world entities (`0x4000_0001..`).
pub const PARKING_UNIT_SERIAL_BASE: u32 = 0x4000_0001;

/// `m_nStore_trade` of the MAU dealer.
const STORE_TRADE_UNIT: i32 = 4;
/// `tbl_code_unitkey`.
const UNIT_KEY_TABLE: u8 = 19;
/// An empty `_unit_bullet_param`.
const NO_BULLET: u32 = u32::MAX;
const PART_BACK: usize = 5;
/// Unit parts 3 and 4 hold a weapon and use `dwBullet[0]` and `dwBullet[1]`.
const PART_FIRST_WEAPON: usize = 3;
/// `nPullingFee` and calling the MAU without a dealer.
const REMOTE_FEE: u32 = 1_000;
const DELIVERY_FEE: u32 = 10_000;
const NEAR_UNIT_DISTANCE: f32 = 540.0;

/// `byRetCode` of the MAU answers (`.c:119567-121220`).
mod error {
    pub const RACE: u8 = 1;
    pub const PLAYED_TOO_LONG: u8 = 34;
    /// `.c:96912`.
    pub const AFTER_EFFECT: u8 = 32;
    pub const IN_USE: u8 = 2;
    pub const NO_SLOT: u8 = 3;
    pub const BAG_FULL: u8 = 4;
    pub const NO_UNIT: u8 = 5;
    pub const PART_NOT_FOR_FRAME: u8 = 6;
    pub const MONEY: u8 = 7;
    pub const NO_PART: u8 = 8;
    pub const NO_FRAME: u8 = 9;
    pub const DEBT: u8 = 10;
    pub const DELIVERY_MONEY: u8 = 11;
    pub const LEVEL: u8 = 12;
    pub const MASTERY: u8 = 13;
    pub const NOT_DAMAGED: u8 = 14;
    pub const NO_BACK_PART: u8 = 17;
    pub const BACK_SLOT: u8 = 18;
    pub const TOO_FAR: u8 = 20;
    pub const FAR_FROM_NPC: u8 = 21;
    pub const NOT_RIDING: u8 = 22;
    pub const PLACE: u8 = 24;
    pub const EMPTY_PACK: u8 = 25;
    pub const WRONG_BULLET: u8 = 26;
    pub const MAP: u8 = 27;
    pub const CLASS: u8 = 28;
    pub const SAME_PART: u8 = 29;
    pub const MONEY_LIMIT: u8 = 30;
    pub const NO_GAUGE: u8 = 35;
    pub const BROKEN: u8 = 36;
    pub const NOT_REPAIRABLE: u8 = 37;
    pub const NOT_TUNABLE: u8 = 38;
    /// Only asked for the price.
    pub const PRICE_ONLY: u8 = 43;
}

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
            m_dwMaxGauge: 0,
            m_byPart: [0xFF; MAX_UNIT_PARTS],
            m_dwBullet: [NO_BULLET; 2],
            m_dwSpare: [NO_BULLET; MAX_UNIT_SPARE_PACKS],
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
    /// Since when its owner is out of sight (`m_dwUnitViewOverTime`).
    pub m_u64LeftAloneMs: Option<u64>,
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
            m_u64LeftAloneMs: None,
        }
    }

    pub fn clear(&mut self) {
        let idx = self.m_wIndex;
        *self = Self::empty(idx);
    }
}

/// Dalant and gold, the two of seven currencies that MAU shops use.
fn money_array(money: [u32; 2]) -> [u32; 7] {
    [money[0], money[1], 0, 0, 0, 0, 0]
}

impl CPlayer {
    fn money(&self) -> [u32; 2] {
        [self.m_dwDalant, self.m_dwGold]
    }

    /// The money left after paying, or `None` when it is not enough.
    fn money_after(&self, cost: [i64; 2]) -> Option<[u32; 2]> {
        let left = |have: u32, cost: i64| {
            let left = i64::from(have) - cost;
            (left >= 0).then_some(left.min(i64::from(u32::MAX)) as u32)
        };
        Some([left(self.m_dwDalant, cost[0])?, left(self.m_dwGold, cost[1])?])
    }

    fn set_money(&mut self, money: [u32; 2]) {
        [self.m_dwDalant, self.m_dwGold] = money;
    }

    /// The bag index of the key of a MAU; its `m_dwLv` is the MAU slot.
    fn unit_key(&self, unit_slot: u8) -> Option<usize> {
        self.m_dbInven.m_pStorageList.iter().position(|it| {
            it.m_bLoad && it.m_byTableCode == UNIT_KEY_TABLE && it.m_dwLv == u32::from(unit_slot)
        })
    }

    /// Native: `_LockUnitKey` (`.c:121281`).
    fn lock_unit_key(&mut self, unit_slot: u8, lock: bool) {
        if let Some(i) = self.unit_key(unit_slot) {
            self.m_dbInven.m_pStorageList[i].m_bLock = lock;
        }
    }

    /// Bellato, not using a MAU and owner of this one: the checks that most requests start with.
    fn own_unit(&self, unit_slot: usize) -> Result<UnitKeySlot, u8> {
        if self.race_index() != 0 {
            return Err(error::RACE);
        }
        let unit = self.m_UnitSlots.get(unit_slot).filter(|u| u.is_occupied());
        unit.copied().ok_or(error::NO_UNIT)
    }
}

impl CMainThread {
    /// `eGetTexRate(0)` in ten thousandths.
    fn unit_tax(&self) -> i64 {
        i64::from(self.eGetTexRate(0))
    }

    /// The checks before every request at the MAU dealer.
    fn unit_customer(&self, slot: u16, npc_link: i32) -> Option<Result<(), u8>> {
        let p = self.players.get(usize::from(slot))?;
        if !p.m_bMapIn || !p.m_bLive || p.m_DTrade.m_bTrading {
            return None;
        }
        Some(if self.played_too_long(slot) {
            Err(error::PLAYED_TOO_LONG)
        } else if npc_link == 0 && !self.is_near_store(p, STORE_TRADE_UNIT) {
            Err(error::FAR_FROM_NPC)
        } else if p.race_index() != 0 {
            Err(error::RACE)
        } else if p.is_riding() || self.parking_units[usize::from(slot)].m_bLive {
            Err(error::IN_USE)
        } else {
            Ok(())
        })
    }

    /// Native: `CPlayer::pc_UnitFrameBuyRequest` (`.c:119567`, `[23, 1]` -> `[23, 2]`).
    pub fn pc_UnitFrameBuyRequest(
        &mut self,
        slot: u16,
        req: &_unit_frame_buy_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(checked) = self.unit_customer(slot, req.bUseNPCLinkIntem) else {
            return;
        };
        let bought = checked.and_then(|()| self.buy_unit(slot, req.byFrameCode));
        let left = money_array(self.players[usize::from(slot)].money());
        let frame = match bought {
            Ok((unit, key_index, cost)) => _unit_frame_buy_result_zocl {
                byRetCode: 0,
                byFrameCode: req.byFrameCode,
                byAddUnitSlot: unit.m_bySlotIndex,
                byKeyIndex: key_index as u8,
                wKeySerial: unit.m_wKeySerial,
                dwLeftMoney: left,
                dwConsumMoney: money_array(cost),
            },
            Err(byRetCode) => _unit_frame_buy_result_zocl {
                byRetCode,
                byFrameCode: req.byFrameCode,
                byAddUnitSlot: u8::MAX,
                byKeyIndex: u8::MAX,
                wKeySerial: u16::MAX,
                dwLeftMoney: left,
                ..Default::default()
            },
        };
        gate_out.push(ClientGateCommand::SendFrame { slot, frame: frame.encode() });
    }

    fn buy_unit(&mut self, slot: u16, frame: u8) -> Result<(UnitKeySlot, u16, [u32; 2]), u8> {
        let tax = self.unit_tax();
        let tables = self.data_tables.clone().ok_or(error::NO_FRAME)?;
        let row = tables.unit_frame_row(frame).ok_or(error::NO_FRAME)?;
        let p = &mut self.players[usize::from(slot)];
        let free = p.m_UnitSlots.iter().position(|u| !u.is_occupied()).ok_or(error::NO_SLOT)?;
        p.m_dbInven
            .GetIndexEmptyCon(p.active_inven_capacity())
            .ok_or(error::BAG_FULL)?;
        let key_index = tables.unit_key_index(frame).ok_or(error::PART_NOT_FOR_FRAME)?;
        let mut cost = [0i64; 2];
        let currency = usize::from(row.m_nMoney == 1);
        cost[currency] = i64::from(row.m_nStdPrice) * (10_000 + tax) / 10_000;
        let left = p.money_after(cost).ok_or(error::MONEY)?;
        let parts = tables.unit_base_parts(frame).ok_or(100u8)?;

        let hp = row.m_nUnit_HP.max(1) as u32;
        let key_serial = p.GetNewItemSerial();
        let unit = UnitKeySlot {
            m_bySlotIndex: free as u8,
            m_byFrame: frame,
            m_wKeySerial: key_serial,
            m_dwGauge: hp,
            m_dwMaxGauge: hp,
            m_byPart: parts,
            ..UnitKeySlot::default()
        };
        p.m_UnitSlots[free] = unit;
        p.Emb_AddInven(_STORAGE_LIST_db_con {
            m_bLoad: true,
            m_byTableCode: UNIT_KEY_TABLE,
            m_wItemIndex: key_index,
            m_dwLv: free as u32,
            m_wSerial: key_serial,
            ..Default::default()
        });
        p.set_money(left);
        Ok((unit, key_index, cost.map(|c| c as u32)))
    }

    /// Native: `CPlayer::pc_UnitSellRequest` (`.c:119783`, `[23, 3]` -> `[23, 4]`): half of the
    /// price for the HP that are left, minus the debt.
    pub fn pc_UnitSellRequest(
        &mut self,
        slot: u16,
        req: &_unit_sell_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(checked) = self.unit_customer(slot, req.bUseNPCLinkIntem) else {
            return;
        };
        let sold = checked.and_then(|()| self.sell_unit(slot, usize::from(req.bySlotIndex)));
        let left = money_array(self.players[usize::from(slot)].money());
        let (byRetCode, wKeySerial, price, debt) = match sold {
            Ok((serial, price, debt)) => (0, serial, price, debt),
            Err(code) => (code, u16::MAX, 0, 0),
        };
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _unit_sell_result_zocl {
                byRetCode,
                bySlotIndex: req.bySlotIndex,
                wKeySerial,
                dwNonPayDalant: debt as u32,
                nAddMoney: [price as i32, 0, 0, 0, 0, 0, 0],
                dwLeftMoney: left,
            }
            .encode(),
        });
    }

    fn sell_unit(&mut self, slot: u16, unit_slot: usize) -> Result<(u16, i64, i64), u8> {
        let rate = self.play_time_rate(slot);
        let tax = self.unit_tax();
        let tables = self.data_tables.clone().ok_or(error::NO_FRAME)?;
        let p = &mut self.players[usize::from(slot)];
        let unit = p.own_unit(unit_slot)?;
        let row = tables.unit_frame_row(unit.m_byFrame).ok_or(error::NO_FRAME)?;
        let debt = i64::from(unit.m_nPullingFee) * (10_000 + tax) / 10_000;
        let gauge = unit.m_dwGauge as f32 / row.m_nUnit_HP.max(1) as f32;
        let price = (row.m_nStdPrice as f32 * gauge / 2.0) as i64;
        let price = (price * (10_000 - tax) + 5_000) / 10_000;
        if debt > i64::from(p.m_dwDalant) {
            return Err(error::DEBT);
        }
        // Who plays too long earns less (`.c:119918`); the packet tells the full price.
        let left = i64::from(p.m_dwDalant) + ((price - debt) as f64 * rate) as i64;
        if left < 0 {
            return Err(error::DEBT);
        }
        p.m_dwDalant = u32::try_from(left).map_err(|_| error::MONEY_LIMIT)?;
        p.m_UnitSlots[unit_slot] = UnitKeySlot {
            m_bySlotIndex: unit_slot as u8,
            ..Default::default()
        };
        let key = p
            .unit_key(unit_slot as u8)
            .and_then(|i| p.Emb_DelStorage(STORAGE_POS_INVEN, i as u8));
        Ok((key.map_or(u16::MAX, |k| k.m_wSerial), price, debt))
    }

    /// Native: `CPlayer::pc_UnitPartTuningRequest` (`.c:119948`, `[23, 5]` -> `[23, 6]`).
    pub fn pc_UnitPartTuningRequest(
        &mut self,
        slot: u16,
        req: &_unit_part_tuning_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(checked) = self.unit_customer(slot, req.bUseNPCLinkIntem) else {
            return;
        };
        let tuned = checked.and_then(|()| self.tune_unit(slot, req));
        let p = &self.players[usize::from(slot)];
        let left = money_array(p.money());
        let unit = p
            .m_UnitSlots
            .get(usize::from(req.bySlotIndex))
            .copied()
            .unwrap_or_default();
        let (byRetCode, cost) = tuned.map_or_else(|code| (code, [0; 2]), |cost| (0, cost));
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _unit_part_tuning_result_zocl {
                byRetCode,
                bySlotIndex: req.bySlotIndex,
                byPart: unit.m_byPart,
                dwBullet: unit.m_dwBullet,
                nCost: [cost[0] as i32, cost[1] as i32, 0, 0, 0, 0, 0],
                dwLeftMoney: left,
            }
            .encode(),
        });
    }

    fn tune_unit(&mut self, slot: u16, req: &_unit_part_tuning_request_clzo) -> Result<[i64; 2], u8> {
        let tax = self.unit_tax();
        let tables = self.data_tables.clone().ok_or(error::NO_PART)?;
        let unit_slot = usize::from(req.bySlotIndex);
        let p = &mut self.players[usize::from(slot)];
        let mut unit = p.own_unit(unit_slot)?;
        let frame = tables.unit_frame_row(unit.m_byFrame).ok_or(error::NO_UNIT)?;
        if frame.m_bRepair == 0 {
            return Err(error::NOT_TUNABLE);
        }
        if unit.m_dwGauge == 0 {
            return Err(error::BROKEN);
        }
        let mut cost = [0i64; 2];
        for t in &req.TuningList {
            let part = usize::from(t.byPartCode);
            let row = tables.unit_part_row(part, t.byPartIndex).ok_or(error::NO_PART)?;
            if !tables.unit_part_fits(part, t.byPartIndex, unit.m_byFrame) {
                return Err(error::PART_NOT_FOR_FRAME);
            }
            if unit.m_byPart[part] == t.byPartIndex {
                return Err(error::SAME_PART);
            }
            let level = i32::from(p.m_byLevel);
            if row.m_nLevelLim > level || (row.m_nUpLevelLim != -1 && row.m_nUpLevelLim < level) {
                return Err(error::LEVEL);
            }
            for (code, need) in [
                (row.m_nExpertID1, row.m_nExpertLim1),
                (row.m_nExpertID2, row.m_nExpertLim2),
            ] {
                if code != -1 && (code >= 6 || p.equip_mastery(code) < need) {
                    return Err(error::MASTERY);
                }
            }
            cost[usize::from(row.m_nMoney == 1)] +=
                i64::from(row.m_nStdPrice) * (10_000 + tax) / 10_000;
            if part == PART_BACK {
                // The spare packs are paid back at half price.
                for spare in unit.m_dwSpare.iter().filter(|s| **s != NO_BULLET) {
                    if let Some(b) = tables.unit_bullet_row(split_unit_bullet(*spare).0) {
                        cost[usize::from(b.m_nMoney == 1)] -=
                            ((10_000 - tax) * i64::from(b.m_nStdPrice / 2) + 5_000) / 10_000;
                    }
                }
            }
        }
        let left = p.money_after(cost).ok_or(error::MONEY)?;
        for t in &req.TuningList {
            let part = usize::from(t.byPartCode);
            unit.m_byPart[part] = t.byPartIndex;
            if part == PART_BACK {
                unit.m_dwSpare = [NO_BULLET; MAX_UNIT_SPARE_PACKS];
            }
            if let Some(bullet) = part
                .checked_sub(PART_FIRST_WEAPON)
                .and_then(|b| unit.m_dwBullet.get_mut(b))
            {
                let loaded = tables.unit_bullet_row(split_unit_bullet(*bullet).0);
                let weapon = tables.unit_part_row(part, t.byPartIndex);
                if loaded.zip(weapon).is_some_and(|(b, w)| b.m_nWPType != w.m_nWPType) {
                    *bullet = NO_BULLET;
                }
            }
        }
        p.m_UnitSlots[unit_slot] = unit;
        p.set_money(left);
        Ok(cost)
    }

    /// Native: `CPlayer::pc_UnitFrameRepairRequest` (`.c:120228`, `[23, 7]` -> `[23, 8]`).
    pub fn pc_UnitFrameRepairRequest(
        &mut self,
        slot: u16,
        req: &_unit_frame_repair_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(checked) = self.unit_customer(slot, req.bUseNPCLinkIntem) else {
            return;
        };
        let unit_slot = usize::from(req.bySlotIndex);
        let price = checked.and_then(|()| self.unit_repair_price(slot, unit_slot));
        let p = &mut self.players[usize::from(slot)];
        let (byRetCode, gauge, cost) = match price {
            Err(code) => (code, 0, 0),
            Ok((gauge, cost)) if req.bUnitRepairOut == 1 => (error::PRICE_ONLY, gauge, cost),
            Ok((gauge, cost)) if cost > p.m_dwDalant => (error::MONEY, gauge, cost),
            Ok((gauge, cost)) => {
                p.m_dwDalant -= cost;
                p.m_UnitSlots[unit_slot].m_dwGauge = gauge;
                p.m_UnitSlots[unit_slot].m_dwMaxGauge = gauge;
                (0, gauge, cost)
            }
        };
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _unit_frame_repair_result_zocl {
                byRetCode,
                bySlotIndex: req.bySlotIndex,
                dwNewGauge: gauge,
                dwConsumDalant: cost,
                dwLeftDalant: p.m_dwDalant,
            }
            .encode(),
        });
    }

    /// The full gauge and the price of a repair: per HP, plus a fixed price for a destroyed one.
    fn unit_repair_price(&self, slot: u16, unit_slot: usize) -> Result<(u32, u32), u8> {
        let tables = self.data_tables.as_deref().ok_or(error::NO_UNIT)?;
        let p = &self.players[usize::from(slot)];
        let unit = p.own_unit(unit_slot)?;
        let row = tables.unit_frame_row(unit.m_byFrame).ok_or(error::NO_UNIT)?;
        if row.m_bRepair == 0 {
            return Err(error::NOT_REPAIRABLE);
        }
        let full = row.m_nUnit_HP.max(0) as u32;
        let missing = full.saturating_sub(unit.m_dwGauge);
        if missing == 0 {
            return Err(error::NOT_DAMAGED);
        }
        let mut per_hp = row.m_nRepPrice.max(0);
        let mut destroyed = 0i64;
        for (i, part) in unit.m_byPart.iter().enumerate() {
            if let Some(part) = tables.unit_part_row(i, *part) {
                per_hp += part.m_nRepPrice.max(0);
                if unit.m_dwGauge == 0 {
                    destroyed += i64::from(part.m_nDesrepPrice);
                }
            }
        }
        // `m_fUnitPv_RepPr` (`.c:78247`).
        let class_rate = if p.unit_passive().0 > 1.0 { 0.48 } else { 1.0 };
        let price = (per_hp as f32 * (missing as f32 * class_rate)) as i64 * (10_000 + self.unit_tax()) / 10_000;
        Ok((full, (destroyed + price).clamp(0, i64::from(u32::MAX)) as u32))
    }

    /// Adds the prices of full bullet packs and returns what is left after paying.
    fn unit_bullet_cost(
        &self,
        slot: u16,
        packs: impl Iterator<Item = UnitBulletRow>,
    ) -> Result<([i64; 2], [u32; 2]), u8> {
        let mut cost = [0i64; 2];
        for b in packs {
            cost[usize::from(b.m_nMoney == 1)] += i64::from(b.m_nStdPrice);
        }
        let cost = cost.map(|c| c * (10_000 + self.unit_tax()) / 10_000);
        let left = self.players[usize::from(slot)].money_after(cost);
        Ok((cost, left.ok_or(error::MONEY)?))
    }

    /// Native: `CPlayer::pc_UnitBulletFillRequest` (`.c:120397`, `[23, 9]` -> `[23, 10]`).
    pub fn pc_UnitBulletFillRequest(
        &mut self,
        slot: u16,
        req: &_unit_bullet_fill_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(checked) = self.unit_customer(slot, req.bUseNPCLinkIntem) else {
            return;
        };
        let filled = checked.and_then(|()| self.fill_unit_bullets(slot, req));
        let left = money_array(self.players[usize::from(slot)].money());
        let (byRetCode, cost) = filled.map_or_else(|code| (code, [0; 2]), |cost| (0, cost));
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _unit_bullet_fill_result_zocl {
                byRetCode,
                bySlotIndex: req.bySlotIndex,
                wBulletIndex: req.wBulletIndex,
                dwComsumMoney: money_array(cost.map(|c| c as u32)),
                dwLeftMoney: left,
            }
            .encode(),
        });
    }

    fn fill_unit_bullets(
        &mut self,
        slot: u16,
        req: &_unit_bullet_fill_request_clzo,
    ) -> Result<[i64; 2], u8> {
        let tables = self.data_tables.clone().ok_or(error::WRONG_BULLET)?;
        let unit_slot = usize::from(req.bySlotIndex);
        let mut unit = self.players[usize::from(slot)].own_unit(unit_slot)?;
        let rows = req.wBulletIndex.map(|index| tables.unit_bullet_row(index));
        for (i, row) in rows.iter().enumerate() {
            let Some(row) = row else { continue };
            let weapon = tables
                .unit_part_row(PART_FIRST_WEAPON + i, unit.m_byPart[PART_FIRST_WEAPON + i])
                .ok_or(error::WRONG_BULLET)?;
            if weapon.m_nWPType != row.m_nWPType {
                return Err(error::WRONG_BULLET);
            }
            unit.m_dwBullet[i] = join_unit_bullet(req.wBulletIndex[i], row.m_nDurUnit as u16);
        }
        let (cost, left) = self.unit_bullet_cost(slot, rows.into_iter().flatten())?;
        let p = &mut self.players[usize::from(slot)];
        p.m_UnitSlots[unit_slot] = unit;
        p.set_money(left);
        Ok(cost)
    }

    /// Native: `CPlayer::pc_UnitPackFillRequest` (`.c:120568`, `[23, 11]` -> `[23, 12]`).
    pub fn pc_UnitPackFillRequest(
        &mut self,
        slot: u16,
        req: &_unit_pack_fill_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(checked) = self.unit_customer(slot, req.bUseNPCLinkIntem) else {
            return;
        };
        let filled = checked.and_then(|()| self.fill_unit_packs(slot, req));
        let left = money_array(self.players[usize::from(slot)].money());
        let (byRetCode, cost) = filled.map_or_else(|code| (code, [0; 2]), |cost| (0, cost));
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _unit_pack_fill_result_zocl {
                byRetCode,
                bySlotIndex: req.bySlotIndex,
                dwComsumMoney: money_array(cost.map(|c| c as u32)),
                dwLeftMoney: left,
                List: req.List.clone(),
            }
            .encode(),
        });
    }

    fn fill_unit_packs(
        &mut self,
        slot: u16,
        req: &_unit_pack_fill_request_clzo,
    ) -> Result<[i64; 2], u8> {
        let tables = self.data_tables.clone().ok_or(error::NO_BACK_PART)?;
        let unit_slot = usize::from(req.bySlotIndex);
        let mut unit = self.players[usize::from(slot)].own_unit(unit_slot)?;
        let back = tables
            .unit_part_row(PART_BACK, unit.m_byPart[PART_BACK])
            .ok_or(error::NO_BACK_PART)?;
        // A pack that is named twice is only paid and filled once.
        let mut rows: [Option<(u16, UnitBulletRow)>; MAX_UNIT_SPARE_PACKS] = Default::default();
        for item in &req.List {
            let row = tables.unit_bullet_row(item.wBulletIndex);
            let place = rows
                .get_mut(usize::from(item.bySpareIndex))
                .filter(|_| i32::from(item.bySpareIndex) < back.m_nBackSlt)
                .ok_or(error::BACK_SLOT)?;
            *place = Some((item.wBulletIndex, row.ok_or(error::BACK_SLOT)?));
        }
        let (cost, left) =
            self.unit_bullet_cost(slot, rows.iter().flatten().map(|(_, row)| row.clone()))?;
        for (spare, row) in unit.m_dwSpare.iter_mut().zip(rows) {
            if let Some((index, row)) = row {
                *spare = join_unit_bullet(index, row.m_nDurUnit as u16);
            }
        }
        let p = &mut self.players[usize::from(slot)];
        p.m_UnitSlots[unit_slot] = unit;
        p.set_money(left);
        Ok(cost)
    }

    /// Native: `CPlayer::pc_UnitBulletReplaceRequest` (`.c:120744`, `[23, 23]` -> `[23, 24]`).
    pub fn pc_UnitBulletReplaceRequest(
        &mut self,
        slot: u16,
        req: &_unit_bullet_replace_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(p) = self.players.get_mut(usize::from(slot)).filter(|p| p.m_bMapIn) else {
            return;
        };
        let unit = p
            .m_UnitSlots
            .get_mut(usize::from(req.bySlotIndex))
            .filter(|u| u.is_occupied());
        let byRetCode = match unit {
            None => error::NO_UNIT,
            Some(unit) => {
                let bullet = unit.m_dwBullet.get_mut(usize::from(req.byBulletPart));
                let spare = unit
                    .m_dwSpare
                    .get_mut(usize::from(req.byPackIndex))
                    .filter(|s| **s != NO_BULLET);
                match (bullet, spare) {
                    (Some(bullet), Some(spare)) => {
                        *bullet = std::mem::replace(spare, NO_BULLET);
                        0
                    }
                    _ => error::EMPTY_PACK,
                }
            }
        };
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _unit_bullet_replace_result_zocl { byRetCode }.encode(),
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
        if idx >= MAX_PLAYER || !self.players[idx].m_bMapIn || !self.players[idx].m_bLive {
            return;
        }
        let (unit, fee, byTransDistCode) = match self.unit_delivery(slot, req) {
            Ok(ok) => ok,
            Err(byRetCode) => {
                gate_out.push(ClientGateCommand::SendFrame {
                    slot,
                    frame: _unit_delivery_result_zocl {
                        byRetCode,
                        bySlotIndex: req.bySlotIndex,
                        dwParkingUnitSerial: u32::MAX,
                        dwLeftDalant: self.players[idx].m_dwDalant,
                        ..Default::default()
                    }
                    .encode(),
                });
                return;
            }
        };
        let p = &mut self.players[idx];
        p.m_dwDalant -= fee;
        p.lock_unit_key(req.bySlotIndex, true);
        let back = usize::from(req.bySlotIndex);
        if let Some(row) = self
            .data_tables
            .as_deref()
            .and_then(|t| t.unit_part_row(PART_BACK, unit.m_byPart[PART_BACK]))
        {
            p.m_UnitSlots[back].m_wBooster = row.m_nBstCha.clamp(0, i32::from(u16::MAX)) as u16;
        }
        let left_dalant = p.m_dwDalant;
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
            m_u64LeftAloneMs: None,
        };
        if !self.active_parking_unit_slots.contains(&slot) {
            self.active_parking_unit_slots.push(slot);
        }

        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _unit_delivery_result_zocl {
                byRetCode: 0,
                bySlotIndex: req.bySlotIndex,
                byTransDistCode,
                dwParkingUnitSerial: serial,
                dwPayDalant: fee,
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
                byTransDistCode,
            }
            .encode(),
        });
    }

    /// The checks of a delivery (`.c:120789`): `(MAU, fee, byTransDistCode)`.
    fn unit_delivery(
        &self,
        slot: u16,
        req: &_unit_delivery_request_clzo,
    ) -> Result<(UnitKeySlot, u32, u8), u8> {
        let idx = usize::from(slot);
        let p = &self.players[idx];
        if p.m_bObserver {
            return Err(error::MAP);
        }
        let unit = p.own_unit(usize::from(req.bySlotIndex))?;
        if unit.m_dwGauge == 0 {
            return Err(error::NO_GAUGE);
        }
        let map_type = self
            .maps
            .get(usize::from(p.m_wMapIndex))
            .map_or(0, |m| m.m_pMapSet.m_nMapType);
        if map_type >= 2 {
            return Err(error::MAP);
        }
        if p.is_riding() || self.parking_units[idx].m_bLive {
            return Err(error::IN_USE);
        }
        // The client names no store when it calls the MAU from far away.
        let remote = u8::from(req.dwStoreIndex == u32::MAX);
        if remote == 0 && req.bUseNPCLinkIntem == 0 && !self.is_near_store(p, STORE_TRADE_UNIT) {
            return Err(error::FAR_FROM_NPC);
        }
        let fee = unit.m_nPullingFee.max(0) as u32 + DELIVERY_FEE + u32::from(remote) * REMOTE_FEE;
        let fee = (i64::from(fee) * (10_000 + self.unit_tax()) / 10_000) as u32;
        if fee > p.m_dwDalant {
            return Err(error::DELIVERY_MONEY);
        }
        if dist_flat(p.m_fCurPos, req.zUnitNewPos.map(f32::from)) > 40.0 {
            return Err(error::PLACE);
        }
        Ok((unit, fee, remote))
    }

    /// Native: `CPlayer::pc_UnitReturnRequest` @ `0x1400C0C20` (`[23, 15]` -> `[23, 16]` + `[3, 29]`).
    pub fn pc_UnitReturnRequest(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bMapIn {
            return;
        }
        let parked = Some(&self.parking_units[idx]).filter(|u| u.m_bLive);
        let p = &self.players[idx];
        let checked = match parked {
            _ if p.race_index() != 0 => Err(error::RACE),
            None => Err(error::IN_USE),
            Some(u) if dist_flat(p.m_fCurPos, u.m_fCurPos) > NEAR_UNIT_DISTANCE => {
                Err(error::TOO_FAR)
            }
            Some(_) if self.is_near_store(p, STORE_TRADE_UNIT) => Ok(0),
            Some(_) => Ok(REMOTE_FEE),
        };
        if let Ok(debt) = checked {
            self.pull_unit(slot, debt, gate_out);
        }
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _unit_return_result_zocl {
                byRetCode: checked.err().unwrap_or(0),
                dwPayDalant: checked.unwrap_or(0),
                dwNewDalant: self.players[idx].m_dwDalant,
            }
            .encode(),
        });
    }

    /// Puts the parked MAU away. The fee is a debt for the next delivery (`_UpdateUnitDebt`,
    /// `.c:121308`).
    fn pull_unit(&mut self, slot: u16, debt: u32, gate_out: &mut Vec<ClientGateCommand>) {
        let idx = usize::from(slot);
        let unit_slot = self.parking_units[idx].m_byUnitSlotIndex;
        self.despawn_parking_unit(slot, 0, gate_out);
        let p = &mut self.players[idx];
        p.lock_unit_key(unit_slot, false);
        self.set_unit_debt(slot, unit_slot, debt, gate_out);
    }

    fn set_unit_debt(
        &mut self,
        slot: u16,
        unit_slot: u8,
        debt: u32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let p = &mut self.players[usize::from(slot)];
        if let Some(unit) = p.m_UnitSlots.get_mut(usize::from(unit_slot)) {
            unit.m_nPullingFee = debt as i32;
            let mut body = vec![unit_slot];
            body.extend(debt.to_le_bytes());
            gate_out.push(ClientGateCommand::SendFrame { slot, frame: RfFrame::new(23, 21, body) });
        }
    }

    /// Native: `ForcePullUnit` (`.c:121198`): at logout, and after a minute away from the MAU.
    pub(crate) fn force_pull_unit(
        &mut self,
        slot: u16,
        logout: bool,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        let parked = self.parking_units[idx].m_bLive;
        let unit_slot = if parked {
            self.parking_units[idx].m_byUnitSlotIndex
        } else {
            match self.players[idx].m_MountedUnitSlot.filter(|_| logout) {
                Some(unit_slot) => unit_slot,
                None => return,
            }
        };
        let poor = logout || self.players[idx].m_dwDalant < REMOTE_FEE;
        if !poor {
            self.players[idx].m_dwDalant -= REMOTE_FEE;
            let frame = self.players[idx].SendMsg_AlterMoneyInform(0);
            gate_out.push(ClientGateCommand::SendFrame { slot, frame });
        }
        let debt = if poor { REMOTE_FEE } else { 0 };
        if parked {
            self.pull_unit(slot, debt, gate_out);
            // `UnitForceReturnInform` names 1000 also when it was paid at once (`.c:121241`).
            if !logout {
                let mut body = vec![unit_slot];
                body.extend(REMOTE_FEE.to_le_bytes());
                gate_out.push(ClientGateCommand::SendFrame { slot, frame: RfFrame::new(23, 27, body) });
            }
        } else {
            self.players[idx].m_MountedUnitSlot = None;
            self.players[idx].lock_unit_key(unit_slot, false);
            self.set_unit_debt(slot, unit_slot, debt, gate_out);
        }
    }

    /// Native: `CheckUnitViewOver` area (`.c:121340`), every two seconds.
    pub(crate) fn tick_parked_units(&mut self, gate_out: &mut Vec<ClientGateCommand>) {
        const CHECK_MS: u64 = 2_000;
        let now = self.now_ms();
        if now / CHECK_MS == now.saturating_sub(self.cfg.tick_interval_ms) / CHECK_MS {
            return;
        }
        for slot in self.active_parking_unit_slots.clone() {
            let idx = usize::from(slot);
            let (p, unit) = (&self.players[idx], &mut self.parking_units[idx]);
            let near = p.m_wMapIndex == unit.m_wMapIndex
                && dist_flat(p.m_fCurPos, unit.m_fCurPos) < NEAR_UNIT_DISTANCE
                && (p.m_fCurPos[1] - unit.m_fCurPos[1]).abs() < 100.0;
            if near {
                unit.m_u64LeftAloneMs = None;
            } else if now > *unit.m_u64LeftAloneMs.get_or_insert(now) + 60_000 {
                self.force_pull_unit(slot, false, gate_out);
            }
        }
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
        if idx >= MAX_PLAYER || !self.players[idx].m_bMapIn || !self.players[idx].m_bLive {
            return;
        }
        let sick = self.has_after_effect(slot);
        let p = &self.players[idx];
        let pilot = self.data_tables.as_deref().is_some_and(|t| {
            p.class_chain()
                .any(|c| t.class_row(c).is_some_and(|row| row.m_bUnitUsable != 0))
        });
        let parked = &self.parking_units[idx];
        let byRetCode = if sick {
            error::AFTER_EFFECT
        } else if !pilot || p.m_bSiegeMode {
            error::CLASS
        } else if !parked.m_bLive || p.is_riding() {
            error::IN_USE
        } else if dist_flat(p.m_fCurPos, parked.m_fCurPos) > 50.0 {
            error::TOO_FAR
        } else {
            let unit = p.m_UnitSlots.get(usize::from(parked.m_byUnitSlotIndex));
            if unit.is_some_and(|u| u.m_dwGauge > 0) { 0 } else { error::NO_GAUGE }
        };
        if byRetCode != 0 {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _unit_take_result_zocl { byRetCode }.encode(),
            });
            return;
        }
        let unit_slot = self.parking_units[idx].m_byUnitSlotIndex;
        let unit_serial = self.parking_units[idx].m_dwObjSerial;
        let unit_pos = self.parking_units[idx].m_fCurPos;

        self.break_cloak_booster(slot, gate_out);
        self.despawn_parking_unit(slot, 1, gate_out);
        self.players[idx].m_MountedUnitSlot = Some(unit_slot);
        self.players[idx].m_wEquipVer = self.players[idx].m_wEquipVer.wrapping_add(1);
        self.players[idx].m_fCurPos = unit_pos;
        self.send_unit_gauge(slot, unit_slot, gate_out);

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
        let p = &self.players[idx];
        let checked = match p.m_MountedUnitSlot {
            _ if p.race_index() != 0 => Err(error::RACE),
            None => Err(error::NOT_RIDING),
            Some(_) if self.parking_units[idx].m_bLive => Err(error::NOT_RIDING),
            Some(_) if dist_flat(p.m_fCurPos, req.zPlayerNewPos.map(f32::from)) > 40.0 => {
                Err(error::PLACE)
            }
            Some(unit_slot) => Ok(unit_slot),
        };
        let unit_slot = match checked {
            Ok(unit_slot) => unit_slot,
            Err(byRetCode) => {
                gate_out.push(ClientGateCommand::SendFrame {
                    slot,
                    frame: _unit_leave_result_zocl { byRetCode }.encode(),
                });
                return;
            }
        };
        self.players[idx].m_MountedUnitSlot = None;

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
            m_u64LeftAloneMs: None,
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

    /// `[5, 23]` (`.c:104605`): the gauge of the MAU that the player drives.
    fn send_unit_gauge(&self, slot: u16, unit_slot: u8, gate_out: &mut Vec<ClientGateCommand>) {
        let gauge = self.players[usize::from(slot)].m_UnitSlots[usize::from(unit_slot)].m_dwGauge;
        let mut body = vec![unit_slot];
        body.extend(gauge.to_le_bytes());
        gate_out.push(ClientGateCommand::SendFrame { slot, frame: RfFrame::new(5, 23, body) });
    }

    /// Native: the MAU branch of `CPlayer::SetDamage` (`.c:58185`): at zero the pilot falls out and
    /// dies with it. Returns `true` when that happened.
    ///
    /// `SimConfig::mau_key_destroy_on_zero_hp` (owner decision): `false` leaves the MAU broken but
    /// repairable, `true` also destroys it and its key (`[23, 26]`).
    pub fn apply_mau_damage(
        &mut self,
        slot: u16,
        damage: u32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let idx = usize::from(slot);
        let Some(unit_slot) = self.players.get(idx).and_then(|p| p.m_MountedUnitSlot) else {
            return false;
        };
        let u_idx = usize::from(unit_slot);
        let Some(unit) = self.players[idx].m_UnitSlots.get_mut(u_idx) else {
            return false;
        };
        unit.m_dwGauge = unit.m_dwGauge.saturating_sub(damage);
        if unit.m_dwGauge > 0 {
            self.send_unit_gauge(slot, unit_slot, gate_out);
            return false;
        }

        let wire_mode = self.cfg.wire_mode;
        let p = &mut self.players[idx];
        p.m_dwHP = 0;
        p.m_MountedUnitSlot = None;
        p.m_wEquipVer = p.m_wEquipVer.wrapping_add(1);
        p.lock_unit_key(unit_slot, false);
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _alter_hp_inform_zocl { dwHP: 0 }.encode_for_mode(wire_mode),
        });
        let frame = _other_unit_ride_change_zocl {
            wIndex: slot,
            dwSerial: p.m_dwAvatorSerial,
            wEquipVer: p.m_wEquipVer,
            bTake: false,
            dwUnitSerial: u32::MAX,
            zNewPos: float_to_short3(p.m_fCurPos),
        }
        .encode();
        let (map, pos) = (p.m_wMapIndex, p.m_fCurPos);
        gate_out.push(ClientGateCommand::CircleReport {
            recipients: self.gather_entity_aoi(map, pos, Some(slot)),
            except_slot: None,
            frame,
        });

        if self.cfg.mau_key_destroy_on_zero_hp {
            let p = &mut self.players[idx];
            if let Some(i) = p.unit_key(unit_slot) {
                p.Emb_DelStorage(STORAGE_POS_INVEN, i as u8);
            }
            p.m_UnitSlots[u_idx].m_byFrame = 0xFF;
            p.m_UnitSlots[u_idx].m_bDestroyed = true;
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _unit_destroy_inform_zocl { bySlotIndex: unit_slot }.encode(),
            });
        }
        true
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
    use crate::test_support::{bodies, fighter, flat_world, live_tables};
    use zs_protocol::summon_wire::_tuning_data;
    use zs_protocol::WireMode;

    const DEALER: i32 = 1;

    fn pilot(classic: bool) -> Option<CMainThread> {
        let tables = live_tables()?;
        let class = (0..512)
            .find(|c| tables.class_row(*c).is_some_and(|r| r.m_bUnitUsable != 0))
            .expect("a pilot class");
        let mut sim = flat_world(WireMode::Vanilla415, Some(tables));
        sim.cfg.mau_key_destroy_on_zero_hp = classic;
        fighter(&mut sim, 0, 0, 2001, [100.0, 0.0, 100.0]);
        sim.players[0].m_wClassRecordIndex = class;
        sim.players[0].m_dwDalant = 5_000_000;
        Some(sim)
    }

    fn buy(sim: &mut CMainThread, frame: u8, out: &mut Vec<ClientGateCommand>) {
        let req = _unit_frame_buy_request_clzo { byFrameCode: frame, bUseNPCLinkIntem: DEALER };
        sim.pc_UnitFrameBuyRequest(0, &req, out);
    }

    fn deliver_and_take(sim: &mut CMainThread, out: &mut Vec<ClientGateCommand>) {
        let req = _unit_delivery_request_clzo {
            bySlotIndex: 0,
            dwStoreIndex: 0,
            zUnitNewPos: [105, 0, 100],
            bUseNPCLinkIntem: DEALER,
        };
        sim.pc_UnitDeliveryRequest(0, &req, out);
        assert!(sim.parking_units[0].m_bLive);
        sim.pc_UnitTakeRequest(0, out);
        assert_eq!(sim.players[0].m_MountedUnitSlot, Some(0));
        assert!(!sim.parking_units[0].m_bLive);
    }

    #[test]
    fn live_rf_bin_mau_is_bought_driven_beaten_and_repaired_if_present() {
        let Some(mut sim) = pilot(false) else { return };
        let mut out = Vec::new();
        buy(&mut sim, 0, &mut out);
        let tables = sim.data_tables.clone().unwrap();
        let hp = tables.unit_frame_row(0).unwrap().m_nUnit_HP as u32;
        let p = &sim.players[0];
        // 1,000,000 plus the base tax.
        assert_eq!(p.m_dwDalant, 5_000_000 - 100 * (10_000 + sim.eGetTexRate(0)));
        assert_eq!(p.m_UnitSlots[0].m_dwGauge, hp);
        assert_eq!(p.m_UnitSlots[0].m_byPart, tables.unit_base_parts(0).unwrap());
        assert_eq!(p.m_UnitSlots[0].m_dwBullet, [NO_BULLET; 2]);
        let key = p.unit_key(0).unwrap();

        deliver_and_take(&mut sim, &mut out);
        assert!(sim.players[0].m_dbInven.m_pStorageList[key].m_bLock);
        assert_eq!(bodies(&out, 0, (5, 23)).len(), 1);

        out.clear();
        assert!(!sim.apply_mau_damage(0, 1000, &mut out));
        assert!(sim.apply_mau_damage(0, hp, &mut out));
        let p = &sim.players[0];
        assert_eq!((p.m_MountedUnitSlot, p.m_dwHP), (None, 0));
        assert!(p.m_UnitSlots[0].is_occupied());
        assert!(!p.m_dbInven.m_pStorageList[key].m_bLock);
        assert!(bodies(&out, 0, (23, 26)).is_empty());

        // The destroyed MAU costs its missing HP and the fixed price of its parts.
        let mut req = _unit_frame_repair_request_clzo {
            bySlotIndex: 0,
            bUseNPCLinkIntem: DEALER,
            bUnitRepairOut: 1,
        };
        out.clear();
        sim.pc_UnitFrameRepairRequest(0, &req, &mut out);
        assert_eq!(bodies(&out, 0, (23, 8))[0][0], error::PRICE_ONLY);
        assert_eq!(sim.players[0].m_UnitSlots[0].m_dwGauge, 0);
        let price = sim.unit_repair_price(0, 0).unwrap().1;
        assert!(price > hp);
        sim.players[0].m_dwDalant = price;
        req.bUnitRepairOut = 0;
        sim.pc_UnitFrameRepairRequest(0, &req, &mut out);
        assert_eq!(sim.players[0].m_UnitSlots[0].m_dwGauge, hp);
        assert_eq!(sim.players[0].m_dwDalant, 0);
    }

    #[test]
    fn live_rf_bin_mau_parts_and_bullets_follow_the_tables_if_present() {
        let Some(mut sim) = pilot(false) else { return };
        let mut out = Vec::new();
        buy(&mut sim, 0, &mut out);
        let tables = sim.data_tables.clone().unwrap();
        let own = sim.players[0].m_UnitSlots[0].m_byPart[3];
        let tune = |part| _unit_part_tuning_request_clzo {
            bySlotIndex: 0,
            bUseNPCLinkIntem: DEALER,
            TuningList: vec![_tuning_data { byPartCode: 3, byPartIndex: part }],
        };
        let mut answer = |sim: &mut CMainThread, part| {
            out.clear();
            sim.pc_UnitPartTuningRequest(0, &tune(part), &mut out);
            bodies(&out, 0, (23, 6))[0][0]
        };
        assert_eq!(answer(&mut sim, own), error::SAME_PART);
        assert_eq!(answer(&mut sim, 250), error::NO_PART);
        let other = (0..250)
            .find(|i| tables.unit_part_row(3, *i).is_some() && !tables.unit_part_fits(3, *i, 0));
        if let Some(other) = other {
            assert_eq!(answer(&mut sim, other), error::PART_NOT_FOR_FRAME);
        }

        let kind = tables.unit_part_row(3, own).unwrap().m_nWPType;
        let find = |same: bool| {
            (0..600u16).find(|i| {
                tables.unit_bullet_row(*i).is_some_and(|b| (b.m_nWPType == kind) == same)
            })
        };
        let fill = |sim: &mut CMainThread, bullet: Option<u16>| {
            let req = _unit_bullet_fill_request_clzo {
                bySlotIndex: 0,
                wBulletIndex: [bullet.unwrap(), u16::MAX],
                bUseNPCLinkIntem: DEALER,
            };
            let mut out = Vec::new();
            sim.pc_UnitBulletFillRequest(0, &req, &mut out);
            bodies(&out, 0, (23, 10))[0][0]
        };
        assert_eq!(fill(&mut sim, find(false)), error::WRONG_BULLET);
        assert_eq!(fill(&mut sim, find(true)), 0);
        let (index, left) = split_unit_bullet(sim.players[0].m_UnitSlots[0].m_dwBullet[0]);
        assert_eq!(i32::from(left), tables.unit_bullet_row(index).unwrap().m_nDurUnit);
    }

    #[test]
    fn live_rf_bin_classic_rule_destroys_the_mau_and_its_key_if_present() {
        let Some(mut sim) = pilot(true) else { return };
        let mut out = Vec::new();
        buy(&mut sim, 1, &mut out);
        deliver_and_take(&mut sim, &mut out);
        out.clear();
        assert!(sim.apply_mau_damage(0, 999_999, &mut out));
        let p = &sim.players[0];
        assert!(p.m_UnitSlots[0].m_bDestroyed && !p.m_UnitSlots[0].is_occupied());
        assert_eq!(p.unit_key(0), None);
        assert_eq!(bodies(&out, 0, (23, 26)).len(), 1);
    }
}
