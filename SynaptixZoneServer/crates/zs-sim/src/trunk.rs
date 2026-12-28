//! Account bank ("trunk", Major `34`), native `CPlayer::pc_Trunk*` (`.exe.c:115281-117020`).
//!
//! Our deviation: a worn item cannot go straight between the equipment window and the bank
//! (answered with code `44`).

#![allow(non_snake_case, non_camel_case_types)]

use zs_data::m4_tables::IsOverLapItem;
use zs_protocol::item_wire::{
    _trunk_alter_item_slot_request_clzo, _trunk_change_passwd_request_clzo,
    _trunk_change_passwd_result_zocl, _trunk_create_cost_is_free_result_zocl,
    _trunk_division_request_clzo, _trunk_division_result_zocl, _trunk_download_request_clzo,
    _trunk_download_result_zocl, _trunk_download_result_zocl_list, _trunk_est_request_clzo,
    _trunk_est_result_zocl, _trunk_extend_result_zocl, _trunk_hint_answer_request_clzo,
    _trunk_hint_answer_result_zocl, _trunk_io_merge_request_clzo, _trunk_io_money_request_clzo,
    _trunk_io_money_result_zocl, _trunk_io_move_request_clzo, _trunk_io_result_zocl,
    _trunk_io_swap_request_clzo, _trunk_pw_hint_index_result_zocl,
};
use zs_protocol::read_fixed_cstr;

use crate::inventory::{
    MAX_EXT_TRUNK_SLOTS,
    MAX_INVEN_SLOTS, MAX_OVERLAP_STACK, MAX_TRUNK_SLOTS, STORAGE_POS_EMBELLISH,
    STORAGE_POS_EQUIP, STORAGE_POS_EXT_TRUNK, STORAGE_POS_INVEN, STORAGE_POS_TRUNK, _STORAGE_LIST, _STORAGE_LIST_db_con,
};
use crate::store_and_trunk::{MAX_DALANT, MAX_GOLD, MAX_STORE_DIST};
use crate::{CMainThread, CPlayer, ClientGateCommand};

pub const TRUNK_EST_DALANT_COST: u32 = 100_000;
pub const TRUNK_EXTEND_DALANT_COST: u32 = 500_000;
/// Most Dalant the bank holds; lower than what a character can carry (`.exe.c:116850`).
pub const MAX_TRUNK_DALANT: f64 = 1_000_000_000.0;
/// `m_nStore_trade` of the bank NPC (`IsBeNearStore(this, 10)`).
pub(crate) const STORE_TRADE_BANK: i32 = 10;

const ERR_PASSWORD: u8 = 1;
const ERR_NO_TRUNK: u8 = 2;
const ERR_PASSWORD_LENGTH: u8 = 3;
const ERR_FULL_SIZE: u8 = 4;
const ERR_ALREADY_EXISTS: u8 = 5;
const ERR_MONEY: u8 = 6;
const ERR_AMOUNT: u8 = 7;
const ERR_NO_ROOM: u8 = 8;
const ERR_NO_ITEM: u8 = 9;
const ERR_LOCKED: u8 = 10;
const ERR_NOT_STACK: u8 = 11;
const ERR_OTHER_ITEM: u8 = 12;
const ERR_FAR_FROM_NPC: u8 = 13;
const ERR_NOT_OPEN: u8 = 14;
const ERR_HINT_ANSWER: u8 = 15;
const ERR_RACE: u8 = 17;
const ERR_NOT_STORABLE: u8 = 18;
const ERR_CHARACTER_LIMIT: u8 = 19;
const ERR_TRUNK_LIMIT: u8 = 20;
const ERR_MONEY_INPUT: u8 = 21;
const ERR_EXPIRE_TIME: u8 = 23;
const ERR_EQUIP: u8 = 44;

impl CPlayer {
    fn trunk_storage(&self, code: u8) -> Option<&_STORAGE_LIST> {
        match code {
            STORAGE_POS_INVEN => Some(&self.m_dbInven),
            STORAGE_POS_TRUNK => Some(&self.m_Trunk.m_dbTrunk),
            STORAGE_POS_EXT_TRUNK => Some(&self.m_Trunk.m_dbExtTrunk),
            _ => None,
        }
    }

    fn trunk_storage_mut(&mut self, code: u8) -> Option<&mut _STORAGE_LIST> {
        match code {
            STORAGE_POS_INVEN => Some(&mut self.m_dbInven),
            STORAGE_POS_TRUNK => Some(&mut self.m_Trunk.m_dbTrunk),
            STORAGE_POS_EXT_TRUNK => Some(&mut self.m_Trunk.m_dbExtTrunk),
            _ => None,
        }
    }

    /// Places in use of a storage.
    fn trunk_places(&self, code: u8) -> usize {
        match code {
            STORAGE_POS_TRUNK => usize::from(self.m_Trunk.m_byTrunkSlotNum),
            STORAGE_POS_EXT_TRUNK => usize::from(self.m_Trunk.m_byExtTrunkSlotNum),
            _ => self.active_inven_capacity(),
        }
    }

    /// The race that stored the item of this place.
    fn trunk_place_race(&mut self, code: u8, at: u8) -> Option<&mut u8> {
        match code {
            STORAGE_POS_TRUNK => self.m_Trunk.m_byItemSlotRace.get_mut(usize::from(at)),
            STORAGE_POS_EXT_TRUNK => self.m_Trunk.m_byExtItemSlotRace.get_mut(usize::from(at)),
            _ => None,
        }
    }

    fn trunk_item(&self, code: u8, serial: u16) -> Result<&_STORAGE_LIST_db_con, u8> {
        let item = self
            .trunk_storage(code)
            .and_then(|l| l.GetPtrFromSerial(serial))
            .ok_or(ERR_NO_ITEM)?;
        if item.m_bLock {
            return Err(ERR_LOCKED);
        }
        Ok(item)
    }
}

/// The bank or its extension.
fn is_bank(code: u8) -> bool {
    matches!(code, STORAGE_POS_TRUNK | STORAGE_POS_EXT_TRUNK)
}

