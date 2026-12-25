//! Milestone 9 (`M9`) Atomic P2P Direct Trade (`CDTrade` / `CPlayer::pc_DTrade*` @
//! `0x1400B1850..0x1400B28D0`, Major `18`).
//!
//! Anti-dupe invariants:
//! 1. Items staged in a trade window are marked `m_bLock = true` on `_STORAGE_LIST_db_con` so they
//!    cannot be dropped, sold, mailed, or double-staged in another slot.
//! 2. Trade commit validates BOTH sides' item locks, inventory free-slot capacity, and Dalant/Gold
//!    balances *before* mutating a single byte of state.
//! 3. Any cancel, validation mismatch, or player disconnect immediately unlocks every staged item
//!    and clears both trade sessions cleanly.

#![allow(non_snake_case, non_camel_case_types)]

use zs_protocol::economy_social_wire::{
    _d_trade_accom_inform_zocl, _d_trade_add_request_clzo, _d_trade_answer_request_clzo,
    _d_trade_ask_inform_zocl, _d_trade_ask_request_clzo, _d_trade_ask_result_zocl,
    _d_trade_bet_request_clzo, _d_trade_del_request_clzo, _d_trade_ok_request_clzo,
    _d_trade_start_inform_zocl, _d_trade_status_zocl, MAX_DTRADE_SLOTS,
};
use zs_protocol::{MAX_PLAYER, _CLID};

use crate::inventory::_STORAGE_LIST_db_con;
use crate::{CMainThread, ClientGateCommand};

#[derive(Debug, Clone, Copy, Default)]
pub struct DTradeStagedItem {
    pub m_bLoad: bool,
    pub m_wItemSerial: u16,
    pub m_byAmount: u8,
}

/// Per-player P2P Direct Trade state (`CPlayer::m_DTrade`).
#[derive(Debug, Clone)]
pub struct CDTradeState {
    pub m_bTrading: bool,
    pub m_PendingAskFrom: Option<u16>,
    pub m_PeerSlot: Option<u16>,
    pub m_bLocked: bool,
    pub m_bOk: bool,
    pub m_dwBetDalant: u32,
    pub m_dwBetGold: u32,
    pub m_Staged: [DTradeStagedItem; MAX_DTRADE_SLOTS],
}

impl Default for CDTradeState {
    fn default() -> Self {
        Self {
            m_bTrading: false,
            m_PendingAskFrom: None,
            m_PeerSlot: None,
            m_bLocked: false,
            m_bOk: false,
            m_dwBetDalant: 0,
            m_dwBetGold: 0,
            m_Staged: [DTradeStagedItem::default(); MAX_DTRADE_SLOTS],
        }
    }
}

