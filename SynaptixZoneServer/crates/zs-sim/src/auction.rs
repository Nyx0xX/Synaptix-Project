//! Milestone 9 (`M9`) Unmanned Trader / Auction House (`CUnmannedTraderController` @
//! `0x140169080..0x1402B3D60`, Major `30`).
//!
//! Anti-dupe escrow invariants:
//! - Registering an item atomically moves the `_STORAGE_LIST_db_con` out of inventory into
//!   `AuctionListing::m_EscrowItem` (rejects locked items).
//! - Buying checks buyer Dalant + empty bag slot BEFORE mutating; credits net proceeds (`price - tax`)
//!   directly to online seller or delivers via `CPostSystem` escrow mail if seller is offline.
//! - Canceling checks seller empty bag slot BEFORE removing the listing from escrow.

#![allow(non_snake_case, non_camel_case_types)]

use std::collections::HashMap;

use zs_protocol::economy_social_wire::{
    _a_trade_clear_item_request_clzo, _a_trade_reg_item_request_clzo,
    _unmannedtrader_buy_item_request_clzo, _unmannedtrader_result_zocl,
    _unmannedtrader_search_entry_zocl, _unmannedtrader_search_list_request_clzo,
    _unmannedtrader_search_list_result_zocl,
};
use zs_protocol::MAX_PLAYER;

use crate::inventory::_STORAGE_LIST_db_con;
use crate::{CMainThread, ClientGateCommand};

#[derive(Debug, Clone)]
pub struct AuctionListing {
    pub m_dwRegistSerial: u32,
    pub m_dwSellerSerial: u32,
    pub m_wszSellerName: String,
    pub m_byRaceCode: u8,
    pub m_EscrowItem: _STORAGE_LIST_db_con,
    pub m_dwPrice: u32,
    pub m_byTaxRate: u8,
    pub m_bActive: bool,
}

/// Native: `class CUnmannedTraderController` (`0x1402AFB60`).
#[derive(Debug, Clone, Default)]
pub struct CUnmannedTraderController {
    pub m_Listings: HashMap<u32, AuctionListing>,
    pub m_NextRegistSerial: u32,
}

impl CUnmannedTraderController {
    pub fn new() -> Self {
        Self {
            m_Listings: HashMap::new(),
            m_NextRegistSerial: 1,
        }
    }
}

