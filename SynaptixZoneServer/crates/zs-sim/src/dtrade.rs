//! Direct trade between two players (`CPlayer::pc_DTrade*`, `.exe.c:113955-114945`, Major `18`).
//!
//! Native rules kept here: any refused step closes the window on both sides with `[18, 26]`,
//! both sides must lock before OK, the OK carries the key handed out in `[18, 6]`, and the
//! receiver needs real free bag places for everything offered.
//!
//! Deviation: an offered item is also marked `m_bLock`, so it cannot be dropped, sold or mailed
//! while the window is open. The original only looks the item up again at OK.

#![allow(non_snake_case, non_camel_case_types)]

use zs_data::m4_tables::IsOverLapItem;
use zs_protocol::economy_social_wire::{
    CalcCodeKey, _d_trade_accomplish_inform_zocl, _d_trade_add_inform_zocl,
    _d_trade_add_request_clzo, _d_trade_answer_request_clzo, _d_trade_ask_inform_zocl,
    _d_trade_ask_request_clzo, _d_trade_ask_result_zocl, _d_trade_bet_inform_zocl,
    _d_trade_bet_request_clzo, _d_trade_code_zocl, _d_trade_del_inform_zocl,
    _d_trade_del_request_clzo, _d_trade_ok_request_clzo, _d_trade_start_inform_zocl,
    MAX_DTRADE_SLOTS,
};
use zs_protocol::frame::RfFrame;
use zs_protocol::_CLID;

use crate::inventory::{
    INVALID_ITEM_SERIAL, STORAGE_POS_FORCE, STORAGE_POS_INVEN, _STORAGE_LIST,
    _STORAGE_LIST_db_con,
};
use crate::store_and_trunk::{MAX_DALANT, MAX_GOLD};
use crate::{CMainThread, CPlayer, ClientGateCommand};

/// `GetSqrt(...) > 100.0` (`.exe.c:114003`).
const MAX_DTRADE_DIST: f32 = 100.0;
/// Unit keys cannot be traded (`.exe.c:114283`).
const TABLE_UNIT_KEY: u8 = 19;

const MINOR_ANSWER_RESULT: u8 = 5;
const MINOR_CANCLE_RESULT: u8 = 8;
const MINOR_CANCLE_INFORM: u8 = 9;
const MINOR_LOCK_RESULT: u8 = 11;
const MINOR_LOCK_INFORM: u8 = 12;
const MINOR_ADD_RESULT: u8 = 14;
const MINOR_DEL_RESULT: u8 = 17;
const MINOR_BET_RESULT: u8 = 20;
const MINOR_OK_RESULT: u8 = 23;
const MINOR_OK_INFORM: u8 = 24;
const MINOR_CLOSE_INFORM: u8 = 26;

/// Native: `_DTRADE_ITEM`.
#[derive(Debug, Clone, Copy, Default)]
pub struct DTradeStagedItem {
    pub m_bLoad: bool,
    pub m_byStorageCode: u8,
    pub m_wItemSerial: u16,
    pub m_byAmount: u8,
}

/// Native: `_DTRADE_PARAM` (`CPlayer::m_pmTrd`).
#[derive(Debug, Clone, Default)]
pub struct CDTradeState {
    pub m_bTrading: bool,
    /// Set by the ask already, before the window opens (`wDTradeDstIndex`).
    pub m_PeerSlot: Option<u16>,
    pub m_dwPeerSerial: u32,
    pub m_bLocked: bool,
    pub m_bOk: bool,
    pub m_dwBetDalant: u32,
    pub m_dwBetGold: u32,
    /// Free bag places, counting the places the offered items leave.
    pub m_byEmptyInvenNum: u8,
    pub m_dwKey: [u32; 4],
    pub m_Staged: [DTradeStagedItem; MAX_DTRADE_SLOTS],
}

impl CPlayer {
    /// The original accepts every storage below 8; worn items and the bank are refused here.
    fn dtrade_storage(&self, code: u8) -> Option<&_STORAGE_LIST> {
        match code {
            STORAGE_POS_INVEN => Some(&self.m_dbInven),
            STORAGE_POS_FORCE => Some(&self.m_dbForce),
            _ => None,
        }
    }

    fn dtrade_item(&self, code: u8, serial: u16) -> Option<&_STORAGE_LIST_db_con> {
        self.dtrade_storage(code)?.GetPtrFromSerial(serial)
    }