/// The bag and the two parts of the bank. Worn items are refused: this client moves them through
/// the bag.
fn check_io_pair(start: u8, target: u8) -> Result<(), u8> {
    let worn = |code| matches!(code, STORAGE_POS_EQUIP | STORAGE_POS_EMBELLISH);
    let known = |code| code == STORAGE_POS_INVEN || is_bank(code);
    if (is_bank(start) && worn(target)) || (worn(start) && is_bank(target)) {
        return Err(ERR_EQUIP);
    }
    if start != target && known(start) && known(target) {
        Ok(())
    } else {
        Err(ERR_NO_ROOM)
    }
}

impl CMainThread {
    /// Native: the guards of `CNetworkEX::Trunk*Request` (`.exe.c:199281`): no answer while
    /// trading or dead.
    fn trunk_user(&self, slot: u16) -> Option<usize> {
        let idx = usize::from(slot);
        self.players
            .get(idx)
            .filter(|p| p.m_bLoad && p.m_bLive && !p.m_DTrade.m_bTrading)
            .map(|_| idx)
    }

    /// Native: `IsBeNearStore` (`.exe.c:256696`): a store with this `m_nStore_trade` is close.
    pub(crate) fn is_near_store(&self, player: &CPlayer, trade: i32) -> bool {
        self.m_Stores.iter().any(|s| {
            s.m_nStoreTrade == trade
                && s.m_wMapIndex == player.m_wMapIndex
                && crate::battle::dist_3d(s.m_fCenterPos, player.m_fCurPos) < MAX_STORE_DIST
        })
    }

    pub(crate) fn is_near_any_store(&self, player: &CPlayer) -> bool {
        self.m_Stores.iter().any(|s| self.is_near_store(player, s.m_nStoreTrade))
    }

    fn check_near_bank(&self, player: &CPlayer) -> Result<(), u8> {
        if self.is_near_store(player, STORE_TRADE_BANK) {
            Ok(())
        } else {
            Err(ERR_FAR_FROM_NPC)
        }
    }

    /// The three checks every open-bank action starts with, in native order.
    fn check_trunk_open(&self, player: &CPlayer) -> Result<(), u8> {
        self.check_near_bank(player)?;
        if !player.m_Trunk.m_bTrunkOpen {
            return Err(ERR_NOT_OPEN);
        }
        if player.m_Trunk.m_byTrunkSlotNum == 0 {
            return Err(ERR_NO_TRUNK);
        }
        Ok(())
    }

    fn check_storable(&self, item: &_STORAGE_LIST_db_con) -> Result<(), u8> {
        let ok = self
            .data_tables
            .as_deref()
            .is_none_or(|t| t.IsTrunkIOAble(item.m_byTableCode, item.m_wItemIndex));
        if ok {
            Ok(())
        } else {
            Err(ERR_NOT_STORABLE)
        }
    }

    /// Fee for taking `amount` of an item out of the bank: the storage price plus the trade tax.
    /// Putting an item in is free (`.exe.c:115806-115819`).
    fn trunk_fee(&self, race: u8, item: &_STORAGE_LIST_db_con, amount: u64) -> u32 {
        let price = self
            .data_tables
            .as_deref()
            .and_then(|t| t.get_item_proto(item.m_byTableCode, item.m_wItemIndex))
            .map_or(0, |p| u64::from(p.storage_price));
        let count = if IsOverLapItem(item.m_byTableCode) {
            amount
        } else {
            1
        };
        let fee = price
            .saturating_mul(count)
            .saturating_mul(10_000 + u64::from(self.eGetTexRate(race)))
            / 10_000;
        u32::try_from(fee).unwrap_or(u32::MAX)
    }

    /// Items leave the bank only for a character of the race that stored them, and only in the
    /// headquarters map of that race (`.exe.c:115824-115860`).
    fn check_trunk_race(
        &self,
        player: &CPlayer,
        code: u8,
        item: &_STORAGE_LIST_db_con,
    ) -> Result<(), u8> {
        let race = player.race_index();
        let at = usize::from(item.m_byStorageIndex);
        let stored = match code {
            STORAGE_POS_EXT_TRUNK => player.m_Trunk.m_byExtItemSlotRace[at],
            _ => player.m_Trunk.m_byItemSlotRace[at],
        };
        // Rows saved without a race stay usable.
        if stored != 0xFF && stored != race {
            return Err(ERR_RACE);
        }
        let Some(map) = self.maps.get(usize::from(player.m_wMapIndex)) else {
            return Ok(());
        };
        let home = match map.m_pMapSet.m_strCode.to_ascii_lowercase().as_str() {
            "neutralb" => 0,
            "neutralc" => 1,
            "neutrala" => 2,
            _ => return Err(ERR_RACE),
        };
        if home == race {
            Ok(())
        } else {
            Err(ERR_RACE)
        }
    }

    /// Native: `CPlayer::pc_TrunkCreateCostIsFreeRequest` (`.exe.c:117004`, `[34, 24]` ->
    /// `[34, 25]`): `2` = has a bank, `1` = must pay, `0` = free. The client takes `0` as free.
    pub fn pc_TrunkCreateCostIsFreeRequest(&self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let Some(idx) = self.trunk_user(slot) else {
            return;
        };
        let trunk = &self.players[idx].m_Trunk;
        let byRet = if trunk.m_byTrunkSlotNum != 0 {
            2
        } else {
            u8::from(!trunk.m_bCreateTrunkFree)
        };
        out.push(Self::frame_for_slot(
            slot,
            _trunk_create_cost_is_free_result_zocl { byRet }.encode(),
        ));
    }

    fn trunk_est(&mut self, idx: usize, req: &_trunk_est_request_clzo) -> Result<(), u8> {
        let player = &self.players[idx];
        self.check_near_bank(player)?;
        let password = read_fixed_cstr(&req.wszPassword);
        if !(2..=12).contains(&password.len()) {
            return Err(ERR_PASSWORD_LENGTH);
        }
        if player.m_Trunk.m_byTrunkSlotNum != 0 {
            return Err(ERR_ALREADY_EXISTS);
        }
        let cost = if player.m_Trunk.m_bCreateTrunkFree {
            0
        } else {
            TRUNK_EST_DALANT_COST
        };
        if player.m_dwDalant < cost {
            return Err(ERR_MONEY);
        }
        let player = &mut self.players[idx];
        player.m_dwDalant -= cost;
        let trunk = &mut player.m_Trunk;
        trunk.m_byTrunkSlotNum = 20;
        trunk.m_wszTrunkPasswd = password;
        trunk.m_byTrunkHintIndex = req.byHintIndex;
        trunk.m_wszTrunkHintAnswer = read_fixed_cstr(&req.wszHintAnswer);
        trunk.m_dTrunkDalant = 0.0;
        trunk.m_dTrunkGold = 0.0;
        trunk.m_bTrunkOpen = true;
        Ok(())
    }

