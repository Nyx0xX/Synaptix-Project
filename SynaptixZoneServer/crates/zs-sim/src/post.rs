//! Milestone 9 (`M9`) Post / Mail System (`CPostData` @ `0x14028B780`, `CPlayer::pc_Post*` @
//! `0x14008E260..0x14008EA30`, Major `58`).
//!
//! Anti-dupe escrow invariants:
//! - Sending mail atomically removes attached item + Dalant + Gold from sender into `CPostData`.
//! - Claiming checks bag space BEFORE mutating mail escrow; full bag returns error with zero loss.
//! - Deleting refuses to delete mail with unclaimed attachments/currency.

#![allow(non_snake_case, non_camel_case_types)]

use std::collections::HashMap;

use zs_protocol::economy_social_wire::{
    _post_content_result_zocl, _post_list_entry_zocl, _post_list_result_zocl, _post_request_clzo,
    _post_result_zocl, _post_serial_request_clzo,
};
use zs_protocol::MAX_PLAYER;

use crate::inventory::_STORAGE_LIST_db_con;
use crate::{CMainThread, ClientGateCommand};

/// Native: `class CPostData` (`0x14028B780`).
#[derive(Debug, Clone)]
pub struct CPostData {
    pub m_dwPostSerial: u32,
    pub m_dwSenderSerial: u32,
    pub m_wszSenderName: String,
    pub m_dwReceiverSerial: u32,
    pub m_wszReceiverName: String,
    pub m_wszTitle: String,
    pub m_wszContent: String,
    pub m_EscrowItem: Option<_STORAGE_LIST_db_con>,
    pub m_dwEscrowDalant: u32,
    pub m_dwEscrowGold: u32,
    /// `0` = unread, `1` = read, `2` = claimed.
    pub m_byState: u8,
}

#[derive(Debug, Clone, Default)]
pub struct CPostSystem {
    pub m_Mails: HashMap<u32, CPostData>,
    pub m_NextPostSerial: u32,
}

impl CPostSystem {
    pub fn new() -> Self {
        Self {
            m_Mails: HashMap::new(),
            m_NextPostSerial: 1,
        }
    }
}

impl CMainThread {
    /// Internal helper used by Auction House offline payout and system rewards.
    #[allow(clippy::too_many_arguments)]
    pub fn enqueue_system_post_mail(
        &mut self,
        receiver_serial: u32,
        receiver_name: String,
        title: &str,
        content: &str,
        item: Option<_STORAGE_LIST_db_con>,
        dalant: u32,
        gold: u32,
    ) -> u32 {
        let serial = self.m_PostMgr.m_NextPostSerial.max(1);
        self.m_PostMgr.m_NextPostSerial = serial.saturating_add(1);
        self.m_PostMgr.m_Mails.insert(
            serial,
            CPostData {
                m_dwPostSerial: serial,
                m_dwSenderSerial: 0,
                m_wszSenderName: "System".to_string(),
                m_dwReceiverSerial: receiver_serial,
                m_wszReceiverName: receiver_name,
                m_wszTitle: title.to_string(),
                m_wszContent: content.to_string(),
                m_EscrowItem: item,
                m_dwEscrowDalant: dalant,
                m_dwEscrowGold: gold,
                m_byState: 0,
            },
        );
        serial
    }

