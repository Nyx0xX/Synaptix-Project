//! Mining (`[14, 1..6]`) and ore processing (`[14, 9..14]`). Line numbers point into the AoP 4.15
//! server source.
//!
//! The dispatcher ignores all requests of a dead or trading player (`.c:197100-197285`).

#![allow(non_snake_case)]

use std::collections::BTreeMap;

use zs_data::GameDataTables;
use zs_protocol::chipwar_wire::{
    _cutting_complete_request_clzo, _cutting_complete_result_zocl, _mine_cancle_result_zocl,
    _mine_complete_result_zocl, _mine_start_request_clzo, _mine_start_result_zocl,
    _ore_cutting_request_clzo, _ore_cutting_result_zocl, _ore_cutting_result_zocl_list,
    _ore_into_bag_request_clzo, _ore_into_bag_result_zocl, ore_transfer_count_inform,
    remain_ore_rate_inform,
};

use crate::inventory::{
    _STORAGE_LIST_db_con, INVALID_ITEM_SERIAL, MAX_OVERLAP_STACK, STORAGE_POS_INVEN,
};
use crate::store_and_trunk::MAX_GOLD;
use crate::upgrade_and_loot::EMPTY_UPT_INFO;
use crate::quest::{ACT_MINE, ACT_ORE_INTO_BAG};
use crate::{CMainThread, CPlayer, ClientGateCommand};

const TABLE_BATTERY: u8 = 16;
pub const TABLE_ORE: u8 = 17;
pub const TABLE_RESOURCE: u8 = 18;
const WEAPON_SLOT: usize = 6;
/// `m_nType` of a mining tool in the weapon table.
const WEAPON_TYPE_MINING: i32 = 10;
/// `GetEff_Have` index of mining speed and its `GetEff_Rate` twin.
pub(crate) const HAVE_MINE_SPEED: usize = 7;
const RATE_MINE_SPEED: usize = 37;
/// `m_tmrMineGradeReSet` (`.c:167984`).
const REGRADE_SECS: u32 = 1800;

/// What a player digs and what waits at the processing window.
#[derive(Debug, Clone, Default)]
pub struct PlayerMiningState {
    /// `m_bMineMode`.
    pub m_bMining: bool,
    pub m_bySelectOreIndex: u8,
    pub m_wBatterySerial: u16,
    pub m_byDelaySec: u8,
    /// `m_dwMineNextTime`, on the clock of `now_ms`.
    pub m_u64MineNextTime: u64,
    pub m_zMinePos: [i16; 2],
    /// `m_wCuttingResBuffer`: resource row and amount.
    pub m_wCuttingResBuffer: BTreeMap<u16, u8>,
}

/// Native: `COreAmountMgr`: the ore left in the world until the next holy stone war.
#[derive(Debug, Clone, Default, PartialEq, Eq)]
pub struct OreAmount {
    pub m_dwTotal: u32,
    pub m_dwRemain: u32,
    pub m_byTransferCount: u8,
    /// Ore of killed keepers that comes back with the next kept mine.
    pub m_dwTransfer: u32,
    /// Rate the players were told last.
    told_rate: u8,
}

impl OreAmount {
    /// Native: `InitRemainOreAmount` (`.c:448735`). `percent` is the weekday entry of
    /// `[OreTotalAmount]`, `stone_fell` whether the last war destroyed a stone.
    pub fn refill(&mut self, set: u32, least: u32, online: u32, percent: u32, stone_fell: bool) {
        let sets = if online >= 200 { online / 10 * set } else { least };
        let total = (u64::from(sets) * 297 * u64::from(percent) / 100).min(u64::from(u32::MAX));
        self.m_dwTotal = total as u32;
        self.m_dwRemain = if stone_fell { total as u32 } else { (total * 70 / 100) as u32 };
    }

    /// Native: `UpdateDepositeRate`: percent left, 1 while there is anything.
    pub fn deposit_rate(&self) -> u8 {
        let total = u64::from(self.m_dwTotal.max(1));
        match (u64::from(self.m_dwRemain) * 100 / total).min(100) as u8 {
            0 => u8::from(self.m_dwRemain > 0),
            rate => rate,
        }
    }
}

pub(crate) struct OreRow {
    pub(crate) level: i32,
    fewest: i32,
    most: i32,
    process_price: u64,
    process_point: u32,
}