    /// Native: `CPlayer::pc_TrunkEstRequest` (`.exe.c:115319`, `[34, 1]` -> `[34, 2]`, then
    /// `[34, 4]` when it worked).
    pub fn pc_TrunkEstRequest(
        &mut self,
        slot: u16,
        req: &_trunk_est_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(idx) = self.trunk_user(slot) else {
            return;
        };
        let byRetCode = self.trunk_est(idx, req).err().unwrap_or(0);
        out.push(Self::frame_for_slot(
            slot,
            _trunk_est_result_zocl {
                byRetCode,
                dwLeftDalant: self.players[idx].m_dwDalant,
                // Native sends a nation key here; the client does not read it.
                szPW: [0; 16],
            }
            .encode(),
        ));
        if byRetCode == 0 {
            self.SendMsg_TrunkDownloadResult(slot, 0, out);
        }
    }

    /// Native: `CPlayer::SendMsg_TrunkDownloadResult` (`.exe.c:108289`, `[34, 4]`).
    fn SendMsg_TrunkDownloadResult(
        &self,
        slot: u16,
        byRetCode: u8,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let trunk = &self.players[usize::from(slot)].m_Trunk;
        let mut reply = _trunk_download_result_zocl {
            byRetCode,
            dDalant: trunk.m_dTrunkDalant,
            dGold: trunk.m_dTrunkGold,
            ..Default::default()
        };
        if byRetCode == 0 {
            reply.byPackNum = trunk.m_byTrunkSlotNum / 20;
            reply.byExtPackNum = trunk.m_byExtTrunkSlotNum / 20;
            let list = |storage: &_STORAGE_LIST, races: &[u8], first: u8| {
                let loaded = storage.m_pStorageList.iter().zip(races).filter(|(i, _)| i.m_bLoad);
                loaded
                    .map(|(item, byRace)| _trunk_download_result_zocl_list {
                        wSerial: item.m_wSerial,
                        byTableCode: item.m_byTableCode,
                        wItemIndex: item.m_wItemIndex,
                        dwDurPoint: item.m_dwDur,
                        byClientIndex: item.m_byClientIndex + first,
                        dwUptInfo: item.m_dwLv,
                        byRace: *byRace,
                        byCsMethod: item.m_byCsMethod,
                        dwT: item.m_dwT,
                    })
                    .collect()
            };
            reply.List = list(&trunk.m_dbTrunk, &trunk.m_byItemSlotRace, 0);
            // The client counts these places from 100 up (`.c:108358`).
            reply.ExtList = list(&trunk.m_dbExtTrunk, &trunk.m_byExtItemSlotRace, 100);
        }
        out.push(Self::frame_for_slot(slot, reply.encode()));
    }

    /// Native: `CPlayer::pc_TrunkDownloadRequest` (`.exe.c:115281`, `[34, 3]` -> `[34, 4]`).
    pub fn pc_TrunkDownloadRequest(
        &mut self,
        slot: u16,
        req: &_trunk_download_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(idx) = self.trunk_user(slot) else {
            return;
        };
        let player = &self.players[idx];
        let byRetCode = if let Err(code) = self.check_near_bank(player) {
            code
        } else if player.m_Trunk.m_byTrunkSlotNum == 0 {
            ERR_NO_TRUNK
        } else if read_fixed_cstr(&req.wszPassword) != player.m_Trunk.m_wszTrunkPasswd {
            ERR_PASSWORD
        } else {
            0
        };
        if byRetCode == 0 {
            self.players[idx].m_Trunk.m_bTrunkOpen = true;
        }
        self.SendMsg_TrunkDownloadResult(slot, byRetCode, out);
    }

    fn trunk_change_passwd(
        &mut self,
        idx: usize,
        req: &_trunk_change_passwd_request_clzo,
    ) -> Result<(), u8> {
        let player = &self.players[idx];
        self.check_trunk_open(player)?;
        if read_fixed_cstr(&req.wszPrevPasswd) != player.m_Trunk.m_wszTrunkPasswd {
            return Err(ERR_PASSWORD);
        }
        let password = read_fixed_cstr(&req.wszChngPasswd);
        if !(2..=12).contains(&password.len()) {
            return Err(ERR_PASSWORD_LENGTH);
        }
        let trunk = &mut self.players[idx].m_Trunk;
        trunk.m_wszTrunkPasswd = password;
        trunk.m_byTrunkHintIndex = req.byHintIndex;
        trunk.m_wszTrunkHintAnswer = read_fixed_cstr(&req.wszHintAnswer);
        Ok(())
    }

    /// Native: `CPlayer::pc_TrunkChangePasswdRequest` (`.exe.c:115448`, `[34, 5]` -> `[34, 6]`).
    pub fn pc_TrunkChangePasswdRequest(
        &mut self,
        slot: u16,
        req: &_trunk_change_passwd_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(idx) = self.trunk_user(slot) else {
            return;
        };
        let byRetCode = self.trunk_change_passwd(idx, req).err().unwrap_or(0);
        out.push(Self::frame_for_slot(
            slot,
            _trunk_change_passwd_result_zocl { byRetCode }.encode(),
        ));
    }

    fn trunk_extend(&mut self, idx: usize) -> Result<(), u8> {
        let player = &self.players[idx];
        self.check_trunk_open(player)?;
        if usize::from(player.m_Trunk.m_byTrunkSlotNum) >= MAX_TRUNK_SLOTS {
            return Err(ERR_FULL_SIZE);
        }
        if player.m_dwDalant < TRUNK_EXTEND_DALANT_COST {
            return Err(ERR_MONEY);
        }
        let player = &mut self.players[idx];
        player.m_dwDalant -= TRUNK_EXTEND_DALANT_COST;
        player.m_Trunk.m_byTrunkSlotNum = (player.m_Trunk.m_byTrunkSlotNum + 20).min(100);
        Ok(())
    }