    fn dtrade_set_lock(&mut self, entry: DTradeStagedItem, lock: bool) {
        let list = match entry.m_byStorageCode {
            STORAGE_POS_INVEN => &mut self.m_dbInven,
            STORAGE_POS_FORCE => &mut self.m_dbForce,
            _ => return,
        };
        if let Some(item) = list.GetPtrFromSerialMut(entry.m_wItemSerial) {
            item.m_bLock = lock;
        }
    }

    /// Native: `_DTRADE_PARAM::Init`.
    fn dtrade_init(&mut self) {
        for entry in self.m_DTrade.m_Staged {
            if entry.m_bLoad {
                self.dtrade_set_lock(entry, false);
            }
        }
        self.m_DTrade = CDTradeState::default();
    }

    fn dtrade_start(&mut self, peer: u16, peer_serial: u32, source_key: [u32; 4]) {
        self.dtrade_init();
        self.m_DTrade.m_bTrading = true;
        self.m_DTrade.m_PeerSlot = Some(peer);
        self.m_DTrade.m_dwPeerSerial = peer_serial;
        self.m_DTrade.m_byEmptyInvenNum = self.dtrade_empty_num();
        self.m_DTrade.m_dwKey = CalcCodeKey(source_key);
    }

    fn dtrade_empty_num(&self) -> u8 {
        let n = self.m_dbInven.GetNumEmptyCon(self.active_inven_capacity());
        u8::try_from(n).unwrap_or(u8::MAX)
    }

    fn dtrade_is_alive(&self) -> bool {
        self.m_bLoad && self.m_bLive && self.m_bMapIn
    }

    /// Does offering `amount` of `item` empty its bag place?
    fn dtrade_frees_place(entry: DTradeStagedItem, item: &_STORAGE_LIST_db_con) -> bool {
        entry.m_byStorageCode == STORAGE_POS_INVEN
            && (!IsOverLapItem(item.m_byTableCode) || item.m_dwDur == u64::from(entry.m_byAmount))
    }

    /// Takes the offered items out of the storages, in window order.
    fn dtrade_take_offered(&mut self) -> Vec<_STORAGE_LIST_db_con> {
        let mut taken = Vec::new();
        for entry in self.m_DTrade.m_Staged {
            if !entry.m_bLoad {
                continue;
            }
            let Some(mut item) = self
                .dtrade_item(entry.m_byStorageCode, entry.m_wItemSerial)
                .cloned()
            else {
                continue;
            };
            let amount = u64::from(entry.m_byAmount);
            if IsOverLapItem(item.m_byTableCode) && item.m_dwDur > amount {
                self.Emb_AlterDurPoint(
                    entry.m_byStorageCode,
                    item.m_byStorageIndex,
                    -i64::from(entry.m_byAmount),
                );
                self.dtrade_set_lock(entry, false);
                item.m_dwDur = amount;
            } else {
                self.Emb_DelStorage(entry.m_byStorageCode, item.m_byStorageIndex);
            }
            item.m_bLock = false;
            item.m_wSerial = INVALID_ITEM_SERIAL;
            taken.push(item);
        }
        taken
    }
}

/// `CanAddMoneyForMaxLim*`: only a side that gains is checked (`.exe.c:114571`).
fn fits_after_trade(have: u32, gives: u32, gets: u32, max: u32) -> bool {
    gets <= gives || u64::from(have) + u64::from(gets - gives) <= u64::from(max)
}

fn money_after_trade(have: u32, gives: u32, gets: u32) -> u32 {
    have.saturating_sub(gives).saturating_add(gets)
}

impl CMainThread {
    fn dtrade_send(out: &mut Vec<ClientGateCommand>, slot: u16, frame: RfFrame) {
        out.push(ClientGateCommand::SendFrame { slot, frame });
    }

    fn dtrade_code(out: &mut Vec<ClientGateCommand>, slot: u16, minor: u8, code: u8) {
        Self::dtrade_send(out, slot, _d_trade_code_zocl { byCode: code }.encode(minor));
    }

    fn dtrade_user(&self, slot: u16) -> Option<usize> {
        let idx = usize::from(slot);
        self.players
            .get(idx)
            .filter(|p| p.dtrade_is_alive())
            .map(|_| idx)
    }

    /// Maps of type 1 do not allow trading (`m_pMapSet->m_nMapType == 1`).
    fn dtrade_map_forbidden(&self, idx: usize) -> bool {
        self.maps
            .get(usize::from(self.players[idx].m_wMapIndex))
            .is_some_and(|m| m.m_pMapSet.m_nMapType == 1)
    }

    fn dtrade_same_place(&self, a: usize, b: usize) -> bool {
        let (a, b) = (&self.players[a], &self.players[b]);
        b.dtrade_is_alive()
            && a.race_index() == b.race_index()
            && a.m_wMapIndex == b.m_wMapIndex
    }