/// `_OreItem_fld`: level @208, random @272 and @276, process price @280.
pub(crate) fn ore_row(tables: &GameDataTables, index: u16) -> Option<OreRow> {
    let row = tables.m_tblItemData.get(usize::from(TABLE_ORE))?.GetRecord(usize::from(index))?;
    let at = |o: usize| Some(i32::from_le_bytes(row.get(o..o + 4)?.try_into().ok()?));
    Some(OreRow {
        level: at(208)?,
        fewest: at(272)?,
        most: at(276)?,
        process_price: u64::try_from(at(280)?).unwrap_or(0),
        process_point: u32::try_from(at(244)?).unwrap_or(0),
    })
}

impl CPlayer {
    fn mine_pos(&self) -> [i16; 2] {
        [self.m_fCurPos[0] as i16, self.m_fCurPos[2] as i16]
    }

    /// The processed ore of `[3, 8]`: row in the low byte, amount in the high byte.
    pub(crate) fn left_resources(&self) -> Vec<u16> {
        let left = self.m_Mining.m_wCuttingResBuffer.iter();
        left.map(|(index, amount)| (index & 0xFF) | u16::from(*amount) << 8).collect()
    }
}

impl CMainThread {
    /// The checks of `pc_MineStart` (`.c:100397-100512`), in their order.
    fn check_mine(
        &self,
        tables: &GameDataTables,
        slot: u16,
        req: &_mine_start_request_clzo,
    ) -> Result<(usize, u8), u8> {
        if self.played_too_long(slot) {
            return Err(33);
        }
        let p = &self.players[usize::from(slot)];
        if p.m_Mining.m_bMining {
            return Err(7);
        }
        if p.m_APM.installed {
            return Err(25);
        }
        let ore = ore_row(tables, u16::from(req.byOreIndex)).ok_or(9)?;
        if !(0..=2).contains(&ore.level) {
            return Err(9);
        }
        let map = &self.maps[usize::from(p.m_wMapIndex)];
        let index = usize::from(req.byMineIndex);
        let vein = map.m_pResDummy.get(index).ok_or(1)?;
        if vein.m_byQualityGrade == 2 {
            return Err(28);
        }
        if !self.may_mine(slot) {
            return Err(26);
        }
        let sector = map.GetResDummySector(index, p.m_fCurPos).ok_or(2)?;
        let tool = &p.m_dbEquip.m_pStorageList[WEAPON_SLOT];
        if !tool.m_bLoad {
            return Err(4);
        }
        if tool.m_bLock {
            return Err(12);
        }
        if tables.weapon_row(tool.m_wItemIndex).is_none_or(|w| w.m_nType != WEAPON_TYPE_MINING) {
            return Err(5);
        }
        let battery = p.m_dbInven.GetPtrFromSerial(req.wBatterySerial).ok_or(8)?;
        // Rows 6 to 9 are the batteries of the automatic miner.
        if battery.m_byTableCode != TABLE_BATTERY || (6..=9).contains(&battery.m_wItemIndex) {
            return Err(8);
        }
        if battery.m_bLock {
            return Err(12);
        }
        if self.m_OreAmount.m_dwRemain == 0 {
            return Err(27);
        }
        Ok((index, sector))
    }

    /// Native: `CPlayer::pc_MineStart` (`.c:100397`), `[14, 1]` -> `[14, 2]`.
    pub fn pc_MineStart(
        &mut self,
        slot: u16,
        req: &_mine_start_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        let (true, Some(tables)) = (self.players[idx].is_free_to_act(), self.data_tables.clone()) else {
            return;
        };
        let p = &self.players[idx];
        // A vein number the map does not have is dropped without an answer (`.c:197110`).
        let veins = self.maps.get(usize::from(p.m_wMapIndex)).map_or(0, |m| m.m_pResDummy.len());
        if usize::from(req.byMineIndex) >= veins {
            return;
        }
        let byErrCode = match self.check_mine(&tables, slot, req) {
            Ok((vein, sector)) => {
                self.start_mining(slot, req, vein, sector, out);
                0
            }
            Err(code) => code,
        };
        out.push(Self::frame_for_slot(slot, _mine_start_result_zocl { byErrCode }.encode()));
    }