    /// Native: `CPlayer::pc_TrunkExtendRequest` (`.exe.c:115543`, `[34, 7]` -> `[34, 8]`).
    pub fn pc_TrunkExtendRequest(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let Some(idx) = self.trunk_user(slot) else {
            return;
        };
        let byRetCode = self.trunk_extend(idx).err().unwrap_or(0);
        let player = &self.players[idx];
        out.push(Self::frame_for_slot(
            slot,
            _trunk_extend_result_zocl {
                byRetCode,
                byPackNum: player.m_Trunk.m_byTrunkSlotNum / 20,
                dwLeftDalant: player.m_dwDalant,
                dwConsumDanlant: TRUNK_EXTEND_DALANT_COST,
            }
            .encode(),
        ));
    }

    /// Native: `CPlayer::pc_PotionUseTrunkExtend` (`.c:117023`), `[34, 26]`: fills the bank up to
    /// 100 places and adds 20 of the extended one, twice at most.
    pub(crate) fn pc_PotionUseTrunkExtend(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let trunk = &mut self.players[usize::from(slot)].m_Trunk;
        let mut more = 0;
        let ret = if trunk.m_byTrunkSlotNum == 0 {
            ERR_NO_TRUNK
        } else if usize::from(trunk.m_byExtTrunkSlotNum) >= MAX_EXT_TRUNK_SLOTS {
            ERR_FULL_SIZE
        } else {
            more = (MAX_TRUNK_SLOTS as u8).saturating_sub(trunk.m_byTrunkSlotNum);
            trunk.m_byTrunkSlotNum += more;
            trunk.m_byExtTrunkSlotNum += 20;
            0
        };
        let body = vec![ret, trunk.m_byExtTrunkSlotNum / 20, more / 20];
        out.push(Self::frame_for_slot(slot, zs_protocol::frame::RfFrame::new(34, 26, body)));
    }

    /// Sends `[34, 17]`. `fee` is what the action cost, or would have cost.
    fn SendMsg_TrunkIoResult(
        &self,
        slot: u16,
        byCase: u8,
        byRetCode: u8,
        fee: u32,
        out: &mut Vec<ClientGateCommand>,
    ) {
        out.push(Self::frame_for_slot(
            slot,
            _trunk_io_result_zocl {
                byCase,
                byRetCode,
                dwLeftDalant: self.players[usize::from(slot)].m_dwDalant,
                dwConsumDanlant: fee,
            }
            .encode(),
        ));
    }

    fn trunk_io_move(
        &mut self,
        idx: usize,
        req: &_trunk_io_move_request_clzo,
        fee: &mut u32,
    ) -> Result<(), u8> {
        let (start, target) = (req.byStartStorageIndex, req.byTarStorageIndex);
        let player = &self.players[idx];
        self.check_trunk_open(player)?;
        check_io_pair(start, target)?;
        let places = player.trunk_places(target);
        if is_bank(target) && usize::from(req.byClientSlotIndex) >= places {
            return Err(ERR_NO_ROOM);
        }
        let place = player
            .trunk_storage(target)
            .and_then(|list| list.GetIndexEmptyCon(places))
            .ok_or(ERR_NO_ROOM)?;
        let mut item = player.trunk_item(start, req.wItemSerial)?.clone();
        if is_bank(target) {
            self.check_storable(&item)?;
        }
        if is_bank(start) {
            *fee = self.trunk_fee(player.race_index(), &item, item.m_dwDur);
            if player.m_dwDalant < *fee {
                return Err(ERR_MONEY);
            }
            self.check_trunk_race(player, start, &item)?;
        }

        let player = &mut self.players[idx];
        let old_place = item.m_byStorageIndex;
        player.Emb_DelStorage(start, old_place);
        item.m_byStorageIndex = place;
        item.m_byClientIndex = req.byClientSlotIndex.min(MAX_INVEN_SLOTS as u8 - 1);
        let race = player.race_index();
        if let Some(stored) = player.trunk_place_race(start, old_place) {
            *stored = 0xFF;
        }
        if let Some(stored) = player.trunk_place_race(target, place) {
            *stored = race;
        }
        if let Some(list) = player.trunk_storage_mut(target) {
            list.m_pStorageList[usize::from(place)] = item;
        }
        player.m_dwDalant -= *fee;
        Ok(())
    }

    /// Native: `CPlayer::pc_TrunkIoMoveRequest` (`.exe.c:115641`, `[34, 14]` -> `[34, 17]`).
    pub fn pc_TrunkIoMoveRequest(
        &mut self,
        slot: u16,
        req: &_trunk_io_move_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(idx) = self.trunk_user(slot) else {
            return;
        };
        let mut fee = 0;
        let code = self.trunk_io_move(idx, req, &mut fee).err().unwrap_or(0);
        self.SendMsg_TrunkIoResult(slot, 0, code, fee, out);
    }

    fn trunk_io_swap(
        &mut self,
        idx: usize,
        req: &_trunk_io_swap_request_clzo,
        fee: &mut u32,
    ) -> Result<(), u8> {
        let (start, target) = (req.byStartStorageIndex, req.byTarStorageIndex);
        let player = &self.players[idx];
        self.check_trunk_open(player)?;
        check_io_pair(start, target)?;
        let mut first = player.trunk_item(start, req.wStartItemSerial)?.clone();
        let mut second = player.trunk_item(target, req.wTarItemSerial)?.clone();
        let sides = [(start, &first), (target, &second)];
        for (code, item) in sides {
            if !is_bank(code) {
                self.check_storable(item)?;
            } else {
                *fee = fee.saturating_add(self.trunk_fee(player.race_index(), item, item.m_dwDur));
            }
        }
        if player.m_dwDalant < *fee {
            return Err(ERR_MONEY);
        }
        // Native checks the race only when the bank item is the first of the pair, which lets
        // the other direction go around the rule. Both directions are checked here.
        for (code, item) in sides.into_iter().filter(|s| is_bank(s.0)) {
            self.check_trunk_race(player, code, item)?;
        }

        let player = &mut self.players[idx];
        std::mem::swap(&mut first.m_byStorageIndex, &mut second.m_byStorageIndex);
        std::mem::swap(&mut first.m_byClientIndex, &mut second.m_byClientIndex);
        let race = player.race_index();
        for (code, item) in [(target, first), (start, second)] {
            let at = item.m_byStorageIndex;
            if let Some(stored) = player.trunk_place_race(code, at) {
                *stored = race;
            }
            if let Some(list) = player.trunk_storage_mut(code) {
                list.m_pStorageList[usize::from(at)] = item;
            }
        }
        player.m_dwDalant -= *fee;
        Ok(())
    }