    fn dtrade_distance(&self, a: usize, b: usize) -> f32 {
        self.players[a]
            .m_fCurPos
            .iter()
            .zip(self.players[b].m_fCurPos)
            .map(|(p, q)| (p - q) * (p - q))
            .sum::<f32>()
            .sqrt()
    }

    /// Closes the window of `slot` and, when known, of the other side (`[18, 26]`).
    fn dtrade_close(&mut self, slot: u16, peer: Option<u16>, out: &mut Vec<ClientGateCommand>) {
        for s in std::iter::once(slot).chain(peer) {
            if let Some(p) = self.players.get_mut(usize::from(s)) {
                p.dtrade_init();
                Self::dtrade_code(out, s, MINOR_CLOSE_INFORM, 0);
            }
        }
    }

    /// Native: `DTradeEqualPerson` (`.exe.c:114951`).
    fn dtrade_equal_person(
        &mut self,
        idx: usize,
        out: &mut Vec<ClientGateCommand>,
    ) -> Option<(u16, usize)> {
        let me = &self.players[idx];
        if !me.dtrade_is_alive() || !me.m_DTrade.m_bTrading {
            return None;
        }
        let my_serial = me.m_dwAvatorSerial;
        let peer_serial = me.m_DTrade.m_dwPeerSerial;
        let peer = me.m_DTrade.m_PeerSlot?;
        let b = usize::from(peer);
        let dst = self.players.get(b)?;
        if !dst.m_bLive || !dst.m_DTrade.m_bTrading {
            return None;
        }
        let equal = dst.m_dwAvatorSerial == peer_serial
            && dst.m_DTrade.m_PeerSlot.map(usize::from) == Some(idx)
            && dst.m_DTrade.m_dwPeerSerial == my_serial
            && self.dtrade_same_place(idx, b);
        if equal {
            return Some((peer, b));
        }
        self.dtrade_close(peer, None, out);
        None
    }

    /// 23 for the own play time, 24 for that of the other player (`.c:113973`).
    fn check_dtrade_time(&self, a: usize, b: usize) -> Result<(), u8> {
        for (i, code) in [(a, 23), (b, 24)] {
            if self.played_too_long(i as u16) {
                return Err(code);
            }
        }
        Ok(())
    }

    fn check_dtrade_ask(&self, a: usize, b: usize) -> Result<(), u8> {
        self.check_dtrade_time(a, b)?;
        if a == b || !self.dtrade_same_place(a, b) {
            return Err(3);
        }
        if self.players[a].m_DTrade.m_bTrading || self.players[b].m_DTrade.m_bTrading {
            return Err(1);
        }
        if self.dtrade_map_forbidden(a) || self.users[a].m_byUserDgr != self.users[b].m_byUserDgr {
            return Err(3);
        }
        if self.dtrade_distance(a, b) > MAX_DTRADE_DIST {
            return Err(2);
        }
        Ok(())
    }

    /// `[18, 1]` -> `[18, 3]` to the other player, `[18, 2]` back (`.exe.c:113955`).
    pub fn pc_DTradeAskRequest(
        &mut self,
        slot: u16,
        req: &_d_trade_ask_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(a) = self.dtrade_user(slot) else {
            return;
        };
        let b = usize::from(req.wDstIndex);
        if b >= self.players.len() {
            return;
        }
        // `.c:198356`
        if self.players[a].m_EP.have(crate::effect_param::have::STATE_44) > 0.0 {
            return Self::send_to(gate_out, slot, crate::party::jade_refuses(3));
        }
        let result = self.check_dtrade_ask(a, b);
        if result.is_ok() {
            let peer_serial = self.players[b].m_dwAvatorSerial;
            let me = &mut self.players[a];
            me.m_DTrade.m_PeerSlot = Some(req.wDstIndex);
            me.m_DTrade.m_dwPeerSerial = peer_serial;
            let idAsker = _CLID {
                wIndex: slot,
                dwSerial: me.m_dwAvatorSerial,
            };
            Self::dtrade_send(
                gate_out,
                req.wDstIndex,
                _d_trade_ask_inform_zocl { idAsker }.encode(),
            );
        }
        let byErrCode = result.err().unwrap_or(0);
        Self::dtrade_send(gate_out, slot, _d_trade_ask_result_zocl { byErrCode }.encode());
    }