    fn start_mining(
        &mut self,
        slot: u16,
        req: &_mine_start_request_clzo,
        vein: usize,
        sector: u8,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        let random = self.m_CombatRng.next_u32();
        let now = self.now_ms();
        let slower = self.play_time_slowdown(slot);
        let room = self.room_rate(slot, |r| r.PremiumMiningSpeed, self.mine_speed_rate());
        let p = &mut self.players[idx];
        let mut delay =
            self.maps[usize::from(p.m_wMapIndex)].m_pResDummy[vein].GetDelay(sector, random);
        delay = (delay as f32 / room) as u32;
        for speed in [p.m_EP.have(HAVE_MINE_SPEED), p.m_EP.rate(RATE_MINE_SPEED)] {
            if speed > 1.0 {
                delay = (delay as f32 / speed) as u32;
            }
        }
        delay *= slower;
        let m_zMinePos = p.mine_pos();
        let mining = &mut p.m_Mining;
        mining.m_bMining = true;
        mining.m_bySelectOreIndex = req.byOreIndex;
        mining.m_wBatterySerial = req.wBatterySerial;
        mining.m_byDelaySec = (delay / 1000) as u8;
        mining.m_u64MineNextTime = now + u64::from(delay);
        mining.m_zMinePos = m_zMinePos;
        if p.m_bMove {
            self.stop_player(slot, out);
        }
        self.break_stealth(slot);
    }

    /// Ends a running dig and tells the client, also when it moves, dies, changes the map or the
    /// weapon (`.c:51936`, `.c:52277`, `.c:55271`, `.c:55475`, `.c:96219`).
    pub(crate) fn stop_mining(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        if std::mem::take(&mut self.players[usize::from(slot)].m_Mining.m_bMining) {
            let frame = _mine_cancle_result_zocl { sDum: 0 }.encode();
            out.push(Self::frame_for_slot(slot, frame));
        }
    }

    /// Native: `CPlayer::pc_MineCancle` (`.c:100588`), `[14, 3]` -> `[14, 4]`.
    pub fn pc_MineCancle(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        if self.players[usize::from(slot)].is_free_to_act() {
            self.stop_mining(slot, out);
        }
    }

    /// Native: `CPlayer::pc_MineComplete` (`.c:100609`), `[14, 6]`. One ore of the chosen kind or
    /// of the next two; the client asks again for the next dig.
    pub fn pc_MineComplete(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let idx = usize::from(slot);
        let Some(tables) = self.data_tables.clone() else { return };
        let golden = self.dig_golden_ore();
        let random = self.m_CombatRng.next_range_u32(3) as u8;
        let ore = self.players[idx].m_Mining.m_bySelectOreIndex.wrapping_add(random);
        let dug = self.dig(&tables, idx, golden.map_or(ore, |g| g as u8));
        let p = &mut self.players[idx];
        p.m_Mining.m_bMining = false;
        let wEquipLeftDur = p.m_dbEquip.m_pStorageList[WEAPON_SLOT].m_dwDur as u16;
        let mut dug_ore = None;
        let frame = match dug {
            Ok((byOreIndex, wOreSerial, byOreDur)) => {
                let spent = -i64::from(p.m_Mining.m_byDelaySec);
                let battery = p.m_dbInven.find_by_serial(p.m_Mining.m_wBatterySerial);
                let left = battery
                    .and_then(|at| p.Emb_AlterDurPoint(STORAGE_POS_INVEN, at as u8, spent))
                    .map_or(0, |(_, left)| left);
                if let (Some(at), 0) = (battery, left) {
                    p.Emb_DelStorage(STORAGE_POS_INVEN, at as u8);
                }
                self.m_OreAmount.m_dwRemain = self.m_OreAmount.m_dwRemain.saturating_sub(1);
                dug_ore = tables.item_code(TABLE_ORE, u16::from(byOreIndex));
                _mine_complete_result_zocl {
                    byErrCode: 0,
                    wEquipLeftDur,
                    wBatteryLeftDur: left as u16,
                    byOreIndex,
                    wOreSerial,
                    byOreDur,
                }
            }
            Err(byErrCode) => _mine_complete_result_zocl {
                byErrCode,
                wEquipLeftDur,
                wBatteryLeftDur: 0xFFFF,
                byOreIndex: 0xFF,
                wOreSerial: 0xFFFF,
                byOreDur: 0xFF,
            },
        };
        if let Some(code) = dug_ore {
            self.quest_act(slot, ACT_MINE, &code, 1, false, out);
        }
        let byOreIndex = u16::from(frame.byOreIndex);
        out.push(Self::frame_for_slot(slot, frame.encode()));
        if dug.is_ok() {
            let level = ore_row(&tables, byOreIndex).map_or(0, |o| o.level);
            self.economy_ore(slot, level, 1, false);
            if let Some(ore) = golden {
                self.golden_ore_dug(ore);
                let item = plain_item(TABLE_ORE, ore, 1);
                self.tell_golden_box(slot, crate::event_points::BOX_MINED, &item, out);
            }
        }
    }