    /// Native: `CPlayer::pc_TrunkIoSwapRequest` (`.exe.c:115950`, `[34, 15]` -> `[34, 17]`).
    pub fn pc_TrunkIoSwapRequest(
        &mut self,
        slot: u16,
        req: &_trunk_io_swap_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(idx) = self.trunk_user(slot) else {
            return;
        };
        let mut fee = 0;
        let code = self.trunk_io_swap(idx, req, &mut fee).err().unwrap_or(0);
        self.SendMsg_TrunkIoResult(slot, 1, code, fee, out);
    }

    fn trunk_io_merge(
        &mut self,
        idx: usize,
        req: &_trunk_io_merge_request_clzo,
        fee: &mut u32,
    ) -> Result<(), u8> {
        let (start, target) = (req.byStartStorageIndex, req.byTarStorageIndex);
        let player = &self.players[idx];
        self.check_trunk_open(player)?;
        check_io_pair(start, target)?;
        let from = player.trunk_item(start, req.wStartItemSerial)?;
        let to = player.trunk_item(target, req.wTarItemSerial)?;
        self.check_storable(from)?;
        self.check_storable(to)?;
        if !IsOverLapItem(from.m_byTableCode) || !IsOverLapItem(to.m_byTableCode) {
            return Err(ERR_NOT_STACK);
        }
        if from.m_byCsMethod != 0 && to.m_byCsMethod != 0 && from.m_dwT != to.m_dwT {
            return Err(ERR_EXPIRE_TIME);
        }
        if (from.m_byTableCode, from.m_wItemIndex) != (to.m_byTableCode, to.m_wItemIndex) {
            return Err(ERR_OTHER_ITEM);
        }
        let amount = u64::from(req.wMoveAmount);
        if from.m_dwDur < amount || to.m_dwDur + amount > MAX_OVERLAP_STACK {
            return Err(ERR_AMOUNT);
        }
        if is_bank(start) {
            *fee = self.trunk_fee(player.race_index(), from, amount);
        }
        if player.m_dwDalant < *fee {
            return Err(ERR_MONEY);
        }
        let (from_place, to_place) = (from.m_byStorageIndex, to.m_byStorageIndex);

        let player = &mut self.players[idx];
        player.Emb_AlterDurPoint(start, from_place, -(amount as i64));
        player.Emb_AlterDurPoint(target, to_place, amount as i64);
        player.m_dwDalant -= *fee;
        Ok(())
    }

    /// Native: `CPlayer::pc_TrunkIoMergeRequest` (`.exe.c:116342`, `[34, 16]` -> `[34, 17]`).
    pub fn pc_TrunkIoMergeRequest(
        &mut self,
        slot: u16,
        req: &_trunk_io_merge_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(idx) = self.trunk_user(slot) else {
            return;
        };
        // Native drops the packet for an amount outside 1..=98.
        if !(1..99).contains(&req.wMoveAmount) {
            return;
        }
        let mut fee = 0;
        let code = self.trunk_io_merge(idx, req, &mut fee).err().unwrap_or(0);
        self.SendMsg_TrunkIoResult(slot, 2, code, fee, out);
    }

    /// Native: `CPlayer::pc_TrunkAlterItemSlotRequest` (`.exe.c:116532`, `[34, 9]`, no reply).
    pub fn pc_TrunkAlterItemSlotRequest(
        &mut self,
        slot: u16,
        req: &_trunk_alter_item_slot_request_clzo,
    ) {
        if usize::from(req.byClientSlotIndex) >= MAX_TRUNK_SLOTS {
            return;
        }
        // Native reads only the low 16 bits of the serial.
        let serial = req.dwItemSerial as u16;
        let Some(player) = self.players.get_mut(usize::from(slot)) else {
            return;
        };
        let Some(list) = player.trunk_storage_mut(req.byStorageIndex) else { return };
        if let Some(item) = list.GetPtrFromSerialMut(serial) {
            item.m_byClientIndex = req.byClientSlotIndex;
        }
    }

    /// Checks and moves part of a stack inside the bank. Codes are the `[34, 11]` ones.
    fn trunk_division(
        &mut self,
        idx: usize,
        req: &_trunk_division_request_clzo,
        potion: bool,
    ) -> Result<(u16, u16), u8> {
        let player = &self.players[idx];
        self.check_near_bank(player)?;
        if !player.m_Trunk.m_bTrunkOpen {
            return Err(ERR_NOT_OPEN);
        }
        let list = player.trunk_storage(req.byStorageIndex).ok_or(5)?;
        let from = list.GetPtrFromSerial(req.wStartSerial).ok_or(5)?;
        let to = list.GetPtrFromSerial(req.wTarSerial).ok_or(5)?;
        if from.m_bLock || to.m_bLock {
            return Err(11);
        }
        let stackable = |table: u8| {
            if potion {
                table == 13
            } else {
                IsOverLapItem(table)
            }
        };
        if !stackable(from.m_byTableCode) || !stackable(to.m_byTableCode) {
            return Err(3);
        }
        if from.m_byCsMethod != 0 && to.m_byCsMethod != 0 && from.m_dwT != to.m_dwT {
            return Err(ERR_EXPIRE_TIME);
        }
        // Merging a stack into itself would create items.
        if req.wStartSerial == req.wTarSerial
            || (from.m_byTableCode, from.m_wItemIndex) != (to.m_byTableCode, to.m_wItemIndex)
        {
            return Err(6);
        }
        let amount = u64::from(req.wMoveAmount);
        if from.m_dwDur < amount {
            return Err(if potion { 4 } else { 8 });
        }
        if to.m_dwDur + amount > MAX_OVERLAP_STACK {
            return Err(if potion { 4 } else { 9 });
        }
        let (from_place, to_place) = (from.m_byStorageIndex, to.m_byStorageIndex);
        let player = &mut self.players[idx];
        let mut left = |place, delta| {
            player
                .Emb_AlterDurPoint(req.byStorageIndex, place, delta)
                .map_or(0, |(_, dur)| dur as u16)
        };
        Ok((left(from_place, -(amount as i64)), left(to_place, amount as i64)))
    }