    fn check_dtrade_answer(&self, me: usize, req: &_d_trade_answer_request_clzo) -> Result<(), u8> {
        let asker = usize::from(req.idAsker.wIndex);
        self.check_dtrade_time(me, asker)?;
        let other = &self.players[asker];
        if other.m_dwAvatorSerial != req.idAsker.dwSerial {
            return Err(1);
        }
        if other.m_DTrade.m_PeerSlot.map(usize::from) != Some(me)
            || other.m_DTrade.m_dwPeerSerial != self.players[me].m_dwAvatorSerial
        {
            return Err(4);
        }
        if self.players[me].m_DTrade.m_bTrading || other.m_DTrade.m_bTrading {
            return Err(2);
        }
        if !self.dtrade_same_place(me, asker) {
            return Err(3);
        }
        if self.dtrade_map_forbidden(me)
            || self.users[me].m_byUserDgr != self.users[asker].m_byUserDgr
        {
            return Err(6);
        }
        if self.dtrade_distance(me, asker) > MAX_DTRADE_DIST {
            return Err(5);
        }
        Ok(())
    }

    /// `[18, 4]` -> `[18, 6]` to both, or `[18, 5]` with the reason (`.exe.c:114027`).
    pub fn pc_DTradeAnswerRequest(
        &mut self,
        slot: u16,
        req: &_d_trade_answer_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(me) = self.dtrade_user(slot) else {
            return;
        };
        let asker_slot = req.idAsker.wIndex;
        let asker = usize::from(asker_slot);
        if asker >= self.players.len() {
            return;
        }
        if let Err(code) = self.check_dtrade_answer(me, req) {
            Self::dtrade_code(gate_out, slot, MINOR_ANSWER_RESULT, code);
            return;
        }
        let my_serial = self.players[me].m_dwAvatorSerial;
        let asker_serial = self.players[asker].m_dwAvatorSerial;
        let my_key: [u32; 4] = std::array::from_fn(|_| self.m_CombatRng.next_u32());
        let asker_key: [u32; 4] = std::array::from_fn(|_| self.m_CombatRng.next_u32());
        self.players[me].dtrade_start(asker_slot, asker_serial, my_key);
        self.players[asker].dtrade_start(slot, my_serial, asker_key);
        for (to, dwKey) in [(slot, my_key), (asker_slot, asker_key)] {
            let frame = _d_trade_start_inform_zocl {
                idAsker: req.idAsker,
                byAskerEmptyNum: self.players[asker].m_DTrade.m_byEmptyInvenNum,
                idAnswer: _CLID {
                    wIndex: slot,
                    dwSerial: my_serial,
                },
                byAnswerEmptyNum: self.players[me].m_DTrade.m_byEmptyInvenNum,
                dwKey,
            }
            .encode();
            Self::dtrade_send(gate_out, to, frame);
        }
    }

    /// `[18, 7]` -> `[18, 8]` / `[18, 9]` (`.exe.c:114141`). Also used at logout.
    pub fn pc_DTradeCancleRequest(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let idx = usize::from(slot);
        if !self
            .players
            .get(idx)
            .is_some_and(|p| p.m_DTrade.m_bTrading)
        {
            return;
        }
        if let Some((peer, b)) = self.dtrade_equal_person(idx, gate_out) {
            self.players[idx].dtrade_init();
            self.players[b].dtrade_init();
            Self::dtrade_code(gate_out, slot, MINOR_CANCLE_RESULT, 0);
            Self::dtrade_code(gate_out, peer, MINOR_CANCLE_INFORM, 0);
        } else {
            self.dtrade_close(slot, None, gate_out);
        }
    }

    /// `[18, 10]` -> `[18, 12]` / `[18, 11]` (`.exe.c:114177`).
    pub fn pc_DTradeLockRequest(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let Some(idx) = self.dtrade_user(slot) else {
            return;
        };
        let peer = self.dtrade_equal_person(idx, gate_out).map(|(p, _)| p);
        match peer {
            Some(peer)
                if !self.players[idx].m_DTrade.m_bLocked && !self.dtrade_map_forbidden(idx) =>
            {
                self.players[idx].m_DTrade.m_bLocked = true;
                Self::dtrade_code(gate_out, peer, MINOR_LOCK_INFORM, 0);
                Self::dtrade_code(gate_out, slot, MINOR_LOCK_RESULT, 0);
            }
            _ => self.dtrade_close(slot, peer, gate_out),
        }
    }