    fn dig(&mut self, tables: &GameDataTables, idx: usize, ore: u8) -> Result<(u8, u16, u8), u8> {
        if self.m_OreAmount.m_dwRemain == 0 {
            return Err(27);
        }
        let p = &mut self.players[idx];
        let battery = p.m_dbInven.GetPtrFromSerial(p.m_Mining.m_wBatterySerial).ok_or(8)?;
        if battery.m_bLock {
            return Err(12);
        }
        ore_row(tables, u16::from(ore)).ok_or(9)?;
        let room = p.active_inven_capacity();
        let stack = p.m_dbInven.m_pStorageList.iter().take(room).position(|i| {
            i.m_bLoad
                && i.m_byTableCode == TABLE_ORE
                && i.m_wItemIndex == u16::from(ore)
                && i.m_dwDur < MAX_OVERLAP_STACK
                && !i.m_bLock
        });
        if stack.is_none() && p.m_dbInven.GetIndexEmptyCon(room).is_none() {
            return Err(10);
        }
        if p.m_Mining.m_zMinePos != p.mine_pos() {
            return Err(13);
        }
        if let Some(at) = stack {
            let (serial, amount) =
                p.Emb_AlterDurPoint(STORAGE_POS_INVEN, at as u8, 1).ok_or(10)?;
            return Ok((ore, serial, amount as u8));
        }
        let at = p.Emb_AddInven(plain_item(TABLE_ORE, u16::from(ore), 1)).ok_or(10)?;
        Ok((ore, p.m_dbInven.m_pStorageList[usize::from(at)].m_wSerial, 1))
    }

    /// Finished digs, the regrading of the veins and the ore rate.
    pub fn tick_player_mining(&mut self, out: &mut Vec<ClientGateCommand>) {
        let now = self.now_ms();
        let ready: Vec<u16> = (0u16..)
            .zip(&self.players)
            .filter(|(_, p)| p.m_Mining.m_bMining && now > p.m_Mining.m_u64MineNextTime)
            .map(|(slot, _)| slot)
            .collect();
        for slot in ready {
            self.pc_MineComplete(slot, out);
        }
        let rate = self.m_OreAmount.deposit_rate();
        if rate != self.m_OreAmount.told_rate {
            self.m_OreAmount.told_rate = rate;
            for (slot, p) in (0u16..).zip(&self.players) {
                if p.m_bLive && p.m_bMapIn {
                    self.send_ore_amount(slot, out);
                }
            }
        }
    }

    /// Native: `SetRangeGrade` for all veins, at the start and every 30 minutes (`.c:168075`).
    pub(crate) fn regrade_veins(&mut self, now_sec: u32) {
        if now_sec < self.m_dwNextVeinGrade {
            return;
        }
        self.m_dwNextVeinGrade = now_sec.saturating_add(REGRADE_SECS);
        for vein in self.maps.iter_mut().flat_map(|m| &mut m.m_pResDummy) {
            let random = self.m_CombatRng.next_u32();
            vein.SetRangeGrade(random >> 8, random & 1 == 1);
        }
    }

    /// Native: `SendMsg_RemainOreRate` `[14, 68]` and `SendMsg_OreTransferCount` `[14, 69]`
    /// (`.c:111000`, `.c:111057`), also at login (`.c:50859`).
    pub(crate) fn send_ore_amount(&self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let ore = &self.m_OreAmount;
        out.push(Self::frame_for_slot(slot, remain_ore_rate_inform(ore.deposit_rate())));
        out.push(Self::frame_for_slot(slot, ore_transfer_count_inform(ore.m_byTransferCount)));
    }

    /// Native: `CPlayer::pc_OreCutting` (`.c:100828`), `[14, 9]` -> `[14, 10]`.
    pub fn pc_OreCutting(
        &mut self,
        slot: u16,
        req: &_ore_cutting_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        let (true, Some(tables)) = (self.players[idx].is_free_to_act(), self.data_tables.clone()) else {
            return;
        };
        if u64::from(req.byProcessNum) > MAX_OVERLAP_STACK {
            return;
        }
        let result = self.cut_ore(&tables, idx, req, out).unwrap_or_else(|byErrCode| {
            _ore_cutting_result_zocl { byErrCode, ..Default::default() }
        });
        out.push(Self::frame_for_slot(slot, result.encode()));
    }