    /// Native: `CNetworkEX::PostSendRequest` @ `0x140164190` (`[58, 1]` -> `[58, 2]`).
    pub fn pc_PostSendRequest(
        &mut self,
        slot: u16,
        req: &_post_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER
            || !self.players[idx].m_bMapIn
            || !self.players[idx].m_bLive
            || self.players[idx].m_DTrade.m_bTrading
        {
            return;
        }
        // Resolve receiver online (or by exact name match)
        let recv_info = self
            .players
            .iter()
            .find(|p| p.m_bLoad && p.m_wszAvatorName.eq_ignore_ascii_case(req.wszRecvName.trim()))
            .map(|p| (p.m_dwAvatorSerial, p.m_wszAvatorName.clone(), p.race_index()));
        let Some((recv_serial, recv_name, recv_race)) = recv_info else {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _post_result_zocl {
                    byErrCode: 1,
                    dwPostSerial: 0,
                }
                .encode(2),
            });
            return;
        };
        if recv_race != self.players[idx].race_index()
            || self.players[idx].m_dwDalant < req.dwDalant
            || self.players[idx].m_dwGold < req.dwGold
        {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _post_result_zocl {
                    byErrCode: 2,
                    dwPostSerial: 0,
                }
                .encode(2),
            });
            return;
        }

        // Validate optional item attachment BEFORE mutating anything
        let item_inv_idx = if req.wItemSerial != 0xFFFF && req.wItemSerial != 0 {
            let Some(inv_i) = self.players[idx]
                .m_dbInven
                .find_by_serial(req.wItemSerial)
            else {
                gate_out.push(ClientGateCommand::SendFrame {
                    slot,
                    frame: _post_result_zocl {
                        byErrCode: 3,
                        dwPostSerial: 0,
                    }
                    .encode(2),
                });
                return;
            };
            if self.players[idx].m_dbInven.m_pStorageList[inv_i].m_bLock {
                gate_out.push(ClientGateCommand::SendFrame {
                    slot,
                    frame: _post_result_zocl {
                        byErrCode: 4,
                        dwPostSerial: 0,
                    }
                    .encode(2),
                });
                return;
            }
            Some(inv_i)
        } else {
            None
        };

        // Atomic debit into Post escrow
        let escrow_item = item_inv_idx.map(|inv_i| {
            let it = self.players[idx].m_dbInven.m_pStorageList[inv_i].clone();
            self.players[idx].m_dbInven.m_pStorageList[inv_i] = _STORAGE_LIST_db_con::default();
            it
        });
        self.players[idx].m_dwDalant = self.players[idx].m_dwDalant.saturating_sub(req.dwDalant);
        self.players[idx].m_dwGold = self.players[idx].m_dwGold.saturating_sub(req.dwGold);

        let serial = self.m_PostMgr.m_NextPostSerial.max(1);
        self.m_PostMgr.m_NextPostSerial = serial.saturating_add(1);
        self.m_PostMgr.m_Mails.insert(
            serial,
            CPostData {
                m_dwPostSerial: serial,
                m_dwSenderSerial: self.players[idx].m_dwAvatorSerial,
                m_wszSenderName: self.players[idx].m_wszAvatorName.clone(),
                m_dwReceiverSerial: recv_serial,
                m_wszReceiverName: recv_name,
                m_wszTitle: req.wszTitle.clone(),
                m_wszContent: req.wszContent.clone(),
                m_EscrowItem: escrow_item,
                m_dwEscrowDalant: req.dwDalant,
                m_dwEscrowGold: req.dwGold,
                m_byState: 0,
            },
        );

        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _post_result_zocl {
                byErrCode: 0,
                dwPostSerial: serial,
            }
            .encode(2),
        });
    }

    /// Native: `CPlayer::pc_PostListRequest` @ `0x14008E260` (`[58, 3]` -> `[58, 4]`).
    pub fn pc_PostListRequest(&self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER {
            return;
        }
        let my_serial = self.players[idx].m_dwAvatorSerial;
        let mut entries: Vec<_post_list_entry_zocl> = self
            .m_PostMgr
            .m_Mails
            .values()
            .filter(|m| m.m_dwReceiverSerial == my_serial)
            .map(|m| _post_list_entry_zocl {
                dwPostSerial: m.m_dwPostSerial,
                byState: m.m_byState,
                wszSendName: m.m_wszSenderName.clone(),
                wszTitle: m.m_wszTitle.clone(),
            })
            .collect();
        entries.sort_by_key(|e| e.dwPostSerial);
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _post_list_result_zocl { Entries: entries }.encode(),
        });
    }

    /// Native: `CPlayer::pc_PostContentRequest` @ `0x14008E330` (`[58, 5]` -> `[58, 6]`).
    pub fn pc_PostContentRequest(
        &mut self,
        slot: u16,
        req: &_post_serial_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER {
            return;
        }
        let my_serial = self.players[idx].m_dwAvatorSerial;
        let Some(mail) = self.m_PostMgr.m_Mails.get_mut(&req.dwPostSerial) else {
            return;
        };
        if mail.m_dwReceiverSerial != my_serial {
            return;
        }
        if mail.m_byState == 0 {
            mail.m_byState = 1;
        }
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _post_content_result_zocl {
                byErrCode: 0,
                dwPostSerial: mail.m_dwPostSerial,
                wszContent: mail.m_wszContent.clone(),
                dwDalant: mail.m_dwEscrowDalant,
                dwGold: mail.m_dwEscrowGold,
                bHasItem: mail.m_EscrowItem.is_some(),
            }
            .encode(),
        });
    }

    /// Native: `CPlayer::pc_PostItemGoldRequest` @ `0x14008E520` (`[58, 9]` -> `[58, 10]`).
    pub fn pc_PostItemGoldRequest(
        &mut self,
        slot: u16,
        req: &_post_serial_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER {
            return;
        }
        let my_serial = self.players[idx].m_dwAvatorSerial;
        let needs_bag = self
            .m_PostMgr
            .m_Mails
            .get(&req.dwPostSerial)
            .is_some_and(|m| m.m_dwReceiverSerial == my_serial && m.m_EscrowItem.is_some());
        let bag_cap = self.players[idx].active_inven_capacity();
        let dst_bag = if needs_bag {
            match self.players[idx].m_dbInven.find_empty_slot(bag_cap) {
                Some(i) => Some(i),
                None => {
                    gate_out.push(ClientGateCommand::SendFrame {
                        slot,
                        frame: _post_result_zocl {
                            byErrCode: 2,
                            dwPostSerial: req.dwPostSerial,
                        }
                        .encode(10),
                    });
                    return;
                }
            }
        } else {
            None
        };

        let Some(mail) = self.m_PostMgr.m_Mails.get_mut(&req.dwPostSerial) else {
            return;
        };
        if mail.m_dwReceiverSerial != my_serial {
            return;
        }
        let dalant = std::mem::take(&mut mail.m_dwEscrowDalant);
        let gold = std::mem::take(&mut mail.m_dwEscrowGold);
        let item_opt = mail.m_EscrowItem.take();
        mail.m_byState = 2;

        self.players[idx].m_dwDalant = self.players[idx].m_dwDalant.saturating_add(dalant);
        self.players[idx].m_dwGold = self.players[idx].m_dwGold.saturating_add(gold);
        if let (Some(mut item), Some(bag_i)) = (item_opt, dst_bag) {
            item.m_bLock = false;
            item.m_byStorageIndex = bag_i as u8;
            item.m_wSerial = self.players[idx].GetNewItemSerial();
            self.players[idx].m_dbInven.m_pStorageList[bag_i] = item;
        }

        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _post_result_zocl {
                byErrCode: 0,
                dwPostSerial: req.dwPostSerial,
            }
            .encode(10),
        });
    }

    /// Native: `CPlayer::pc_PostDeleteRequest` @ `0x14008E900` (`[58, 11]` -> `[58, 12]`).
    pub fn pc_PostDeleteRequest(
        &mut self,
        slot: u16,
        req: &_post_serial_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER {
            return;
        }
        let my_serial = self.players[idx].m_dwAvatorSerial;
        let can_delete = match self.m_PostMgr.m_Mails.get(&req.dwPostSerial) {
            Some(m) if m.m_dwReceiverSerial == my_serial => {
                m.m_EscrowItem.is_none() && m.m_dwEscrowDalant == 0 && m.m_dwEscrowGold == 0
            }
            _ => false,
        };
        if !can_delete {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _post_result_zocl {
                    byErrCode: 2,
                    dwPostSerial: req.dwPostSerial,
                }
                .encode(12),
            });
            return;
        }
        self.m_PostMgr.m_Mails.remove(&req.dwPostSerial);
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _post_result_zocl {
                byErrCode: 0,
                dwPostSerial: req.dwPostSerial,
            }
            .encode(12),
        });
    }

    /// Native: `CPlayer::pc_PostReturnConfirmRequest` (`[58, 14]` -> `[58, 15]`).
    /// Returns an unclaimed mail back to its original sender cleanly without losing escrow.
    pub fn pc_PostReturnConfirmRequest(
        &mut self,
        slot: u16,
        req: &_post_serial_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER {
            return;
        }
        let my_serial = self.players[idx].m_dwAvatorSerial;
        let ret = if let Some(mail) = self.m_PostMgr.m_Mails.get_mut(&req.dwPostSerial) {
            if mail.m_dwReceiverSerial == my_serial && mail.m_dwSenderSerial != 0 {
                std::mem::swap(&mut mail.m_dwSenderSerial, &mut mail.m_dwReceiverSerial);
                std::mem::swap(&mut mail.m_wszSenderName, &mut mail.m_wszReceiverName);
                mail.m_byState = 0;
                0
            } else {
                1
            }
        } else {
            1
        };
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _post_result_zocl {
                byErrCode: ret,
                dwPostSerial: req.dwPostSerial,
            }
            .encode(15),
        });
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::SimConfig;

    #[test]
    fn post_mail_escrow_send_claim_and_delete_protection() {
        let mut sim = CMainThread::new(SimConfig::default(), Vec::new());
        for (slot, serial, name, dalant, gold) in [
            (0u16, 300u32, "Sender", 50_000u32, 200u32),
            (1u16, 301u32, "Receiver", 0u32, 0u32),
        ] {
            let p = &mut sim.players[usize::from(slot)];
            p.m_bLoad = true;
            p.m_bLive = true;
            p.m_bMapIn = true;
            p.m_dwAvatorSerial = serial;
            p.m_wszAvatorName = name.to_string();
            p.m_byRaceCode = 0;
            p.m_dwDalant = dalant;
            p.m_dwGold = gold;
        }
        sim.players[0].m_dbInven.m_pStorageList[0] = _STORAGE_LIST_db_con {
            m_bLoad: true,
            m_byStorageIndex: 0,
            m_byTableCode: 20,
            m_wItemIndex: 7,
            m_dwDur: 5,
            m_wSerial: 88,
            ..Default::default()
        };

        let mut out = Vec::new();
        sim.pc_PostSendRequest(
            0,
            &_post_request_clzo {
                wszRecvName: "Receiver".to_string(),
                wszTitle: "Supplies".to_string(),
                wszContent: "Here is your loot.".to_string(),
                wItemSerial: 88,
                byItemAmount: 5,
                dwDalant: 15_000,
                dwGold: 50,
            },
            &mut out,
        );
        // Sender debited atomically
        assert!(!sim.players[0].m_dbInven.m_pStorageList[0].m_bLoad);
        assert_eq!(sim.players[0].m_dwDalant, 35_000);
        assert_eq!(sim.players[0].m_dwGold, 150);

        // Deleting before claim is rejected
        sim.pc_PostDeleteRequest(1, &_post_serial_request_clzo { dwPostSerial: 1 }, &mut out);
        assert!(sim.m_PostMgr.m_Mails.contains_key(&1));

        // Claim escrow -> receiver gets exact item + currency
        sim.pc_PostItemGoldRequest(1, &_post_serial_request_clzo { dwPostSerial: 1 }, &mut out);
        assert_eq!(sim.players[1].m_dwDalant, 15_000);
        assert_eq!(sim.players[1].m_dwGold, 50);
        assert!(sim.players[1].m_dbInven.m_pStorageList[0].m_bLoad);
        assert_eq!(sim.players[1].m_dbInven.m_pStorageList[0].m_wItemIndex, 7);

        // Now delete succeeds
        sim.pc_PostDeleteRequest(1, &_post_serial_request_clzo { dwPostSerial: 1 }, &mut out);
        assert!(!sim.m_PostMgr.m_Mails.contains_key(&1));
    }
}