    fn check_dtrade_add(&self, idx: usize, req: &_d_trade_add_request_clzo) -> Result<u16, u8> {
        if self.dtrade_map_forbidden(idx) {
            return Err(6);
        }
        let player = &self.players[idx];
        if player.m_DTrade.m_bLocked {
            return Err(2);
        }
        let place = player
            .m_DTrade
            .m_Staged
            .get(usize::from(req.bySlotIndex))
            .ok_or(3u8)?;
        if place.m_bLoad {
            return Err(4);
        }
        let serial = u16::try_from(req.dwSerial).map_err(|_| 5u8)?;
        let item = player.dtrade_item(req.byStorageCode, serial).ok_or(5u8)?;
        if item.m_bLock {
            return Err(9);
        }
        if item.m_byTableCode == TABLE_UNIT_KEY {
            return Err(7);
        }
        let exchangeable = self
            .data_tables
            .as_ref()
            .is_none_or(|t| t.IsExchangeItem(item.m_byTableCode, item.m_wItemIndex));
        if !exchangeable {
            return Err(10);
        }
        if IsOverLapItem(item.m_byTableCode)
            && (req.byAmount == 0 || u64::from(req.byAmount) > item.m_dwDur)
        {
            return Err(6);
        }
        Ok(serial)
    }

    /// `[18, 13]` -> `[18, 15]` / `[18, 14]` (`.exe.c:114227`).
    pub fn pc_DTradeAddRequest(
        &mut self,
        slot: u16,
        req: &_d_trade_add_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(idx) = self.dtrade_user(slot) else {
            return;
        };
        let peer = self.dtrade_equal_person(idx, gate_out).map(|(p, _)| p);
        let (Some(peer), Ok(serial)) = (peer, self.check_dtrade_add(idx, req)) else {
            self.dtrade_close(slot, peer, gate_out);
            return;
        };
        let entry = DTradeStagedItem {
            m_bLoad: true,
            m_byStorageCode: req.byStorageCode,
            m_wItemSerial: serial,
            m_byAmount: req.byAmount,
        };
        let player = &mut self.players[idx];
        let Some(item) = player.dtrade_item(req.byStorageCode, serial).cloned() else {
            return;
        };
        if CPlayer::dtrade_frees_place(entry, &item) {
            player.m_DTrade.m_byEmptyInvenNum = player.m_DTrade.m_byEmptyInvenNum.saturating_add(1);
        }
        player.m_DTrade.m_Staged[usize::from(req.bySlotIndex)] = entry;
        player.dtrade_set_lock(entry, true);
        let inform = _d_trade_add_inform_zocl {
            bySlotIndex: req.bySlotIndex,
            byTableCode: item.m_byTableCode,
            wItemIndex: item.m_wItemIndex,
            dwDurPoint: item.m_dwDur,
            dwUdtInfo: item.m_dwLv,
            byAmount: req.byAmount,
            byEmptyInvenNum: player.m_DTrade.m_byEmptyInvenNum,
            byCsMethod: item.m_byCsMethod,
            dwT: item.m_dwT,
        };
        Self::dtrade_send(gate_out, peer, inform.encode());
        Self::dtrade_code(gate_out, slot, MINOR_ADD_RESULT, 0);
    }

    /// `[18, 16]` -> `[18, 18]` / `[18, 17]` (`.exe.c:114354`).
    pub fn pc_DTradeDelRequest(
        &mut self,
        slot: u16,
        req: &_d_trade_del_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(idx) = self.dtrade_user(slot) else {
            return;
        };
        let peer = self.dtrade_equal_person(idx, gate_out).map(|(p, _)| p);
        let allowed = !self.dtrade_map_forbidden(idx) && !self.players[idx].m_DTrade.m_bLocked;
        let place = usize::from(req.bySlotIndex);
        let entry = self.players[idx]
            .m_DTrade
            .m_Staged
            .get(place)
            .copied()
            .filter(|e| e.m_bLoad && allowed);
        let (Some(peer), Some(entry)) = (peer, entry) else {
            self.dtrade_close(slot, peer, gate_out);
            return;
        };
        let player = &mut self.players[idx];
        let frees = player
            .dtrade_item(entry.m_byStorageCode, entry.m_wItemSerial)
            .is_some_and(|item| CPlayer::dtrade_frees_place(entry, item));
        if frees {
            player.m_DTrade.m_byEmptyInvenNum = player.m_DTrade.m_byEmptyInvenNum.saturating_sub(1);
        }
        player.dtrade_set_lock(entry, false);
        player.m_DTrade.m_Staged[place] = DTradeStagedItem::default();
        let inform = _d_trade_del_inform_zocl {
            bySlotIndex: req.bySlotIndex,
            byEmptyInvenNum: player.m_DTrade.m_byEmptyInvenNum,
        };
        Self::dtrade_send(gate_out, peer, inform.encode());
        Self::dtrade_code(gate_out, slot, MINOR_DEL_RESULT, 0);
    }