    /// `.c:100970-101029`: processing points and the counts for the rates of tomorrow.
    fn ore_was_cut(
        &mut self,
        slot: u16,
        ore: &OreRow,
        cost: u32,
        amount: u8,
        out: &mut Vec<ClientGateCommand>,
    ) {
        self.economy_trade(slot, -i64::from(cost / 2000), 0);
        self.economy_ore(slot, ore.level, u32::from(amount), true);
        let points = ore.process_point.saturating_mul(u32::from(amount));
        self.add_action_point(slot, crate::event_points::POINT_PROCESS, points, out);
    }

    fn cut_ore(
        &mut self,
        tables: &GameDataTables,
        idx: usize,
        req: &_ore_cutting_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) -> Result<_ore_cutting_result_zocl, u8> {
        let tax = u64::from(self.eGetTexRate(self.players[idx].race_index()));
        let p = &mut self.players[idx];
        if !p.m_Mining.m_wCuttingResBuffer.is_empty() {
            return Err(4);
        }
        let item = p.m_dbInven.GetPtrFromSerial(req.wOreSerial).ok_or(1)?;
        if item.m_byTableCode != TABLE_ORE {
            return Err(1);
        }
        if item.m_bLock {
            return Err(11);
        }
        let (at, index) = (item.m_byStorageIndex, item.m_wItemIndex);
        let ore = ore_row(tables, index).ok_or(1)?;
        if u64::from(req.byProcessNum) > item.m_dwDur {
            return Err(2);
        }
        // `eGetMgrValue` is a constant 1000, so its share doubles the price (`.c:100903`).
        let cost = ore.process_price * 2 * u64::from(req.byProcessNum) * (10_000 + tax) / 10_000;
        let cost = u32::try_from(cost).ok().filter(|c| *c <= p.m_dwDalant).ok_or(3)?;

        for _ in 0..req.byProcessNum {
            let span = (ore.most - ore.fewest + 1).max(1) as u32;
            let kinds = ore.fewest + self.m_CombatRng.next_range_u32(span) as i32;
            for _ in 0..kinds.max(0) {
                let roll = self.m_CombatRng.next_u32() & 0x7FFF_FFFF;
                if let Some(resource) = tables.craft.ore_resource(index, roll) {
                    let amount = p.m_Mining.m_wCuttingResBuffer.entry(resource).or_default();
                    *amount = amount.saturating_add(1);
                }
            }
        }
        let left = p
            .Emb_AlterDurPoint(STORAGE_POS_INVEN, at, -i64::from(req.byProcessNum))
            .map_or(0, |(_, left)| left);
        if left == 0 {
            p.Emb_DelStorage(STORAGE_POS_INVEN, at);
        }
        p.m_dwDalant -= cost;
        self.ore_was_cut(idx as u16, &ore, cost, req.byProcessNum, out);
        let p = &self.players[idx];
        Ok(_ore_cutting_result_zocl {
            byErrCode: 0,
            byLeftNum: left as u8,
            dwLeftDalant: p.m_dwDalant,
            dwConsumDalant: cost,
            ResList: p
                .m_Mining
                .m_wCuttingResBuffer
                .iter()
                .map(|(&wResIndex, &byAddAmount)| _ore_cutting_result_zocl_list {
                    wResIndex,
                    byAddAmount,
                })
                .collect(),
        })
    }

    /// Native: `CPlayer::pc_OreIntoBag` (`.c:101036`), `[14, 11]` -> `[14, 12]`. Serial 0xFFFF
    /// makes a new stack.
    pub fn pc_OreIntoBag(
        &mut self,
        slot: u16,
        req: &_ore_into_bag_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        let (true, Some(tables)) = (self.players[idx].is_free_to_act(), self.data_tables.clone()) else {
            return;
        };
        if u64::from(req.byAddAmount) > MAX_OVERLAP_STACK {
            return;
        }
        let result = self.take_resource(&tables, idx, req).unwrap_or_else(|byErrCode| {
            _ore_into_bag_result_zocl { byErrCode, wNewSerial: req.wSerial, byCsMethod: 0, dwT: 0 }
        });
        if let Some(code) =
            tables.item_code(TABLE_RESOURCE, req.wResIndex).filter(|_| result.byErrCode == 0)
        {
            self.quest_act(slot, ACT_ORE_INTO_BAG, &code, u16::from(req.byAddAmount), false, out);
        }
        out.push(Self::frame_for_slot(slot, result.encode()));
    }