impl CMainThread {
    /// Native: `CNetworkEX::ATradeRegItemRequest` @ `0x1401686A0` (`[30, 3]` -> `[30, 4]`).
    pub fn pc_ATradeRegItemRequest(
        &mut self,
        slot: u16,
        req: &_a_trade_reg_item_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER
            || !self.players[idx].m_bMapIn
            || !self.players[idx].m_bLive
            || self.players[idx].m_DTrade.m_bTrading
            || req.dwPrice == 0
        {
            return;
        }
        let Some(inv_idx) = self.players[idx]
            .m_dbInven
            .find_by_serial(req.wItemSerial)
        else {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _unmannedtrader_result_zocl {
                    byRetCode: 1,
                    dwRegistSerial: 0,
                    dwTaxPaid: 0,
                }
                .encode(4),
            });
            return;
        };
        let item = self.players[idx].m_dbInven.m_pStorageList[inv_idx].clone();
        if !item.m_bLoad || item.m_bLock {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _unmannedtrader_result_zocl {
                    byRetCode: 2,
                    dwRegistSerial: 0,
                    dwTaxPaid: 0,
                }
                .encode(4),
            });
            return;
        }

        let race = self.players[idx].race_index();
        let tax_rate = self
            .m_Patriarch
            .m_byTaxRate
            .get(usize::from(race))
            .copied()
            .unwrap_or(5)
            .clamp(5, 20);
        let reg_fee = ((u64::from(req.dwPrice) * u64::from(tax_rate)) / 100).max(1) as u32;
        if self.players[idx].m_dwDalant < reg_fee {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _unmannedtrader_result_zocl {
                    byRetCode: 3,
                    dwRegistSerial: 0,
                    dwTaxPaid: 0,
                }
                .encode(4),
            });
            return;
        }

        // Atomic move from inventory into AH escrow
        self.players[idx].m_dbInven.m_pStorageList[inv_idx] = _STORAGE_LIST_db_con::default();
        self.players[idx].m_dwDalant = self.players[idx].m_dwDalant.saturating_sub(reg_fee);

        let reg_serial = self.m_AuctionMgr.m_NextRegistSerial.max(1);
        self.m_AuctionMgr.m_NextRegistSerial = reg_serial.saturating_add(1);
        self.m_AuctionMgr.m_Listings.insert(
            reg_serial,
            AuctionListing {
                m_dwRegistSerial: reg_serial,
                m_dwSellerSerial: self.players[idx].m_dwAvatorSerial,
                m_wszSellerName: self.players[idx].m_wszAvatorName.clone(),
                m_byRaceCode: race,
                m_EscrowItem: item,
                m_dwPrice: req.dwPrice,
                m_byTaxRate: tax_rate,
                m_bActive: true,
            },
        );

        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _unmannedtrader_result_zocl {
                byRetCode: 0,
                dwRegistSerial: reg_serial,
                dwTaxPaid: reg_fee,
            }
            .encode(4),
        });
    }

    /// Native: `CNetworkEX::ATradeRegedListRequest` @ `0x140168A70` (`[30, 32]` -> `[30, 33]`).
    pub fn pc_ATradeRegedListRequest(
        &self,
        slot: u16,
        req: &_unmannedtrader_search_list_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER {
            return;
        }
        let race = self.players[idx].race_index();
        let mut entries: Vec<_unmannedtrader_search_entry_zocl> = self
            .m_AuctionMgr
            .m_Listings
            .values()
            .filter(|l| {
                l.m_bActive
                    && l.m_byRaceCode == race
                    && (req.byTableCode == 0xFF
                        || l.m_EscrowItem.m_byTableCode == req.byTableCode)
            })
            .map(|l| _unmannedtrader_search_entry_zocl {
                dwRegistSerial: l.m_dwRegistSerial,
                byTableCode: l.m_EscrowItem.m_byTableCode,
                wItemIndex: l.m_EscrowItem.m_wItemIndex,
                byAmount: l.m_EscrowItem.m_dwDur.min(crate::inventory::MAX_OVERLAP_STACK) as u8,
                dwUpgradeLv: l.m_EscrowItem.m_dwLv,
                dwPrice: l.m_dwPrice,
            })
            .collect();
        entries.sort_by_key(|e| e.dwPrice);

        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _unmannedtrader_search_list_result_zocl {
                byRetCode: 0,
                Entries: entries,
            }
            .encode(),
        });
    }

    /// Native: `CUnmannedTraderController::Buy` @ `0x140169160` (`[30, 30]` -> `[30, 31]`).
    pub fn pc_ATradeBuyItemRequest(
        &mut self,
        slot: u16,
        req: &_unmannedtrader_buy_item_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bMapIn {
            return;
        }
        let buyer_serial = self.players[idx].m_dwAvatorSerial;
        let buyer_race = self.players[idx].race_index();

        let Some(listing) = self.m_AuctionMgr.m_Listings.get(&req.dwRegistSerial) else {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _unmannedtrader_result_zocl {
                    byRetCode: 1,
                    dwRegistSerial: req.dwRegistSerial,
                    dwTaxPaid: 0,
                }
                .encode(31),
            });
            return;
        };
        if !listing.m_bActive
            || listing.m_byRaceCode != buyer_race
            || listing.m_dwSellerSerial == buyer_serial
            || (req.dwExpectedPrice != 0 && listing.m_dwPrice != req.dwExpectedPrice)
        {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _unmannedtrader_result_zocl {
                    byRetCode: 2,
                    dwRegistSerial: req.dwRegistSerial,
                    dwTaxPaid: 0,
                }
                .encode(31),
            });
            return;
        }
        let price = listing.m_dwPrice;
        let tax_rate = listing.m_byTaxRate;
        if self.players[idx].m_dwDalant < price {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _unmannedtrader_result_zocl {
                    byRetCode: 3,
                    dwRegistSerial: req.dwRegistSerial,
                    dwTaxPaid: 0,
                }
                .encode(31),
            });
            return;
        }
        let bag_cap = self.players[idx].active_inven_capacity();
        let Some(dst_bag_idx) = self.players[idx].m_dbInven.find_empty_slot(bag_cap) else {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _unmannedtrader_result_zocl {
                    byRetCode: 4,
                    dwRegistSerial: req.dwRegistSerial,
                    dwTaxPaid: 0,
                }
                .encode(31),
            });
            return;
        };

        // Atomic settlement
        let Some(removed) = self.m_AuctionMgr.m_Listings.remove(&req.dwRegistSerial) else {
            return;
        };
        self.players[idx].m_dwDalant = self.players[idx].m_dwDalant.saturating_sub(price);
        let mut item = removed.m_EscrowItem;
        item.m_bLock = false;
        item.m_byStorageIndex = dst_bag_idx as u8;
        item.m_wSerial = self.players[idx].GetNewItemSerial();
        self.players[idx].m_dbInven.m_pStorageList[dst_bag_idx] = item;

        let settle_tax = ((u64::from(price) * u64::from(tax_rate)) / 100) as u32;
        let net_payout = price.saturating_sub(settle_tax);

        // Credit seller directly if online, else deliver via Post escrow mail
        let mut credited_online = false;
        for p in &mut self.players {
            if p.m_bLoad && p.m_dwAvatorSerial == removed.m_dwSellerSerial {
                p.m_dwDalant = p.m_dwDalant.saturating_add(net_payout);
                credited_online = true;
                break;
            }
        }
        if !credited_online {
            self.enqueue_system_post_mail(
                removed.m_dwSellerSerial,
                removed.m_wszSellerName,
                "Auction Sold",
                "Your Unmanned Trader item sold.",
                None,
                net_payout,
                0,
            );
        }

        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _unmannedtrader_result_zocl {
                byRetCode: 0,
                dwRegistSerial: req.dwRegistSerial,
                dwTaxPaid: settle_tax,
            }
            .encode(31),
        });
    }

    /// Native: `CUnmannedTraderController::CancelRegist` @ `0x140169080` (`[30, 11]` -> `[30, 12]`).
    pub fn pc_ATradeClearItemRequest(
        &mut self,
        slot: u16,
        req: &_a_trade_clear_item_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bMapIn {
            return;
        }
        let seller_serial = self.players[idx].m_dwAvatorSerial;
        let is_owner = self
            .m_AuctionMgr
            .m_Listings
            .get(&req.dwRegistSerial)
            .is_some_and(|l| l.m_bActive && l.m_dwSellerSerial == seller_serial);
        if !is_owner {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _unmannedtrader_result_zocl {
                    byRetCode: 1,
                    dwRegistSerial: req.dwRegistSerial,
                    dwTaxPaid: 0,
                }
                .encode(12),
            });
            return;
        }
        let bag_cap = self.players[idx].active_inven_capacity();
        let Some(dst_bag_idx) = self.players[idx].m_dbInven.find_empty_slot(bag_cap) else {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _unmannedtrader_result_zocl {
                    byRetCode: 2,
                    dwRegistSerial: req.dwRegistSerial,
                    dwTaxPaid: 0,
                }
                .encode(12),
            });
            return;
        };

        let Some(removed) = self.m_AuctionMgr.m_Listings.remove(&req.dwRegistSerial) else {
            return;
        };
        let mut item = removed.m_EscrowItem;
        item.m_bLock = false;
        item.m_byStorageIndex = dst_bag_idx as u8;
        item.m_wSerial = self.players[idx].GetNewItemSerial();
        self.players[idx].m_dbInven.m_pStorageList[dst_bag_idx] = item;

        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _unmannedtrader_result_zocl {
                byRetCode: 0,
                dwRegistSerial: req.dwRegistSerial,
                dwTaxPaid: 0,
            }
            .encode(12),
        });
    }

    /// Native: `CNetworkEX::ATradeAdjustPriceRequest` (`[30, 9]` -> `[30, 10]`).
    pub fn pc_ATradeAdjustPriceRequest(
        &mut self,
        slot: u16,
        req: &zs_protocol::economy_social_wire::_a_trade_price_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bMapIn || req.dwNewPrice == 0 {
            return;
        }
        let seller_serial = self.players[idx].m_dwAvatorSerial;
        let ret = if let Some(listing) = self.m_AuctionMgr.m_Listings.get_mut(&req.dwRegistSerial) {
            if listing.m_bActive && listing.m_dwSellerSerial == seller_serial {
                listing.m_dwPrice = req.dwNewPrice;
                0
            } else {
                1
            }
        } else {
            1
        };
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _unmannedtrader_result_zocl {
                byRetCode: ret,
                dwRegistSerial: req.dwRegistSerial,
                dwTaxPaid: 0,
            }
            .encode(10),
        });
    }

    /// Native: `CNetworkEX::ATradeTaxRateRequest` (`[30, 23]` -> `[30, 24]`).
    pub fn pc_ATradeTaxRateRequest(&self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bMapIn {
            return;
        }
        let race = self.players[idx].race_index();
        let tax_rate = self
            .m_Patriarch
            .m_byTaxRate
            .get(usize::from(race))
            .copied()
            .unwrap_or(5)
            .clamp(5, 20);
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: zs_protocol::economy_social_wire::_a_trade_tax_rate_result_zocl {
                byRetCode: 0,
                byTaxRate: tax_rate,
            }
            .encode(),
        });
    }

    /// Native: `CNetworkEX::ATradeReRegistRequest` (`[30, 34]` -> `[30, 35]`).
    pub fn pc_ATradeReRegistRequest(
        &mut self,
        slot: u16,
        req: &zs_protocol::economy_social_wire::_a_trade_price_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bMapIn || req.dwNewPrice == 0 {
            return;
        }
        let seller_serial = self.players[idx].m_dwAvatorSerial;
        let race = self.players[idx].race_index();
        let tax_rate = self
            .m_Patriarch
            .m_byTaxRate
            .get(usize::from(race))
            .copied()
            .unwrap_or(5)
            .clamp(5, 20);
        let reg_fee = ((u64::from(req.dwNewPrice) * u64::from(tax_rate)) / 100).max(1) as u32;
        if self.players[idx].m_dwDalant < reg_fee {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _unmannedtrader_result_zocl {
                    byRetCode: 3,
                    dwRegistSerial: req.dwRegistSerial,
                    dwTaxPaid: 0,
                }
                .encode(35),
            });
            return;
        }
        let ret = if let Some(listing) = self.m_AuctionMgr.m_Listings.get_mut(&req.dwRegistSerial) {
            if listing.m_dwSellerSerial == seller_serial {
                listing.m_dwPrice = req.dwNewPrice;
                listing.m_byTaxRate = tax_rate;
                listing.m_bActive = true;
                self.players[idx].m_dwDalant = self.players[idx].m_dwDalant.saturating_sub(reg_fee);
                0
            } else {
                1
            }
        } else {
            1
        };
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _unmannedtrader_result_zocl {
                byRetCode: ret,
                dwRegistSerial: req.dwRegistSerial,
                dwTaxPaid: if ret == 0 { reg_fee } else { 0 },
            }
            .encode(35),
        });
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::SimConfig;

    #[test]
    fn auction_house_register_search_buy_with_tax_and_cancel_escrow() {
        let mut sim = CMainThread::new(SimConfig::default(), Vec::new());
        for (slot, serial, name, dalant) in [
            (0u16, 200u32, "Seller", 50_000u32),
            (1u16, 201u32, "Buyer", 500_000u32),
        ] {
            let p = &mut sim.players[usize::from(slot)];
            p.m_bLoad = true;
            p.m_bLive = true;
            p.m_bMapIn = true;
            p.m_dwAvatorSerial = serial;
            p.m_wszAvatorName = name.to_string();
            p.m_byRaceCode = 0;
            p.m_dwDalant = dalant;
        }
        // Put 2 items in seller bag
        sim.players[0].m_dbInven.m_pStorageList[0] = _STORAGE_LIST_db_con {
            m_bLoad: true,
            m_byStorageIndex: 0,
            m_byTableCode: 6,
            m_wItemIndex: 10,
            m_dwDur: 1,
            m_wSerial: 101,
            ..Default::default()
        };
        sim.players[0].m_dbInven.m_pStorageList[1] = _STORAGE_LIST_db_con {
            m_bLoad: true,
            m_byStorageIndex: 1,
            m_byTableCode: 6,
            m_wItemIndex: 11,
            m_dwDur: 1,
            m_wSerial: 102,
            ..Default::default()
        };

        let mut out = Vec::new();
        // Register item 101 for 100,000 Dalant (5% reg fee = 5,000)
        sim.pc_ATradeRegItemRequest(
            0,
            &_a_trade_reg_item_request_clzo {
                byStoreIndex: 0,
                wItemSerial: 101,
                byAmount: 1,
                byItemTableCode: 6,
                wItemIndex: 10,
                dwPrice: 100_000,
                byTax: 5,
                bUseNpcLink: 0,
            },
            &mut out,
        );
        assert!(!sim.players[0].m_dbInven.m_pStorageList[0].m_bLoad);
        assert_eq!(sim.players[0].m_dwDalant, 45_000);

        // Register item 102 and immediately cancel -> returned cleanly to bag
        sim.pc_ATradeRegItemRequest(
            0,
            &_a_trade_reg_item_request_clzo {
                byStoreIndex: 0,
                wItemSerial: 102,
                byAmount: 1,
                byItemTableCode: 6,
                wItemIndex: 11,
                dwPrice: 20_000,
                byTax: 5,
                bUseNpcLink: 0,
            },
            &mut out,
        );
        sim.pc_ATradeClearItemRequest(
            0,
            &_a_trade_clear_item_request_clzo { dwRegistSerial: 2 },
            &mut out,
        );
        assert_eq!(sim.m_AuctionMgr.m_Listings.len(), 1);
        assert!(sim.players[0]
            .m_dbInven
            .m_pStorageList
            .iter()
            .any(|s| s.m_bLoad && s.m_wItemIndex == 11));

        // Buyer purchases listing #1 for 100,000 -> seller gets net 95,000 (5% settlement tax)
        sim.pc_ATradeBuyItemRequest(
            1,
            &_unmannedtrader_buy_item_request_clzo {
                dwRegistSerial: 1,
                dwExpectedPrice: 100_000,
            },
            &mut out,
        );
        assert_eq!(sim.players[1].m_dwDalant, 400_000);
        assert!(sim.players[1].m_dbInven.m_pStorageList[0].m_bLoad);
        assert_eq!(sim.players[1].m_dbInven.m_pStorageList[0].m_wItemIndex, 10);
        // Seller had 45,000 - 1,000 (reg fee for #2) + 95,000 = 139,000
        assert_eq!(sim.players[0].m_dwDalant, 139_000);
    }
}