    /// `[18, 19]` -> `[18, 21]` / `[18, 20]` (`.exe.c:114432`).
    pub fn pc_DTradeBetRequest(
        &mut self,
        slot: u16,
        req: &_d_trade_bet_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(idx) = self.dtrade_user(slot) else {
            return;
        };
        if req.byMoneyUnit > 1 {
            return;
        }
        let peer = self.dtrade_equal_person(idx, gate_out).map(|(p, _)| p);
        let player = &self.players[idx];
        let have = if req.byMoneyUnit == 0 {
            player.m_dwDalant
        } else {
            player.m_dwGold
        };
        let allowed = !player.m_DTrade.m_bLocked
            && !self.dtrade_map_forbidden(idx)
            && req.dwBetAmount <= have;
        let Some(peer) = peer.filter(|_| allowed) else {
            self.dtrade_close(slot, peer, gate_out);
            return;
        };
        let trade = &mut self.players[idx].m_DTrade;
        if req.byMoneyUnit == 0 {
            trade.m_dwBetDalant = req.dwBetAmount;
        } else {
            trade.m_dwBetGold = req.dwBetAmount;
        }
        let inform = _d_trade_bet_inform_zocl {
            byMoneyUnit: req.byMoneyUnit,
            dwBetAmount: req.dwBetAmount,
        };
        Self::dtrade_send(gate_out, peer, inform.encode());
        Self::dtrade_code(gate_out, slot, MINOR_BET_RESULT, 0);
    }

    /// Everything the original checks before it moves anything (`.exe.c:114515-114660`).
    fn check_dtrade_ok(&self, a: usize, b: usize, key: [u32; 4]) -> Result<(), u8> {
        if self.played_too_long(a as u16) {
            return Err(23);
        }
        let (me, other) = (&self.players[a], &self.players[b]);
        if self.dtrade_map_forbidden(a) {
            return Err(6);
        }
        if !me.m_DTrade.m_bLocked || !other.m_DTrade.m_bLocked {
            return Err(2);
        }
        if me.m_DTrade.m_bOk {
            return Err(3);
        }
        if me.m_DTrade.m_dwKey != key {
            return Err(13);
        }
        let offered = |p: &CPlayer| p.m_DTrade.m_Staged.iter().filter(|e| e.m_bLoad).count();
        if offered(me) > usize::from(other.m_DTrade.m_byEmptyInvenNum) {
            return Err(100);
        }
        for p in [me, other] {
            let t = &p.m_DTrade;
            if t.m_dwBetDalant > p.m_dwDalant
                || t.m_dwBetGold > p.m_dwGold
                || t.m_dwBetDalant > MAX_DALANT
                || t.m_dwBetGold > MAX_GOLD
            {
                return Err(5);
            }
        }
        if !other.m_DTrade.m_bOk {
            return Ok(());
        }
        for (p, q) in [(me, other), (other, me)] {
            let (t, u) = (&p.m_DTrade, &q.m_DTrade);
            if !fits_after_trade(p.m_dwDalant, t.m_dwBetDalant, u.m_dwBetDalant, MAX_DALANT)
                || !fits_after_trade(p.m_dwGold, t.m_dwBetGold, u.m_dwBetGold, MAX_GOLD)
            {
                return Err(6);
            }
            for e in t.m_Staged.iter().filter(|e| e.m_bLoad) {
                let item = p
                    .dtrade_item(e.m_byStorageCode, e.m_wItemSerial)
                    .ok_or(4u8)?;
                let short = IsOverLapItem(item.m_byTableCode) && item.m_dwDur < u64::from(e.m_byAmount);
                if !item.m_bLock || short {
                    return Err(9);
                }
            }
            // Real free places, before the own items leave (`.exe.c:114672`).
            if offered(p) > usize::from(q.dtrade_empty_num()) {
                return Err(100);
            }
        }
        Ok(())
    }