    /// Native: `CPlayer::pc_TrunkResDivision` (`.exe.c:116561`, `[34, 10]` -> `[34, 11]`) and
    /// `pc_TrunkPotionDivision` (`.exe.c:116682`, `[34, 12]` -> `[34, 13]`, item errors are
    /// negative there).
    pub fn pc_TrunkDivisionRequest(
        &mut self,
        slot: u16,
        req: &_trunk_division_request_clzo,
        res_minor: u8,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(idx) = self.trunk_user(slot) else {
            return;
        };
        if req.wMoveAmount >= 99 {
            return;
        }
        let potion = res_minor == 13;
        let mut reply = _trunk_division_result_zocl {
            wParentSerial: req.wStartSerial,
            wChildSerial: req.wTarSerial,
            ..Default::default()
        };
        match self.trunk_division(idx, req, potion) {
            Ok((parent, child)) => {
                reply.wParentAmount = parent;
                reply.wChildAmount = child;
            }
            Err(code) if potion && code < ERR_FAR_FROM_NPC => {
                reply.byErrCode = code.wrapping_neg();
            }
            Err(code) => reply.byErrCode = code,
        }
        out.push(Self::frame_for_slot(slot, reply.encode(res_minor)));
    }

    fn trunk_io_money(&mut self, idx: usize, req: &_trunk_io_money_request_clzo) -> Result<(), u8> {
        let player = &self.players[idx];
        self.check_trunk_open(player)?;
        let (dalant, gold) = (f64::from(req.dwDalant), f64::from(req.dwGold));
        let trunk = &player.m_Trunk;
        if req.byCase == 0 {
            if player.m_dwDalant < req.dwDalant || player.m_dwGold < req.dwGold {
                return Err(ERR_MONEY);
            }
            if req.dwDalant > MAX_DALANT || req.dwGold > MAX_GOLD {
                return Err(ERR_MONEY_INPUT);
            }
            if trunk.m_dTrunkGold + gold > f64::from(MAX_GOLD)
                || trunk.m_dTrunkDalant + dalant > MAX_TRUNK_DALANT
            {
                return Err(ERR_TRUNK_LIMIT);
            }
            let player = &mut self.players[idx];
            player.m_dwDalant -= req.dwDalant;
            player.m_dwGold -= req.dwGold;
            player.m_Trunk.m_dTrunkDalant += dalant;
            player.m_Trunk.m_dTrunkGold += gold;
        } else {
            if dalant > trunk.m_dTrunkDalant || gold > trunk.m_dTrunkGold {
                return Err(ERR_MONEY);
            }
            if u64::from(player.m_dwDalant) + u64::from(req.dwDalant) > u64::from(MAX_DALANT)
                || u64::from(player.m_dwGold) + u64::from(req.dwGold) > u64::from(MAX_GOLD)
            {
                return Err(ERR_CHARACTER_LIMIT);
            }
            let player = &mut self.players[idx];
            player.m_dwDalant += req.dwDalant;
            player.m_dwGold += req.dwGold;
            player.m_Trunk.m_dTrunkDalant -= dalant;
            player.m_Trunk.m_dTrunkGold -= gold;
        }
        Ok(())
    }

    /// Native: `CPlayer::pc_TrunkIoMoneyRequest` (`.exe.c:116780`, `[34, 18]` -> `[34, 19]`):
    /// `byCase` `0` = put in, else take out. There is no fee.
    pub fn pc_TrunkIoMoneyRequest(
        &mut self,
        slot: u16,
        req: &_trunk_io_money_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(idx) = self.trunk_user(slot) else {
            return;
        };
        if req.dwDalant == 0 && req.dwGold == 0 {
            return;
        }
        let byRetCode = self.trunk_io_money(idx, req).err().unwrap_or(0);
        let player = &self.players[idx];
        out.push(Self::frame_for_slot(
            slot,
            _trunk_io_money_result_zocl {
                byRetCode,
                dTrunkDalant: player.m_Trunk.m_dTrunkDalant,
                dTrunkGold: player.m_Trunk.m_dTrunkGold,
                dwCharDalant: player.m_dwDalant,
                dwCharGold: player.m_dwGold,
                dwFeeDalant: 0,
            }
            .encode(),
        ));
    }

    /// Native: `CPlayer::pc_TrunkPwHintIndexRequest` (`.exe.c:116939`, `[34, 20]` -> `[34, 21]`).
    pub fn pc_TrunkPwHintIndexRequest(&self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let Some(idx) = self.trunk_user(slot) else {
            return;
        };
        let player = &self.players[idx];
        let byRetCode = match self.check_near_bank(player) {
            Err(code) => code,
            Ok(()) if player.m_Trunk.m_byTrunkSlotNum == 0 => ERR_NO_TRUNK,
            Ok(()) => 0,
        };
        out.push(Self::frame_for_slot(
            slot,
            _trunk_pw_hint_index_result_zocl {
                byRetCode,
                byHintIndex: player.m_Trunk.m_byTrunkHintIndex,
            }
            .encode(),
        ));
    }