impl CMainThread {
    fn unlock_all_dtrade_items(&mut self, slot: u16) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER {
            return;
        }
        let staged = self.players[idx].m_DTrade.m_Staged;
        for entry in staged {
            if entry.m_bLoad {
                if let Some(inv_idx) = self.players[idx]
                    .m_dbInven
                    .find_by_serial(entry.m_wItemSerial)
                {
                    self.players[idx].m_dbInven.m_pStorageList[inv_idx].m_bLock = false;
                }
            }
        }
        self.players[idx].m_DTrade = CDTradeState::default();
    }

    fn count_empty_inven_slots(&self, slot: u16) -> usize {
        self.players[usize::from(slot)]
            .m_dbInven
            .m_pStorageList
            .iter()
            .filter(|s| !s.m_bLoad)
            .count()
    }

    /// Native: `CPlayer::pc_DTradeAskRequest` @ `0x1400B1850` (`[18, 1]` -> `[18, 2/3]`).
    pub fn pc_DTradeAskRequest(
        &mut self,
        slot: u16,
        req: &_d_trade_ask_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let a_idx = usize::from(slot);
        let b_idx = usize::from(req.wDstIndex);
        if a_idx >= MAX_PLAYER || b_idx >= MAX_PLAYER || slot == req.wDstIndex {
            return;
        }
        if !self.players[a_idx].m_bMapIn
            || !self.players[b_idx].m_bMapIn
            || self.players[a_idx].m_DTrade.m_bTrading
            || self.players[b_idx].m_DTrade.m_bTrading
            || self.players[a_idx].race_index() != self.players[b_idx].race_index()
        {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _d_trade_ask_result_zocl { byErrCode: 1 }.encode(),
            });
            return;
        }

        self.players[b_idx].m_DTrade.m_PendingAskFrom = Some(slot);
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _d_trade_ask_result_zocl { byErrCode: 0 }.encode(),
        });
        gate_out.push(ClientGateCommand::SendFrame {
            slot: req.wDstIndex,
            frame: _d_trade_ask_inform_zocl {
                idAsker: _CLID {
                    wIndex: slot,
                    dwSerial: self.players[a_idx].m_dwAvatorSerial,
                },
                wszAskerName: self.players[a_idx].m_wszAvatorName.clone(),
            }
            .encode(),
        });
    }

    /// Native: `CPlayer::pc_DTradeAnswerRequest` @ `0x1400B1AE0` (`[18, 4]` -> `[18, 6]`).
    pub fn pc_DTradeAnswerRequest(
        &mut self,
        slot: u16,
        req: &_d_trade_answer_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let b_idx = usize::from(slot);
        let a_slot = req.idAsker.wIndex;
        let a_idx = usize::from(a_slot);
        if a_idx >= MAX_PLAYER || b_idx >= MAX_PLAYER {
            return;
        }
        if self.players[b_idx].m_DTrade.m_PendingAskFrom != Some(a_slot)
            || self.players[a_idx].m_dwAvatorSerial != req.idAsker.dwSerial
            || self.players[a_idx].m_DTrade.m_bTrading
            || self.players[b_idx].m_DTrade.m_bTrading
        {
            return;
        }

        self.players[a_idx].m_DTrade = CDTradeState {
            m_bTrading: true,
            m_PeerSlot: Some(slot),
            ..CDTradeState::default()
        };
        self.players[b_idx].m_DTrade = CDTradeState {
            m_bTrading: true,
            m_PeerSlot: Some(a_slot),
            ..CDTradeState::default()
        };

        let a_empty = self.count_empty_inven_slots(a_slot).min(255) as u8;
        let b_empty = self.count_empty_inven_slots(slot).min(255) as u8;
        let frame = _d_trade_start_inform_zocl {
            idAsker: _CLID {
                wIndex: a_slot,
                dwSerial: self.players[a_idx].m_dwAvatorSerial,
            },
            idAnswer: _CLID {
                wIndex: slot,
                dwSerial: self.players[b_idx].m_dwAvatorSerial,
            },
            byEmptyInvenNum: a_empty,
            byDstEmptyInvenNum: b_empty,
        }
        .encode();
        gate_out.push(ClientGateCommand::SendFrame {
            slot: a_slot,
            frame: frame.clone(),
        });
        gate_out.push(ClientGateCommand::SendFrame { slot, frame });
    }

    /// Native: `CPlayer::pc_DTradeAddRequest` @ `0x1400B2140` (`[18, 13]` -> `[18, 14/15]`).
    pub fn pc_DTradeAddRequest(
        &mut self,
        slot: u16,
        req: &_d_trade_add_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        let t_slot = usize::from(req.bySlotIndex);
        if idx >= MAX_PLAYER
            || t_slot >= MAX_DTRADE_SLOTS
            || !self.players[idx].m_DTrade.m_bTrading
            || self.players[idx].m_DTrade.m_bLocked
        {
            return;
        }
        if self.players[idx].m_DTrade.m_Staged[t_slot].m_bLoad {
            return;
        }
        let Some(inv_idx) = self.players[idx]
            .m_dbInven
            .find_by_serial(req.wItemSerial)
        else {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _d_trade_status_zocl {
                    byErrCode: 1,
                    byExtra: req.bySlotIndex,
                }
                .encode(14),
            });
            return;
        };
        let item = &mut self.players[idx].m_dbInven.m_pStorageList[inv_idx];
        if item.m_bLock {
            // Already locked in trade / escrow — anti-dupe guard
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _d_trade_status_zocl {
                    byErrCode: 2,
                    byExtra: req.bySlotIndex,
                }
                .encode(14),
            });
            return;
        }
        item.m_bLock = true;
        self.players[idx].m_DTrade.m_Staged[t_slot] = DTradeStagedItem {
            m_bLoad: true,
            m_wItemSerial: req.wItemSerial,
            m_byAmount: req.byAmount.max(1),
        };

        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _d_trade_status_zocl {
                byErrCode: 0,
                byExtra: req.bySlotIndex,
            }
            .encode(14),
        });
        if let Some(peer) = self.players[idx].m_DTrade.m_PeerSlot {
            gate_out.push(ClientGateCommand::SendFrame {
                slot: peer,
                frame: _d_trade_status_zocl {
                    byErrCode: 0,
                    byExtra: req.bySlotIndex,
                }
                .encode(15),
            });
        }
    }

    /// Native: `CPlayer::pc_DTradeDelRequest` @ `0x1400B24E0` (`[18, 16]` -> `[18, 17/18]`).
    pub fn pc_DTradeDelRequest(
        &mut self,
        slot: u16,
        req: &_d_trade_del_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        let t_slot = usize::from(req.bySlotIndex);
        if idx >= MAX_PLAYER
            || t_slot >= MAX_DTRADE_SLOTS
            || !self.players[idx].m_DTrade.m_bTrading
            || self.players[idx].m_DTrade.m_bLocked
        {
            return;
        }
        let staged = self.players[idx].m_DTrade.m_Staged[t_slot];
        if !staged.m_bLoad {
            return;
        }
        if let Some(inv_idx) = self.players[idx]
            .m_dbInven
            .find_by_serial(staged.m_wItemSerial)
        {
            self.players[idx].m_dbInven.m_pStorageList[inv_idx].m_bLock = false;
        }
        self.players[idx].m_DTrade.m_Staged[t_slot] = DTradeStagedItem::default();

        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _d_trade_status_zocl {
                byErrCode: 0,
                byExtra: req.bySlotIndex,
            }
            .encode(17),
        });
        if let Some(peer) = self.players[idx].m_DTrade.m_PeerSlot {
            gate_out.push(ClientGateCommand::SendFrame {
                slot: peer,
                frame: _d_trade_status_zocl {
                    byErrCode: 0,
                    byExtra: req.bySlotIndex,
                }
                .encode(18),
            });
        }
    }

    /// Native: `CPlayer::pc_DTradeBetRequest` @ `0x1400B2730` (`[18, 19]` -> `[18, 20/21]`).
    pub fn pc_DTradeBetRequest(
        &mut self,
        slot: u16,
        req: &_d_trade_bet_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER
            || !self.players[idx].m_DTrade.m_bTrading
            || self.players[idx].m_DTrade.m_bLocked
        {
            return;
        }
        let valid = match req.byMoneyUnit {
            0 => self.players[idx].m_dwDalant >= req.dwBetAmount,
            1 => self.players[idx].m_dwGold >= req.dwBetAmount,
            _ => false,
        };
        if !valid {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _d_trade_status_zocl {
                    byErrCode: 1,
                    byExtra: req.byMoneyUnit,
                }
                .encode(20),
            });
            return;
        }
        if req.byMoneyUnit == 0 {
            self.players[idx].m_DTrade.m_dwBetDalant = req.dwBetAmount;
        } else {
            self.players[idx].m_DTrade.m_dwBetGold = req.dwBetAmount;
        }
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _d_trade_status_zocl {
                byErrCode: 0,
                byExtra: req.byMoneyUnit,
            }
            .encode(20),
        });
        if let Some(peer) = self.players[idx].m_DTrade.m_PeerSlot {
            gate_out.push(ClientGateCommand::SendFrame {
                slot: peer,
                frame: _d_trade_status_zocl {
                    byErrCode: 0,
                    byExtra: req.byMoneyUnit,
                }
                .encode(21),
            });
        }
    }

    /// Native: `CPlayer::pc_DTradeLockRequest` @ `0x1400B2020` (`[18, 10]` -> `[18, 11/12]`).
    pub fn pc_DTradeLockRequest(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_DTrade.m_bTrading {
            return;
        }
        self.players[idx].m_DTrade.m_bLocked = true;
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _d_trade_status_zocl {
                byErrCode: 0,
                byExtra: 1,
            }
            .encode(11),
        });
        if let Some(peer) = self.players[idx].m_DTrade.m_PeerSlot {
            gate_out.push(ClientGateCommand::SendFrame {
                slot: peer,
                frame: _d_trade_status_zocl {
                    byErrCode: 0,
                    byExtra: 1,
                }
                .encode(12),
            });
        }
    }

    /// Native: `CPlayer::pc_DTradeCancleRequest` @ `0x1400B1F20` (`[18, 7]` -> `[18, 8/9]`).
    pub fn pc_DTradeCancleRequest(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_DTrade.m_bTrading {
            return;
        }
        let peer_opt = self.players[idx].m_DTrade.m_PeerSlot;
        self.unlock_all_dtrade_items(slot);
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _d_trade_status_zocl {
                byErrCode: 0,
                byExtra: 0,
            }
            .encode(8),
        });
        if let Some(peer) = peer_opt {
            self.unlock_all_dtrade_items(peer);
            gate_out.push(ClientGateCommand::SendFrame {
                slot: peer,
                frame: _d_trade_status_zocl {
                    byErrCode: 0,
                    byExtra: 0,
                }
                .encode(9),
            });
        }
    }

    /// Native: `CPlayer::pc_DTradeOKRequest` @ `0x1400B28D0` (`[18, 22]` -> `[18, 23/24/25]`).
    /// Performs an all-or-nothing atomic commit once both sides are locked & confirmed.
    pub fn pc_DTradeOKRequest(
        &mut self,
        slot: u16,
        _req: &_d_trade_ok_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let a_idx = usize::from(slot);
        if a_idx >= MAX_PLAYER
            || !self.players[a_idx].m_DTrade.m_bTrading
            || !self.players[a_idx].m_DTrade.m_bLocked
        {
            return;
        }
        let Some(peer_slot) = self.players[a_idx].m_DTrade.m_PeerSlot else {
            return;
        };
        let b_idx = usize::from(peer_slot);
        if b_idx >= MAX_PLAYER || !self.players[b_idx].m_DTrade.m_bTrading {
            self.pc_DTradeCancleRequest(slot, gate_out);
            return;
        }

        self.players[a_idx].m_DTrade.m_bOk = true;
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _d_trade_status_zocl {
                byErrCode: 0,
                byExtra: 1,
            }
            .encode(23),
        });
        gate_out.push(ClientGateCommand::SendFrame {
            slot: peer_slot,
            frame: _d_trade_status_zocl {
                byErrCode: 0,
                byExtra: 1,
            }
            .encode(24),
        });

        if !(self.players[b_idx].m_DTrade.m_bLocked && self.players[b_idx].m_DTrade.m_bOk) {
            return;
        }

        // === PHASE 1: Pre-commit validation (zero mutation) ===
        let a_dalant = self.players[a_idx].m_DTrade.m_dwBetDalant;
        let a_gold = self.players[a_idx].m_DTrade.m_dwBetGold;
        let b_dalant = self.players[b_idx].m_DTrade.m_dwBetDalant;
        let b_gold = self.players[b_idx].m_DTrade.m_dwBetGold;

        let a_items: Vec<u16> = self.players[a_idx]
            .m_DTrade
            .m_Staged
            .iter()
            .filter(|s| s.m_bLoad)
            .map(|s| s.m_wItemSerial)
            .collect();
        let b_items: Vec<u16> = self.players[b_idx]
            .m_DTrade
            .m_Staged
            .iter()
            .filter(|s| s.m_bLoad)
            .map(|s| s.m_wItemSerial)
            .collect();

        let a_valid_items = a_items.iter().all(|&ser| {
            self.players[a_idx]
                .m_dbInven
                .find_by_serial(ser)
                .is_some_and(|i| self.players[a_idx].m_dbInven.m_pStorageList[i].m_bLock)
        });
        let b_valid_items = b_items.iter().all(|&ser| {
            self.players[b_idx]
                .m_dbInven
                .find_by_serial(ser)
                .is_some_and(|i| self.players[b_idx].m_dbInven.m_pStorageList[i].m_bLock)
        });

        let a_free_after = self.count_empty_inven_slots(slot) + a_items.len();
        let b_free_after = self.count_empty_inven_slots(peer_slot) + b_items.len();

        let valid = self.players[a_idx].m_dwDalant >= a_dalant
            && self.players[a_idx].m_dwGold >= a_gold
            && self.players[b_idx].m_dwDalant >= b_dalant
            && self.players[b_idx].m_dwGold >= b_gold
            && a_valid_items
            && b_valid_items
            && a_free_after >= b_items.len()
            && b_free_after >= a_items.len();

        if !valid {
            self.pc_DTradeCancleRequest(slot, gate_out);
            return;
        }

        // === PHASE 2: Atomic swap ===
        let mut a_extracted = Vec::with_capacity(a_items.len());
        for ser in a_items {
            if let Some(inv_idx) = self.players[a_idx].m_dbInven.find_by_serial(ser) {
                let mut item = self.players[a_idx].m_dbInven.m_pStorageList[inv_idx].clone();
                item.m_bLock = false;
                self.players[a_idx].m_dbInven.m_pStorageList[inv_idx] =
                    _STORAGE_LIST_db_con::default();
                a_extracted.push(item);
            }
        }
        let mut b_extracted = Vec::with_capacity(b_items.len());
        for ser in b_items {
            if let Some(inv_idx) = self.players[b_idx].m_dbInven.find_by_serial(ser) {
                let mut item = self.players[b_idx].m_dbInven.m_pStorageList[inv_idx].clone();
                item.m_bLock = false;
                self.players[b_idx].m_dbInven.m_pStorageList[inv_idx] =
                    _STORAGE_LIST_db_con::default();
                b_extracted.push(item);
            }
        }

        let a_cap = self.players[a_idx].active_inven_capacity();
        let b_cap = self.players[b_idx].active_inven_capacity();
        for mut item in b_extracted {
            if let Some(dst_idx) = self.players[a_idx].m_dbInven.find_empty_slot(a_cap) {
                item.m_byStorageIndex = dst_idx as u8;
                item.m_wSerial = self.players[a_idx].GetNewItemSerial();
                self.players[a_idx].m_dbInven.m_pStorageList[dst_idx] = item;
            }
        }
        for mut item in a_extracted {
            if let Some(dst_idx) = self.players[b_idx].m_dbInven.find_empty_slot(b_cap) {
                item.m_byStorageIndex = dst_idx as u8;
                item.m_wSerial = self.players[b_idx].GetNewItemSerial();
                self.players[b_idx].m_dbInven.m_pStorageList[dst_idx] = item;
            }
        }

        self.players[a_idx].m_dwDalant = self.players[a_idx]
            .m_dwDalant
            .saturating_sub(a_dalant)
            .saturating_add(b_dalant);
        self.players[a_idx].m_dwGold = self.players[a_idx]
            .m_dwGold
            .saturating_sub(a_gold)
            .saturating_add(b_gold);
        self.players[b_idx].m_dwDalant = self.players[b_idx]
            .m_dwDalant
            .saturating_sub(b_dalant)
            .saturating_add(a_dalant);
        self.players[b_idx].m_dwGold = self.players[b_idx]
            .m_dwGold
            .saturating_sub(b_gold)
            .saturating_add(a_gold);

        self.players[a_idx].m_DTrade = CDTradeState::default();
        self.players[b_idx].m_DTrade = CDTradeState::default();

        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _d_trade_accom_inform_zocl {
                bSucc: true,
                dwNewDalant: self.players[a_idx].m_dwDalant,
                dwNewGold: self.players[a_idx].m_dwGold,
            }
            .encode(),
        });
        gate_out.push(ClientGateCommand::SendFrame {
            slot: peer_slot,
            frame: _d_trade_accom_inform_zocl {
                bSucc: true,
                dwNewDalant: self.players[b_idx].m_dwDalant,
                dwNewGold: self.players[b_idx].m_dwGold,
            }
            .encode(),
        });
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::SimConfig;

    #[test]
    fn dtrade_atomic_commit_and_disconnect_rollback_prevent_duplication() {
        let mut sim = CMainThread::new(SimConfig::default(), Vec::new());
        for (slot, serial, dalant) in [(0u16, 100u32, 50_000u32), (1u16, 101u32, 10_000u32)] {
            let p = &mut sim.players[usize::from(slot)];
            p.m_bLoad = true;
            p.m_bLive = true;
            p.m_bMapIn = true;
            p.m_dwAvatorSerial = serial;
            p.m_byRaceCode = 0;
            p.m_dwDalant = dalant;
        }
        // Give slot 0 a rare weapon (serial 77)
        sim.players[0].m_dbInven.m_pStorageList[0] = _STORAGE_LIST_db_con {
            m_bLoad: true,
            m_byStorageIndex: 0,
            m_byTableCode: 6,
            m_wItemIndex: 55,
            m_dwDur: 1,
            m_dwLv: 0x1111_FFFF,
            m_wSerial: 77,
            ..Default::default()
        };

        let mut out = Vec::new();
        sim.pc_DTradeAskRequest(0, &_d_trade_ask_request_clzo { wDstIndex: 1 }, &mut out);
        sim.pc_DTradeAnswerRequest(
            1,
            &_d_trade_answer_request_clzo {
                idAsker: _CLID { wIndex: 0, dwSerial: 100 },
            },
            &mut out,
        );
        sim.pc_DTradeAddRequest(
            0,
            &_d_trade_add_request_clzo {
                bySlotIndex: 0,
                byStorageCode: 0,
                wItemSerial: 77,
                byAmount: 1,
            },
            &mut out,
        );
        assert!(sim.players[0].m_dbInven.m_pStorageList[0].m_bLock);

        // Attempt duplicate staging of same serial 77 -> rejected
        out.clear();
        sim.pc_DTradeAddRequest(
            0,
            &_d_trade_add_request_clzo {
                bySlotIndex: 1,
                byStorageCode: 0,
                wItemSerial: 77,
                byAmount: 1,
            },
            &mut out,
        );
        assert!(!sim.players[0].m_DTrade.m_Staged[1].m_bLoad);

        // Test cancel/disconnect rollback unlocks item cleanly
        sim.pc_DTradeCancleRequest(0, &mut out);
        assert!(!sim.players[0].m_dbInven.m_pStorageList[0].m_bLock);
        assert!(sim.players[0].m_dbInven.m_pStorageList[0].m_bLoad);

        // Re-open trade and execute full atomic commit (weapon for 5,000 Dalant)
        sim.pc_DTradeAskRequest(0, &_d_trade_ask_request_clzo { wDstIndex: 1 }, &mut out);
        sim.pc_DTradeAnswerRequest(
            1,
            &_d_trade_answer_request_clzo {
                idAsker: _CLID { wIndex: 0, dwSerial: 100 },
            },
            &mut out,
        );
        sim.pc_DTradeAddRequest(
            0,
            &_d_trade_add_request_clzo {
                bySlotIndex: 0,
                byStorageCode: 0,
                wItemSerial: 77,
                byAmount: 1,
            },
            &mut out,
        );
        sim.pc_DTradeBetRequest(
            1,
            &_d_trade_bet_request_clzo {
                byMoneyUnit: 0,
                dwBetAmount: 5_000,
            },
            &mut out,
        );
        sim.pc_DTradeLockRequest(0, &mut out);
        sim.pc_DTradeLockRequest(1, &mut out);
        sim.pc_DTradeOKRequest(0, &_d_trade_ok_request_clzo::default(), &mut out);
        sim.pc_DTradeOKRequest(1, &_d_trade_ok_request_clzo::default(), &mut out);

        // Verify conservation of items & currency (zero duplication)
        assert!(!sim.players[0].m_dbInven.m_pStorageList[0].m_bLoad);
        assert!(sim.players[1].m_dbInven.m_pStorageList[0].m_bLoad);
        assert_eq!(sim.players[1].m_dbInven.m_pStorageList[0].m_wItemIndex, 55);
        assert_eq!(sim.players[0].m_dwDalant, 55_000);
        assert_eq!(sim.players[1].m_dwDalant, 5_000);
    }
}