    /// `[18, 22]` -> `[18, 23]` / `[18, 24]`, and `[18, 25]` to both once both agreed
    /// (`.exe.c:114494`).
    pub fn pc_DTradeOKRequest(
        &mut self,
        slot: u16,
        req: &_d_trade_ok_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(a) = self.dtrade_user(slot) else {
            return;
        };
        let peer = self.dtrade_equal_person(a, gate_out);
        let Some((peer, b)) = peer.filter(|&(_, b)| self.check_dtrade_ok(a, b, req.dwKey).is_ok())
        else {
            self.dtrade_close(slot, peer.map(|(p, _)| p), gate_out);
            return;
        };
        Self::dtrade_code(gate_out, slot, MINOR_OK_RESULT, 0);
        Self::dtrade_code(gate_out, peer, MINOR_OK_INFORM, 0);
        self.players[a].m_DTrade.m_bOk = true;
        if !self.players[b].m_DTrade.m_bOk {
            return;
        }

        // Everything was checked above, so from here nothing can fail.
        let bets = [a, b].map(|i| {
            let t = &self.players[i].m_DTrade;
            (t.m_dwBetDalant, t.m_dwBetGold)
        });
        let from_a = self.players[a].dtrade_take_offered();
        let from_b = self.players[b].dtrade_take_offered();
        let sides = [
            (a, slot, bets[0], bets[1], from_b),
            (b, peer, bets[1], bets[0], from_a),
        ];
        // The difference shrinks with the play time of the one who agreed last (`.c:114839`).
        let time = self.play_time_rate(slot);
        let shrunk = |have: u32, gives: u32, gets: u32| {
            let change = (f64::from(gets) - f64::from(gives)) * time;
            money_after_trade(have, (-change).max(0.0) as u32, change.max(0.0) as u32)
        };
        for (i, to, gives, gets, items) in sides {
            let p = &mut self.players[i];
            let mut wStartSerial = INVALID_ITEM_SERIAL;
            for item in items {
                let Some(place) = p.Emb_AddInven(item) else {
                    continue;
                };
                if wStartSerial == INVALID_ITEM_SERIAL {
                    wStartSerial = p.m_dbInven.m_pStorageList[usize::from(place)].m_wSerial;
                }
            }
            p.m_dwDalant = shrunk(p.m_dwDalant, gives.0, gets.0);
            p.m_dwGold = shrunk(p.m_dwGold, gives.1, gets.1);
            p.m_DTrade = CDTradeState::default();
            let frame = _d_trade_accomplish_inform_zocl {
                dwDalant: p.m_dwDalant,
                dwGold: p.m_dwGold,
                wStartSerial,
                bSucc: true,
            }
            .encode();
            Self::dtrade_send(gate_out, to, frame);
        }
    }
}

#[cfg(test)]
pub(crate) mod tests {
    use super::*;
    use crate::SimConfig;

    fn world() -> CMainThread {
        let mut sim = CMainThread::new(SimConfig::default(), Vec::new());
        for (slot, serial, dalant) in [(0usize, 100u32, 50_000u32), (1, 101, 10_000)] {
            let p = &mut sim.players[slot];
            p.m_bLoad = true;
            p.m_bLive = true;
            p.m_bMapIn = true;
            p.m_dwAvatorSerial = serial;
            p.m_byRaceCode = 0;
            p.m_dwDalant = dalant;
        }
        for (place, table, index, dur, serial) in [(0usize, 6u8, 55u16, 1u64, 77u16), (1, 13, 3, 40, 78)] {
            sim.players[0].m_dbInven.m_pStorageList[place] = _STORAGE_LIST_db_con {
                m_bLoad: true,
                m_byStorageIndex: place as u8,
                m_byTableCode: table,
                m_wItemIndex: index,
                m_dwDur: dur,
                m_dwLv: 0x1111_FFFF,
                m_wSerial: serial,
                ..Default::default()
            };
        }
        sim
    }

    pub(crate) fn frames(out: Vec<ClientGateCommand>) -> Vec<(u16, u8, Vec<u8>)> {
        out.into_iter()
            .filter_map(|c| match c {
                ClientGateCommand::SendFrame { slot, frame } => {
                    Some((slot, frame.type1, frame.payload.to_vec()))
                }
                _ => None,
            })
            .collect()
    }

    fn open(sim: &mut CMainThread) {
        let mut out = Vec::new();
        sim.pc_DTradeAskRequest(0, &_d_trade_ask_request_clzo { wDstIndex: 1 }, &mut out);
        sim.pc_DTradeAnswerRequest(
            1,
            &_d_trade_answer_request_clzo {
                idAsker: _CLID {
                    wIndex: 0,
                    dwSerial: 100,
                },
            },
            &mut out,
        );
        let sent = frames(out);
        assert_eq!(sent[0], (1, 3, vec![0, 0, 100, 0, 0, 0]));
        assert_eq!(sent[1], (0, 2, vec![0]));
        assert_eq!((sent[2].0, sent[2].1, sent[2].2.len()), (1, 6, 30));
        assert_eq!((sent[3].0, sent[3].1, sent[3].2.len()), (0, 6, 30));
        // The client turns the 16 key bytes into its OK answer.
        for s in &sent[2..4] {
            let raw = _d_trade_ok_request_clzo::decode(&s.2[14..]).expect("key").dwKey;
            assert_eq!(sim.players[usize::from(s.0)].m_DTrade.m_dwKey, CalcCodeKey(raw));
        }
    }