    /// Native: `CPlayer::pc_TrunkHintAnswerRequest` (`.exe.c:116966`, `[34, 22]` -> `[34, 23]`).
    pub fn pc_TrunkHintAnswerRequest(
        &self,
        slot: u16,
        req: &_trunk_hint_answer_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(idx) = self.trunk_user(slot) else {
            return;
        };
        let player = &self.players[idx];
        let mut wszPassword = [0u8; 13];
        let byRetCode = if let Err(code) = self.check_near_bank(player) {
            code
        } else if player.m_Trunk.m_byTrunkSlotNum == 0 {
            ERR_NO_TRUNK
        } else if read_fixed_cstr(&req.wszHintAnswer) != player.m_Trunk.m_wszTrunkHintAnswer {
            ERR_HINT_ANSWER
        } else {
            for (to, from) in wszPassword[..12]
                .iter_mut()
                .zip(player.m_Trunk.m_wszTrunkPasswd.bytes())
            {
                *to = from;
            }
            0
        };
        out.push(Self::frame_for_slot(
            slot,
            _trunk_hint_answer_result_zocl {
                byRetCode,
                wszPassword,
            }
            .encode(),
        ));
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::store_and_trunk::CItemStore;
    use crate::SimConfig;
    use std::net::Ipv4Addr;
    use zs_protocol::frame::RfFrame;

    fn fixed<const N: usize>(text: &str) -> [u8; N] {
        let mut out = [0u8; N];
        out[..text.len()].copy_from_slice(text.as_bytes());
        out
    }

    fn world() -> CMainThread {
        let mut sim = CMainThread::new(SimConfig::default(), vec![]);
        sim.m_Stores = vec![CItemStore {
            m_dwStoreIndex: 1,
            m_strStoreCode: "bank".to_string(),
            m_wMapIndex: 0,
            m_byNpcRaceCode: 0,
            m_fCenterPos: [0.0; 3],
            m_nStoreTrade: STORE_TRADE_BANK,
            m_items: Vec::new(),
            ..Default::default()
        }];
        sim.users[0].m_bActive = true;
        let p = &mut sim.players[0];
        p.m_bLoad = true;
        p.m_bLive = true;
        p.m_bMapIn = true;
        p.m_byBagNum = 1;
        p.m_dwDalant = 1_000_000;
        for (place, dur, serial) in [(0u8, 30u64, 10u16), (1, 20, 11)] {
            p.m_dbInven.m_pStorageList[usize::from(place)] = _STORAGE_LIST_db_con {
                m_bLoad: true,
                m_byStorageIndex: place,
                m_byClientIndex: place,
                m_byTableCode: 13,
                m_wItemIndex: 3,
                m_dwDur: dur,
                m_wSerial: serial,
                ..Default::default()
            };
        }
        sim
    }

    /// Sends raw bytes as the real client does and returns every reply.
    fn send(sim: &mut CMainThread, minor: u8, body: &[u8]) -> Vec<(u8, Vec<u8>)> {
        let mut out = Vec::new();
        let frame = RfFrame::new(34, minor, body.to_vec());
        sim.ClientLineAnalysis(
            0,
            Ipv4Addr::LOCALHOST.octets(),
            &frame,
            &mut out,
            &mut Vec::new(),
            &mut Vec::new(),
        );
        out.into_iter()
            .filter_map(|c| match c {
                ClientGateCommand::SendFrame { frame, .. } if frame.type0 == 34 => {
                    Some((frame.type1, frame.payload.to_vec()))
                }
                _ => None,
            })
            .collect()
    }

    fn open(sim: &mut CMainThread) {
        let mut body = fixed::<31>("1234");
        body[13] = 2;
        body[14..17].copy_from_slice(b"nyx");
        let got = send(sim, 1, &body);
        assert_eq!(
            got.iter().map(|g| (g.0, g.1.len())).collect::<Vec<_>>(),
            [(2, 21), (4, 21)],
            "the bank opens at once, as in native"
        );
        assert_eq!(got[1].1[18], 1, "one pack of 20 places");
    }

    #[test]
    fn password_change_uses_the_44_byte_packet() {
        let mut sim = world();
        assert_eq!(send(&mut sim, 24, &[0]), [(25, vec![1])], "must pay");
        open(&mut sim);
        assert_eq!(send(&mut sim, 24, &[0]), [(25, vec![2])], "has a bank");
        let mut body = [0u8; 44];
        body[..4].copy_from_slice(b"1234");
        body[13..18].copy_from_slice(b"abcde");
        body[26] = 5;
        body[27..30].copy_from_slice(b"cat");
        assert_eq!(send(&mut sim, 5, &body), [(6, vec![0])]);
        assert_eq!(send(&mut sim, 5, &body), [(6, vec![ERR_PASSWORD])]);
        assert_eq!(send(&mut sim, 20, &[0]), [(21, vec![0, 5])]);
        let got = send(&mut sim, 22, &fixed::<17>("cat"));
        assert_eq!(&got[0].1[..6], b"\0abcde");
        let got = send(&mut sim, 22, &fixed::<17>("dog"));
        assert_eq!(got[0].1[0], ERR_HINT_ANSWER);
    }

    #[test]
    fn two_potions_open_the_extended_bank_and_it_is_kept() {
        let mut sim = world();
        let mut out = Vec::new();
        let mut drink = |sim: &mut CMainThread| {
            sim.pc_PotionUseTrunkExtend(0, &mut out);
            match out.pop() {
                Some(ClientGateCommand::SendFrame { frame, .. }) => frame.payload.to_vec(),
                other => panic!("{other:?}"),
            }
        };
        assert_eq!(drink(&mut sim), [ERR_NO_TRUNK, 0, 0]);
        open(&mut sim);
        // The native server divides both numbers by 20.
        assert_eq!(drink(&mut sim), [0, 1, 4]);
        assert_eq!(drink(&mut sim), [0, 2, 0]);
        assert_eq!(drink(&mut sim), [ERR_FULL_SIZE, 2, 0]);

        // Bag -> extended bank (place 5) -> kept over a relog -> main bank.
        let go = |from: u8, to: u8, serial: u16, at: u8| {
            let s = serial.to_le_bytes();
            [from, to, s[0], s[1], at]
        };
        let got = send(&mut sim, 14, &go(STORAGE_POS_INVEN, STORAGE_POS_EXT_TRUNK, 10, 5));
        assert_eq!(got[0].1[1], 0, "{got:?}");
        assert_eq!(sim.players[0].m_Trunk.m_byExtItemSlotRace[0], sim.players[0].race_index());
        let rec = sim.players[0].to_character_record(1, "a").trunk.unwrap();
        assert_eq!((rec.ext_slot_num, rec.items[0].0.slot_index), (40, 100));
        sim.players[0].apply_persisted_trunk(&rec);
        sim.players[0].m_Trunk.m_bTrunkOpen = true;
        sim.SendMsg_TrunkDownloadResult(0, 0, &mut out);
        let Some(ClientGateCommand::SendFrame { frame, .. }) = out.pop() else { panic!() };
        let list = _trunk_download_result_zocl::decode(&frame.payload).unwrap();
        assert_eq!((list.byPackNum, list.byExtPackNum, list.List.len()), (5, 2, 0));
        assert_eq!((list.ExtList[0].byClientIndex, list.ExtList[0].dwDurPoint), (105, 30));
        let serial = list.ExtList[0].wSerial;
        let got = send(&mut sim, 14, &go(STORAGE_POS_EXT_TRUNK, STORAGE_POS_TRUNK, serial, 7));
        assert_eq!(got[0].1[1], 0, "{got:?}");
        assert!(sim.players[0].m_Trunk.m_dbTrunk.contains_serial(serial));
    }

    #[test]
    fn extend_reply_carries_the_money_left() {
        let mut sim = world();
        open(&mut sim);
        let got = send(&mut sim, 7, &[0]);
        let mut want = vec![0, 2];
        want.extend_from_slice(&400_000u32.to_le_bytes());
        want.extend_from_slice(&500_000u32.to_le_bytes());
        assert_eq!(got, [(8, want)]);
        assert_eq!(send(&mut sim, 7, &[0])[0].1[0], ERR_MONEY);
    }

    #[test]
    fn items_go_in_merge_split_swap_and_come_out() {
        let mut sim = world();
        open(&mut sim);
        let code = |got: Vec<(u8, Vec<u8>)>| (got[0].0, got[0].1[1]);
        // Bag stack 10 to bank place 7, then place 3.
        assert_eq!(code(send(&mut sim, 14, &[0, 5, 10, 0, 7])), (17, 0));
        assert_eq!(code(send(&mut sim, 14, &[0, 5, 11, 0, 20])), (17, ERR_NO_ROOM));
        send(&mut sim, 9, &[10, 0, 0, 0, 3, 5]);
        assert_eq!(sim.players[0].m_Trunk.m_dbTrunk.m_pStorageList[0].m_byClientIndex, 3);
        // Merge 5 from the bank back to the bag stack, refused before this fix.
        assert_eq!(code(send(&mut sim, 16, &[5, 0, 10, 0, 11, 0, 5, 0])), (17, 0));
        assert_eq!(sim.players[0].m_dbInven.m_pStorageList[1].m_dwDur, 25);
        // Swap, bank first.
        assert_eq!(code(send(&mut sim, 15, &[5, 0, 10, 0, 11, 0])), (17, 0));
        let p = &sim.players[0];
        assert_eq!(p.m_Trunk.m_dbTrunk.m_pStorageList[0].m_wSerial, 11);
        assert_eq!(p.m_Trunk.m_dbTrunk.m_pStorageList[0].m_byClientIndex, 3);
        assert_eq!(p.m_dbInven.m_pStorageList[1].m_wSerial, 10);
        // A second stack in the bank, then a split between the two with the 7B packet.
        assert_eq!(code(send(&mut sim, 14, &[0, 5, 10, 0, 1])), (17, 0));
        let got = send(&mut sim, 12, &[10, 0, 11, 0, 4, 0, 5]);
        assert_eq!(got, [(13, vec![0, 10, 0, 21, 0, 11, 0, 29, 0])]);
        let got = send(&mut sim, 12, &[10, 0, 10, 0, 4, 0, 5]);
        assert_eq!(got[0].1[0] as i8, -6, "a stack cannot feed itself");
        // Out again, to the bag place the player chose.
        assert_eq!(code(send(&mut sim, 14, &[5, 0, 11, 0, 9])), (17, 0));
        let item = &sim.players[0].m_dbInven.m_pStorageList[0];
        assert_eq!((item.m_wSerial, item.m_byClientIndex, item.m_dwDur), (11, 9, 29));
    }

    #[test]
    fn bank_needs_its_npc_and_the_race_that_stored_the_item() {
        let mut sim = world();
        open(&mut sim);
        send(&mut sim, 14, &[0, 5, 10, 0, 0]);
        sim.players[0].m_byRaceCode = 2;
        assert_eq!(send(&mut sim, 14, &[5, 0, 10, 0, 0])[0].1[1], ERR_RACE);
        sim.players[0].m_byRaceCode = 0;
        sim.players[0].m_fCurPos = [101.0, 0.0, 0.0];
        assert_eq!(send(&mut sim, 14, &[5, 0, 10, 0, 0])[0].1[1], ERR_FAR_FROM_NPC);
        assert_eq!(send(&mut sim, 3, &fixed::<13>("1234"))[0].1[0], ERR_FAR_FROM_NPC);
    }

    #[test]
    fn money_limits_match_native() {
        let mut sim = world();
        open(&mut sim);
        let mut body = |case: u8, dalant: u32| {
            let mut b = vec![case];
            b.extend_from_slice(&dalant.to_le_bytes());
            b.extend_from_slice(&[0; 4]);
            send(&mut sim, 18, &b)[0].1[0]
        };
        assert_eq!(body(0, 900_000), 0);
        assert_eq!(body(0, 1), ERR_MONEY);
        assert_eq!(body(1, 900_001), ERR_MONEY);
        assert_eq!(body(1, 900_000), 0);
        sim.players[0].m_Trunk.m_dTrunkDalant = MAX_TRUNK_DALANT;
        let mut body = |case: u8| {
            let mut b = vec![case];
            b.extend_from_slice(&1u32.to_le_bytes());
            b.extend_from_slice(&[0; 4]);
            send(&mut sim, 18, &b)[0].1[0]
        };
        assert_eq!(body(0), ERR_TRUNK_LIMIT);
        assert_eq!(body(1), 0);
    }

    /// Taking an item out costs its storage price plus the 10% tax; putting it in is free.
    #[test]
    fn live_rf_bin_withdraw_fee_if_present() {
        let Some(tables) = crate::test_support::live_tables() else {
            return;
        };
        let (index, price) = (0..200u16)
            .filter_map(|i| Some((i, tables.get_item_proto(13, i)?.storage_price)))
            .find(|&(i, price)| price > 0 && tables.IsTrunkIOAble(13, i))
            .unwrap();
        let mut sim = world();
        sim.data_tables = Some(tables);
        open(&mut sim);
        sim.players[0].m_dbInven.m_pStorageList[0].m_wItemIndex = index;
        let before = sim.players[0].m_dwDalant;
        assert_eq!(send(&mut sim, 14, &[0, 5, 10, 0, 0])[0].1[1], 0);
        assert_eq!(sim.players[0].m_dwDalant, before);
        assert_eq!(send(&mut sim, 14, &[5, 0, 10, 0, 0])[0].1[1], 0);
        assert_eq!(sim.players[0].m_dwDalant, before - price * 30 * 11 / 10);
    }
}