    fn take_resource(
        &mut self,
        tables: &GameDataTables,
        idx: usize,
        req: &_ore_into_bag_request_clzo,
    ) -> Result<_ore_into_bag_result_zocl, u8> {
        let (byCsMethod, dwT) = Self::time_limit_from_now(tables, TABLE_RESOURCE, req.wResIndex);
        let p = &mut self.players[idx];
        let waiting = p.m_Mining.m_wCuttingResBuffer.get(&req.wResIndex).copied().unwrap_or(0);
        // Taking nothing would make an empty stack in the original.
        if req.byAddAmount > waiting || req.byAddAmount == 0 {
            return Err(2);
        }
        let stack = if req.wSerial == INVALID_ITEM_SERIAL {
            None
        } else {
            let item = p.m_dbInven.GetPtrFromSerial(req.wSerial).ok_or(5)?;
            if (item.m_byTableCode, item.m_wItemIndex) != (TABLE_RESOURCE, req.wResIndex) {
                return Err(7);
            }
            if item.m_bLock {
                return Err(11);
            }
            if item.m_dwDur + u64::from(req.byAddAmount) > MAX_OVERLAP_STACK {
                return Err(6);
            }
            Some(item.m_byStorageIndex)
        };
        let timed = tables.item_time_limit(TABLE_RESOURCE, req.wResIndex).is_some();
        let wNewSerial = match stack.filter(|_| !timed) {
            Some(at) => {
                p.Emb_AlterDurPoint(STORAGE_POS_INVEN, at, i64::from(req.byAddAmount)).ok_or(5)?.0
            }
            None => {
                let mut item = plain_item(TABLE_RESOURCE, req.wResIndex, req.byAddAmount);
                (item.m_byCsMethod, item.m_dwT) = (byCsMethod, dwT);
                let at = p.Emb_AddInven(item).ok_or(4)?;
                p.m_dbInven.m_pStorageList[usize::from(at)].m_wSerial
            }
        };
        if req.byAddAmount == waiting {
            p.m_Mining.m_wCuttingResBuffer.remove(&req.wResIndex);
        } else {
            p.m_Mining.m_wCuttingResBuffer.insert(req.wResIndex, waiting - req.byAddAmount);
        }
        Ok(_ore_into_bag_result_zocl { byErrCode: 0, wNewSerial, byCsMethod, dwT })
    }

    /// Native: `CPlayer::pc_CuttingComplete` (`.c:101141`), `[14, 13]` -> `[14, 14]`: the
    /// resources left in the window are sold for half their gold price.
    pub fn pc_CuttingComplete(
        &mut self,
        slot: u16,
        _req: &_cutting_complete_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        let (true, Some(tables)) = (self.players[idx].is_free_to_act(), self.data_tables.clone()) else {
            return;
        };
        let tax = u64::from(self.eGetTexRate(self.players[idx].race_index()));
        let time = self.play_time_rate(slot);
        let p = &mut self.players[idx];
        // `_ResourceItem_fld::m_nAncStdPrice` @356.
        let price = |index: u16| {
            let row = tables.m_tblItemData.get(usize::from(TABLE_RESOURCE))?;
            let bytes = row.GetRecord(usize::from(index))?.get(356..360)?;
            u64::try_from(i32::from_le_bytes(bytes.try_into().ok()?)).ok()
        };
        let worth: u64 = p
            .m_Mining
            .m_wCuttingResBuffer
            .iter()
            .map(|(&index, &amount)| u64::from(amount) * price(index).unwrap_or(0) / 2)
            .sum();
        let gold = u64::from(p.m_dwGold) + (((worth * (10_000 - tax) / 10_000) as f64) * time) as u64;
        let byRet = u8::from(gold > u64::from(MAX_GOLD));
        if byRet == 0 {
            p.m_dwGold = gold as u32;
            p.m_Mining.m_wCuttingResBuffer.clear();
        }
        let frame = _cutting_complete_result_zocl { dwLeftGold: p.m_dwGold, byRet };
        out.push(Self::frame_for_slot(slot, frame.encode()));
    }
}

pub(crate) fn plain_item(table: u8, index: u16, amount: u8) -> _STORAGE_LIST_db_con {
    _STORAGE_LIST_db_con {
        m_bLoad: true,
        m_byTableCode: table,
        m_wItemIndex: index,
        m_dwDur: u64::from(amount),
        m_dwLv: EMPTY_UPT_INFO,
        m_wSerial: INVALID_ITEM_SERIAL,
        ..Default::default()
    }
}