    fn add(sim: &mut CMainThread, place: u8, serial: u32, amount: u8) -> Vec<(u16, u8, Vec<u8>)> {
        let body = [&[0u8][..], &serial.to_le_bytes(), &[place, amount]].concat();
        let req = _d_trade_add_request_clzo::decode(&body).expect("native 7 bytes");
        let mut out = Vec::new();
        sim.pc_DTradeAddRequest(0, &req, &mut out);
        frames(out)
    }

    fn ok(sim: &mut CMainThread, slot: u16) -> Vec<(u16, u8, Vec<u8>)> {
        let dwKey = sim.players[usize::from(slot)].m_DTrade.m_dwKey;
        let mut out = Vec::new();
        sim.pc_DTradeOKRequest(slot, &_d_trade_ok_request_clzo { dwKey }, &mut out);
        frames(out)
    }

    #[test]
    fn trade_moves_items_part_of_a_stack_and_money_once() {
        let mut sim = world();
        open(&mut sim);
        let sent = add(&mut sim, 0, 77, 1);
        assert_eq!((sent[0].0, sent[0].1, sent[0].2.len()), (1, 15, 23));
        assert_eq!(sent[1], (0, 14, vec![0]));
        add(&mut sim, 3, 78, 15);
        let mut out = Vec::new();
        let bet = _d_trade_bet_request_clzo {
            byMoneyUnit: 0,
            dwBetAmount: 5_000,
        };
        sim.pc_DTradeBetRequest(1, &bet, &mut out);
        sim.pc_DTradeLockRequest(0, &mut out);
        sim.pc_DTradeLockRequest(1, &mut out);
        assert_eq!(frames(out)[0], (0, 21, vec![0, 0x88, 0x13, 0, 0]));
        ok(&mut sim, 0);
        let done = ok(&mut sim, 1);
        assert_eq!(done.iter().filter(|f| f.1 == 25 && f.2.len() == 11).count(), 2);

        let [a, b] = [&sim.players[0], &sim.players[1]];
        assert_eq!((a.m_dwDalant, b.m_dwDalant), (55_000, 5_000));
        assert!(!a.m_dbInven.m_pStorageList[0].m_bLoad);
        let rest = &a.m_dbInven.m_pStorageList[1];
        assert_eq!((rest.m_dwDur, rest.m_bLock), (25, false));
        let got = &b.m_dbInven.m_pStorageList;
        assert_eq!((got[0].m_wItemIndex, got[1].m_wItemIndex, got[1].m_dwDur), (55, 3, 15));
        // The client counts the serials up from the first one.
        assert_eq!(got[1].m_wSerial, got[0].m_wSerial + 1);
        let to_b = done.iter().find(|f| f.0 == 1 && f.1 == 25).expect("done");
        assert_eq!(to_b.2[8..10], got[0].m_wSerial.to_le_bytes());
    }

    #[test]
    fn refused_steps_close_both_windows_and_free_the_items() {
        let mut sim = world();
        open(&mut sim);
        add(&mut sim, 0, 77, 1);
        assert!(sim.players[0].m_dbInven.m_pStorageList[0].m_bLock);
        // The same item twice.
        let sent = add(&mut sim, 1, 77, 1);
        assert_eq!(sent, vec![(0, 26, vec![0]), (1, 26, vec![0])]);
        assert!(!sim.players[0].m_dbInven.m_pStorageList[0].m_bLock);
        assert!(!sim.players[1].m_DTrade.m_bTrading);

        // A wrong key.
        open(&mut sim);
        add(&mut sim, 0, 77, 1);
        let mut out = Vec::new();
        sim.pc_DTradeLockRequest(0, &mut out);
        sim.pc_DTradeLockRequest(1, &mut out);
        sim.pc_DTradeOKRequest(0, &_d_trade_ok_request_clzo { dwKey: [1; 4] }, &mut out);
        assert!(sim.players[0].m_dbInven.m_pStorageList[0].m_bLoad);
        assert!(!sim.players[0].m_DTrade.m_bTrading);

        // Logout frees the item.
        open(&mut sim);
        add(&mut sim, 0, 77, 1);
        let mut out = Vec::new();
        sim.pc_DTradeCancleRequest(0, &mut out);
        assert_eq!(frames(out), vec![(0, 8, vec![0]), (1, 9, vec![0])]);
        assert!(!sim.players[0].m_dbInven.m_pStorageList[0].m_bLock);
    }
}
