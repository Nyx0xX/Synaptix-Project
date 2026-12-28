//! Unmanned trader (auction house), major 30. Native: `CUnmannedTraderController` and
//! `CUnmannedTraderUserInfo`.
//!
//! A listed item stays in the seller's bag and is only locked. It leaves the bag when it is sold:
//! at once when the seller is online, otherwise at the next login, when the seller is also paid.
//! The native server keeps the listings in SQL and works on them with queued queries; here they
//! live in memory, so a request is answered in the same tick and needs no waiting states.

#![allow(non_snake_case, non_camel_case_types)]

use std::collections::{BTreeMap, HashMap};

use zs_data::m4_tables::IsOverLapItem;
use zs_data::trader_groups::{TraderGroup, TraderSort};
use zs_protocol::auction_wire::*;
use zs_protocol::frame::RfFrame;
use zs_protocol::MAX_PLAYER;

use crate::clock::LocalTime;
use crate::inventory::{_STORAGE_LIST_db_con, INVALID_ITEM_SERIAL, STORAGE_POS_INVEN};
use crate::store_and_trunk::MAX_DALANT;
use crate::{CMainThread, CPlayer, ClientGateCommand};

/// `Unmanned_Trader_Default_Sell_Turm` (`.c:26222`): a listing runs 72 hours.
const SELL_HOURS: u8 = 72;
/// `Unmanned_Trader_Max_Row_Count_Search` (`.c:26226`).
const PAGE_ROWS: usize = 10;
/// Highest price of a listing (`.c:370912`).
const MAX_PRICE: u32 = 2_000_000_000;
/// The registration fee is a thousandth of the price (`.c:370907`).
const FEE_DIVISOR: u32 = 1_000;
const NO_EMBLEM: u32 = u32::MAX;
/// Class kind of the specialists, who may list ten items instead of five (`.c:366968`).
const CLASS_KIND_SPECIALIST: i32 = 3;

// Error codes, shared by all replies.
const ERR_FAR_FROM_STORE: u8 = 2;
/// -52 (`.c:370885`).
const ERR_PLAYED_TOO_LONG: u8 = 204;
const ERR_NOT_TRADEABLE: u8 = 3;
const ERR_FULL_LIST: u8 = 6;
const ERR_NOT_FOUND: u8 = 8;
const ERR_WRONG_ITEM: u8 = 9;
const ERR_LIST_UNCHANGED: u8 = 10;
const ERR_NO_ROOM_TO_SPLIT: u8 = 13;
const ERR_CASH_ITEM: u8 = 14;
const ERR_NOT_LISTED: u8 = 14;
const ERR_LOCKED: u8 = 15;
const ERR_AMOUNT: u8 = 17;
const ERR_STAFF_ACCOUNT: u8 = 21;
const ERR_PRICE: u8 = 22;
const ERR_FORCE_ITEM: u8 = 23;
const ERR_SERIAL_MISMATCH: u8 = 25;
const ERR_OTHER_RACE: u8 = 32;
const ERR_SELLER_MONEY: u8 = 34;
const ERR_ACCOUNT_KIND: u8 = 35;
const ERR_SELLER_ITEM: u8 = 37;
const ERR_OWN_ITEM: u8 = 39;
const ERR_ALREADY_SOLD: u8 = 40;
const ERR_CLOSED: u8 = 41;
const ERR_BAG_FULL: u8 = 42;
const ERR_BUYER_MONEY: u8 = 43;
const ERR_PRICE_CHANGED: u8 = 44;
const ERR_NO_CATEGORY: u8 = 51;
const ERR_OLD_VERSION: u8 = 52;
const ERR_EMPTY_CATEGORY: u8 = 62;
const ERR_PAGE: u8 = 63;
const ERR_NO_SERIAL: u8 = 70;
const ERR_NO_REREGISTER: u8 = 99;
const ERR_LOW_MONEY: u8 = 201;
const ERR_NOT_CLOSED: u8 = 203;
const RET_PARTLY_BOUGHT: u8 = 0xFF;

/// Native: `CUnmannedTraderItemState::STATE`. The final states (paid, cancelled, damaged) end
/// the listing, so they are not kept here.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
#[repr(u8)]
pub enum ListingState {
    /// 1 and 2: for sale. 2 only marks a changed price.
    Regist = 1,
    Reprice = 2,
    /// 4: sold while the seller was away; the seller is paid at the next login.
    SellWait = 4,
    /// 6: ran out while the seller was away.
    ClosedAway = 6,
    /// 13: ran out while the seller was online; the item stays locked until the answer.
    ClosedOnline = 13,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct AuctionListing {
    pub m_dwRegistSerial: u32,
    pub m_eState: ListingState,
    pub m_dwOwner: u32,
    pub m_wszOwnerName: String,
    pub m_byRace: u8,
    /// Bag place of the item. It identifies the item after a login, when serials may differ.
    pub m_byInvenIndex: u8,
    /// Serial of the item in the seller's bag; only valid while the seller is loaded.
    pub m_wItemSerial: u16,
    pub m_byTableCode: u8,
    pub m_wItemIndex: u16,
    pub m_dwD: u64,
    pub m_dwU: u32,
    pub m_dwT: u32,
    pub m_byLv: u8,
    pub m_Group: TraderGroup,
    pub m_dwPrice: u32,
    pub m_dwTax: u32,
    pub m_tStartTime: u32,
    pub m_bySellTurm: u8,
    /// Dalant of the seller at the last logout, for the money limit of an absent seller.
    pub m_dwOwnerDalant: u32,
    pub m_dwBuyer: u32,
    pub m_wszBuyerName: String,
}

impl AuctionListing {
    fn is_regist(&self) -> bool {
        matches!(self.m_eState, ListingState::Regist | ListingState::Reprice)
    }

    /// Native: `CUnmannedTraderRegistItemInfo::GetLeftSec` (`.c:372323`).
    fn left_sec(&self, now: u32) -> u32 {
        self.m_tStartTime
            .saturating_add(3_600 * u32::from(self.m_bySellTurm))
            .saturating_sub(now)
    }

    fn is_item(&self, item: &_STORAGE_LIST_db_con) -> bool {
        item.m_bLoad
            && item.m_byTableCode == self.m_byTableCode
            && item.m_wItemIndex == self.m_wItemIndex
    }
}

#[derive(Debug, Clone, Default)]
pub struct CUnmannedTraderController {
    pub m_Listings: BTreeMap<u32, AuctionListing>,
    pub m_dwLastRegistSerial: u32,
    /// Version of each `(division, class)`; a missing entry is the native start value 1.
    m_Versions: HashMap<(u8, u8), u32>,
}

impl CUnmannedTraderController {
    pub fn new() -> Self {
        Self::default()
    }

    /// Native: `CUnmannedTraderGroupItemInfoTable::GetVersion` (`.c:372750`).
    pub fn version(&self, division: u8, class: u8) -> u32 {
        self.m_Versions.get(&(division, class)).copied().unwrap_or(1)
    }

    fn raise_version(&mut self, group: TraderGroup) {
        let version = self
            .m_Versions
            .entry((group.division, group.class))
            .or_insert(1);
        *version = version.wrapping_add(1);
    }

    fn owned_by(&self, serial: u32) -> impl Iterator<Item = &AuctionListing> {
        self.m_Listings.values().filter(move |l| l.m_dwOwner == serial)
    }

    fn remove(&mut self, regist: u32) -> Option<AuctionListing> {
        self.m_Listings.remove(&regist)
    }
}

impl CPlayer {
    fn listed_item(&self, listing: &AuctionListing) -> Option<usize> {
        let place = self.m_dbInven.find_by_serial(listing.m_wItemSerial)?;
        listing
            .is_item(&self.m_dbInven.m_pStorageList[place])
            .then_some(place)
    }

    fn lock_bag_item(&mut self, serial: u16, lock: bool) {
        if let Some(place) = self.m_dbInven.find_by_serial(serial) {
            self.m_dbInven.m_pStorageList[place].m_bLock = lock;
        }
    }
}

impl CMainThread {
    fn trader_send(out: &mut Vec<ClientGateCommand>, slot: u16, frame: RfFrame) {
        out.push(ClientGateCommand::SendFrame { slot, frame });
    }

    /// Checks of `CNetworkEX::ATrade*Request` (`.c:198606`-`.c:198830`).
    fn trader_user(&self, slot: u16, must_live: bool) -> Option<usize> {
        let idx = usize::from(slot);
        let p = self.players.get(idx).filter(|_| idx < MAX_PLAYER)?;
        (p.m_bLoad && p.m_bMapIn && !p.m_DTrade.m_bTrading && (p.m_bLive || !must_live))
            .then_some(idx)
    }

    /// The loaded seller, once the login notices were sent. Before that a sale has to take the
    /// way of an absent seller.
    fn online_seller(&self, serial: u32) -> Option<usize> {
        self.players
            .iter()
            .position(|p| p.m_bLoad && p.m_bTraderReady && p.m_dwAvatorSerial == serial)
    }

    /// Sales tax in percent (`TRC_AutoTrade::get_taxrate`).
    pub(crate) fn trader_tax_percent(&self, race: u8) -> u8 {
        self.m_Patriarch.tax_rate(race)
    }

    /// Part of every fee and tax that goes to the patriarch: 75 % (50 % when another race holds
    /// the chip war) goes to the race that holds it, half of that to its patriarch (`.c:367625`).
    /// The honour guilds of the same race get their share of the whole commission.
    fn pay_trader_commission(
        &mut self,
        race: u8,
        tax: u32,
        seller: u32,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let master = self.m_HolySys.m_byMasterRace;
        let (receiver, percent) = if master > 2 {
            (race, 75)
        } else if master == race {
            (master, 75)
        } else {
            (master, 50)
        };
        let commission = u64::from(tax) * percent / 100;
        let today = LocalTime::at(zs_db::current_unix_u32()).day_number;
        self.m_Patriarch.add_commission(receiver, (commission / 2) as u32, today);
        self.pay_honor_guilds(receiver, commission as u32, seller, out);
    }

    /// Native: `CUnmannedTraderUserInfo::Load` (`.c:366946`).
    fn max_regist_count(&self, idx: usize) -> usize {
        let specialist = self
            .data_tables
            .as_deref()
            .and_then(|t| t.class_row(self.players[idx].m_wClassRecordIndex))
            .is_some_and(|row| row.m_nClass == CLASS_KIND_SPECIALIST);
        if specialist {
            10
        } else {
            5
        }
    }

    /// Native: `CUnmannedTraderUserInfo::CheckRegist` (`.c:370857`): the bag place and category
    /// of the item.
    fn check_trader_regist(
        &self,
        idx: usize,
        req: &_a_trade_reg_item_request_clzo,
    ) -> Result<(usize, TraderGroup), u8> {
        if self.played_too_long(idx as u16) {
            return Err(ERR_PLAYED_TOO_LONG);
        }
        let p = &self.players[idx];
        if req.bUseNpcLink == 0 && !self.is_near_any_store(p) {
            return Err(ERR_FAR_FROM_STORE);
        }
        if self.users[idx].m_byUserDgr != 0 {
            return Err(ERR_STAFF_ACCOUNT);
        }
        let place = p
            .m_dbInven
            .find_by_serial(req.wItemSerial)
            .ok_or(ERR_NOT_FOUND)?;
        let item = &p.m_dbInven.m_pStorageList[place];
        if item.m_bLock {
            return Err(ERR_LOCKED);
        }
        let running = self
            .m_AuctionMgr
            .owned_by(p.m_dwAvatorSerial)
            .filter(|l| l.is_regist())
            .count();
        if running >= self.max_regist_count(idx) {
            return Err(ERR_FULL_LIST);
        }
        if item.m_byCsMethod != 0 {
            return Err(ERR_CASH_ITEM);
        }
        if req.dwPrice / FEE_DIVISOR > p.m_dwDalant {
            return Err(ERR_LOW_MONEY);
        }
        if req.dwPrice > MAX_PRICE {
            return Err(ERR_PRICE);
        }
        if item.m_byTableCode != req.byItemTableCode || item.m_wItemIndex != req.wItemIndex {
            return Err(ERR_WRONG_ITEM);
        }
        let tables = self.data_tables.as_deref().ok_or(ERR_NOT_TRADEABLE)?;
        if !tables.IsExchangeItem(item.m_byTableCode, item.m_wItemIndex) {
            return Err(ERR_NOT_TRADEABLE);
        }
        if IsOverLapItem(item.m_byTableCode) {
            let amount = u64::from(req.byAmount);
            if amount > item.m_dwDur {
                return Err(ERR_AMOUNT);
            }
            if amount == 0 {
                return Err(ERR_WRONG_ITEM);
            }
            let room = p.m_dbInven.GetIndexEmptyCon(p.active_inven_capacity());
            if amount < item.m_dwDur && room.is_none() {
                return Err(ERR_NO_ROOM_TO_SPLIT);
            }
        }
        if item.m_byTableCode == 15 && tables.force_item_level(item.m_wItemIndex).is_none() {
            return Err(ERR_FORCE_ITEM);
        }
        let group = tables
            .trader_groups
            .group_of(tables, item.m_byTableCode, item.m_wItemIndex)
            .ok_or(ERR_NOT_TRADEABLE)?;
        Ok((place, group))
    }

    /// `[30, 3]` -> `[30, 28]` or `[30, 29]`. Native: `CUnmannedTraderUserInfo::Regist`
    /// (`.c:367058`), `RegistItem` (`.c:370949`) and `CompleteRegist` (`.c:367507`).
    pub fn pc_ATradeRegItemRequest(
        &mut self,
        slot: u16,
        req: &_a_trade_reg_item_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(idx) = self.trader_user(slot, true) else {
            return;
        };
        if req.byItemTableCode >= 37 || req.byAmount > 99 {
            return;
        }
        let fee = req.dwPrice / FEE_DIVISOR;
        let checked = self.check_trader_regist(idx, req);
        let (place, group) = match checked {
            Ok(found) => found,
            Err(byRet) => {
                let dwRetParam1 = if byRet == ERR_FULL_LIST { 0 } else { u32::MAX };
                let frame = _unmannedtrader_regist_item_error_result_zocl {
                    byRet,
                    wItemSerial: req.wItemSerial,
                    dwRetParam1,
                };
                return Self::trader_send(gate_out, slot, frame.encode());
            }
        };

        let p = &mut self.players[idx];
        let mut item = p.m_dbInven.m_pStorageList[place].clone();
        let amount = u64::from(req.byAmount);
        let mut place = place as u8;
        let mut wSepaSerial = INVALID_ITEM_SERIAL;
        if IsOverLapItem(item.m_byTableCode) && amount < item.m_dwDur {
            // Only a part of the stack is for sale: it gets a bag place of its own.
            p.Emb_AlterDurPoint(STORAGE_POS_INVEN, place, -(amount as i64));
            item.m_dwDur = amount;
            item.m_wSerial = p.GetNewItemSerial();
            wSepaSerial = item.m_wSerial;
            let Some(new_place) = p.Emb_AddInven(item.clone()) else {
                return;
            };
            place = new_place;
        }
        p.lock_bag_item(item.m_wSerial, true);
        p.m_dwDalant -= fee;
        let byRace = p.race_index();
        let listing = AuctionListing {
            m_dwRegistSerial: self.m_AuctionMgr.m_dwLastRegistSerial.saturating_add(1),
            m_eState: ListingState::Regist,
            m_dwOwner: p.m_dwAvatorSerial,
            m_wszOwnerName: p.m_wszAvatorName.clone(),
            m_byRace: byRace,
            m_byInvenIndex: place,
            m_wItemSerial: item.m_wSerial,
            m_byTableCode: item.m_byTableCode,
            m_wItemIndex: item.m_wItemIndex,
            m_dwD: item.m_dwDur,
            m_dwU: item.m_dwLv,
            m_dwT: item.m_dwT,
            m_byLv: self.trader_item_level(&item),
            m_Group: group,
            m_dwPrice: req.dwPrice,
            m_dwTax: 0,
            m_tStartTime: zs_db::current_unix_u32(),
            m_bySellTurm: SELL_HOURS,
            m_dwOwnerDalant: self.players[idx].m_dwDalant,
            m_dwBuyer: 0,
            m_wszBuyerName: String::new(),
        };
        let frame = _unmannedtrader_regist_item_success_result_zocl {
            wItemSerial: req.wItemSerial,
            dwPrice: listing.m_dwPrice,
            dwRegedSerial: listing.m_dwRegistSerial,
            dwListIndex: group.list_index,
            dwTax: fee,
            dwLeftDalant: self.players[idx].m_dwDalant,
            wSepaSerial,
            bySepaAmount: req.byAmount,
        };
        Self::trader_send(gate_out, slot, frame.encode());
        self.m_AuctionMgr.m_dwLastRegistSerial = listing.m_dwRegistSerial;
        self.m_AuctionMgr
            .m_Listings
            .insert(listing.m_dwRegistSerial, listing);
        self.m_AuctionMgr.raise_version(group);
        let seller = self.players[idx].m_dwAvatorSerial;
        self.pay_trader_commission(byRace, fee, seller, gate_out);
    }

    /// Level the search sorts by (`.c:371031`).
    fn trader_item_level(&self, item: &_STORAGE_LIST_db_con) -> u8 {
        let Some(tables) = self.data_tables.as_deref() else {
            return 1;
        };
        let level = if item.m_byTableCode == 15 {
            tables.force_item_level(item.m_wItemIndex).unwrap_or(0)
        } else {
            tables.GetItemEquipLevel(item.m_byTableCode, item.m_wItemIndex)
        };
        level.clamp(0, 255) as u8
    }

    /// The running listing a price change or a cancellation is about
    /// (`.c:371212`, `.c:371369`).
    fn check_own_listing(&self, idx: usize, item_serial: u16, regist: u32) -> Result<(), u8> {
        let p = &self.players[idx];
        if p.m_dbInven.find_by_serial(item_serial).is_none() {
            return Err(ERR_NOT_LISTED);
        }
        if regist == 0 {
            return Err(ERR_NO_SERIAL);
        }
        let listing = self
            .m_AuctionMgr
            .m_Listings
            .get(&regist)
            .filter(|l| l.m_dwOwner == p.m_dwAvatorSerial && l.is_regist())
            .ok_or(ERR_NOT_LISTED)?;
        if listing.m_wItemSerial != item_serial {
            return Err(ERR_SERIAL_MISMATCH);
        }
        Ok(())
    }

    /// `[30, 9]` -> `[30, 10]`. Native: `CUnmannedTraderUserInfo::ModifyPrice` (`.c:367119`) and
    /// `CompleteReprice` (`.c:367764`).
    pub fn pc_ATradeAdjustPriceRequest(
        &mut self,
        slot: u16,
        req: &_a_trade_adjust_price_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(idx) = self.trader_user(slot, false) else {
            return;
        };
        let fee = req.dwNewPrice / FEE_DIVISOR;
        let checked = if self.played_too_long(slot) {
            Err(ERR_PLAYED_TOO_LONG)
        } else if fee > self.players[idx].m_dwDalant {
            Err(ERR_LOW_MONEY)
        } else if req.dwNewPrice > MAX_PRICE {
            // The native server only checks this when an item is listed, which lets a price
            // change pass the limit of the whole economy.
            Err(ERR_PRICE)
        } else {
            self.check_own_listing(idx, req.wItemSerial, req.dwRegistSerial)
        };
        let mut reply = _a_trade_adjust_price_result_zocl::default();
        if let Err(code) = checked {
            reply.byRetCode = code;
            return Self::trader_send(gate_out, slot, reply.encode());
        }
        let Some(listing) = self.m_AuctionMgr.m_Listings.get_mut(&req.dwRegistSerial) else {
            return;
        };
        listing.m_dwPrice = req.dwNewPrice;
        listing.m_eState = ListingState::Reprice;
        let group = listing.m_Group;
        self.m_AuctionMgr.raise_version(group);
        let p = &mut self.players[idx];
        p.m_dwDalant -= fee;
        reply = _a_trade_adjust_price_result_zocl {
            byRetCode: 0,
            dwLeftDalant: p.m_dwDalant,
            dwTax: fee,
            wItemSerial: req.wItemSerial,
            dwNewPrice: req.dwNewPrice,
            dwRegistSerial: req.dwRegistSerial,
        };
        Self::trader_send(gate_out, slot, reply.encode());
    }

    /// `[30, 11]` -> `[30, 12]`. Native: `CUnmannedTraderUserInfo::CancelRegist` (`.c:367173`)
    /// and `CompleteCancelRegist` (`.c:367868`).
    pub fn pc_ATradeClearItemRequest(
        &mut self,
        slot: u16,
        req: &_a_trade_clear_item_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(idx) = self.trader_user(slot, false) else {
            return;
        };
        let mut reply = _a_trade_clear_item_result_zocl::default();
        if let Err(code) = self.check_own_listing(idx, req.wItemSerial, req.dwRegistSerial) {
            reply.byRetCode = code;
            return Self::trader_send(gate_out, slot, reply.encode());
        }
        if let Some(listing) = self.m_AuctionMgr.remove(req.dwRegistSerial) {
            self.players[idx].lock_bag_item(listing.m_wItemSerial, false);
            self.m_AuctionMgr.raise_version(listing.m_Group);
        }
        reply.wItemSerial = req.wItemSerial;
        reply.dwRegistSerial = req.dwRegistSerial;
        Self::trader_send(gate_out, slot, reply.encode());
    }

    /// `[30, 23]` -> `[30, 24]`. Native: `TRC_AutoTrade::sendmsg_taxrate` (`.c:309300`).
    pub fn pc_ATradeTaxRateRequest(&self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let Some(idx) = self.trader_user(slot, true) else {
            return;
        };
        // The guild that owns the first settlement owns the market (`.c:309300`).
        let race = self.players[idx].race_index();
        let owner = self.settlement_owner(race, 0);
        let frame = _atrade_taxrate_result_zocl {
            byTaxRate: self.trader_tax_percent(race),
            dwEmblemBack: owner.map_or(NO_EMBLEM, |g| g.m_dwEmblemBack),
            dwEmblemMark: owner.map_or(NO_EMBLEM, |g| g.m_dwEmblemMark),
            wszGuildName: owner.map_or_else(String::new, |g| g.m_wszName.clone()),
        };
        Self::trader_send(gate_out, slot, frame.encode());
    }

    /// `[30, 32]` -> `[30, 33]`. Native: `CUnmannedTraderUserInfo::Search` (`.c:367273`) and
    /// `CUnmannedTraderController::SelectSearchList` (`.c:364746`).
    pub fn pc_ATradeRegedListRequest(
        &self,
        slot: u16,
        req: &_unmannedtrader_search_list_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(idx) = self.trader_user(slot, false) else {
            return;
        };
        let reply = self.search_trader(idx, req).unwrap_or_else(|byRet| {
            _unmannedtrader_search_list_result_zocl {
                byRet,
                ..Default::default()
            }
        });
        Self::trader_send(gate_out, slot, reply.encode());
    }

    fn search_trader(
        &self,
        idx: usize,
        req: &_unmannedtrader_search_list_request_clzo,
    ) -> Result<_unmannedtrader_search_list_result_zocl, u8> {
        let p = &self.players[idx];
        if req.bUseNpcLink == 0 && !self.is_near_any_store(p) {
            return Err(ERR_FAR_FROM_STORE);
        }
        let (dwListIndex, sort) = self
            .data_tables
            .as_deref()
            .and_then(|t| {
                t.trader_groups
                    .find(req.byDivision, req.byClass, req.bySubClass, req.bySortType)
            })
            .ok_or(ERR_NOT_TRADEABLE)?;
        let dwVer = self.m_AuctionMgr.version(req.byDivision, req.byClass);
        if dwVer == req.dwVer {
            return Err(ERR_LIST_UNCHANGED);
        }
        let race = p.race_index();
        let mut rows: Vec<&AuctionListing> = self
            .m_AuctionMgr
            .m_Listings
            .values()
            .filter(|l| {
                let g = l.m_Group;
                l.is_regist()
                    && l.m_byRace == race
                    && (g.division, g.class, g.sub_class)
                        == (req.byDivision, req.byClass, req.bySubClass)
            })
            .collect();
        match sort {
            TraderSort::Serial => {}
            TraderSort::PriceAsc => rows.sort_by_key(|l| l.m_dwPrice),
            TraderSort::PriceDesc => rows.sort_by_key(|l| std::cmp::Reverse(l.m_dwPrice)),
            TraderSort::LevelAsc => rows.sort_by_key(|l| l.m_byLv),
            TraderSort::LevelDesc => rows.sort_by_key(|l| std::cmp::Reverse(l.m_byLv)),
        }
        if rows.is_empty() {
            return Err(ERR_EMPTY_CATEGORY);
        }
        let pages = rows.len().div_ceil(PAGE_ROWS);
        let page = usize::from(req.byPage);
        if page >= pages {
            return Err(ERR_PAGE);
        }
        let now = zs_db::current_unix_u32();
        Ok(_unmannedtrader_search_list_result_zocl {
            byRet: 0,
            dwListIndex,
            byDivision: req.byDivision,
            byClass: req.byClass,
            bySubClass: req.bySubClass,
            bySortType: req.bySortType,
            dwVer,
            byPage: req.byPage,
            dwMaxPage: pages as u32,
            List: rows
                .iter()
                .skip(page * PAGE_ROWS)
                .take(PAGE_ROWS)
                .map(|l| _search_entry {
                    dwRegistSerial: l.m_dwRegistSerial,
                    byTableCode: l.m_byTableCode,
                    wItemIndex: l.m_wItemIndex,
                    dwD: l.m_dwD,
                    dwU: l.m_dwU,
                    dwPrice: l.m_dwPrice,
                    dwOwner: l.m_dwOwner,
                    wszOwnerName: l.m_wszOwnerName.clone(),
                    dwLeftSec: l.left_sec(now),
                })
                .collect(),
        })
    }

    /// `[30, 30]` -> `[30, 31]`. Native: `CUnmannedTraderUserInfo::Buy` (`.c:367219`),
    /// `CUnmannedTraderController::SelectBuy` (`.c:364499`), `CompleteSelectBuyInfo`
    /// (`.c:365541`) and `CUnmannedTraderUserInfoTable::CompleteBuy` (`.c:374740`).
    pub fn pc_ATradeBuyItemRequest(
        &mut self,
        slot: u16,
        req: &_unmannedtrader_buy_item_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(idx) = self.trader_user(slot, true) else {
            return;
        };
        let num = usize::from(req.byNum);
        if num > MAX_TRADER_LIST {
            return;
        }
        let known = self
            .data_tables
            .as_deref()
            .and_then(|t| t.trader_groups.divisions.iter().find(|d| d.id == req.byDivision))
            .is_some_and(|d| d.classes.iter().any(|c| c.id == req.byClass));
        let refused = if req.bUseNpcLink == 0 && !self.is_near_any_store(&self.players[idx]) {
            Some(ERR_FAR_FROM_STORE)
        } else if !known {
            Some(ERR_NO_CATEGORY)
        } else if self.m_AuctionMgr.version(req.byDivision, req.byClass) != req.dwVer {
            Some(ERR_OLD_VERSION)
        } else {
            None
        };
        let mut reply = _unmannedtrader_buy_item_result_zocl::default();
        if let Some(code) = refused {
            reply.byRetCode = code;
            return Self::trader_send(gate_out, slot, reply.encode());
        }
        let mut bought = 0;
        for (regist, price) in &req.List[..num] {
            let entry = match self.buy_listing(idx, *regist, *price, gate_out) {
                Ok((entry, paid)) => {
                    bought += 1;
                    reply.dwPayDalant = reply.dwPayDalant.saturating_add(paid);
                    entry
                }
                Err(byRet) => _buy_result_entry {
                    byRet,
                    dwPrice: *price,
                    ..Default::default()
                },
            };
            reply.List.push(entry);
        }
        if bought < num {
            reply.byRetCode = RET_PARTLY_BOUGHT;
        }
        reply.dwLeftDalant = self.players[idx].m_dwDalant;
        Self::trader_send(gate_out, slot, reply.encode());
    }

    /// Buys one listing: the reply entry and the price without tax, which is what the native
    /// server counts as paid (`.c:375391`).
    fn buy_listing(
        &mut self,
        idx: usize,
        regist: u32,
        price: u32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> Result<(_buy_result_entry, u32), u8> {
        let buyer = &self.players[idx];
        let buyer_race = buyer.race_index();
        let listing = self
            .m_AuctionMgr
            .m_Listings
            .get(&regist)
            .cloned()
            .ok_or(ERR_NOT_FOUND)?;
        match listing.m_eState {
            ListingState::Regist | ListingState::Reprice => {}
            ListingState::SellWait => return Err(ERR_ALREADY_SOLD),
            ListingState::ClosedAway | ListingState::ClosedOnline => return Err(ERR_CLOSED),
        }
        if listing.m_byRace != buyer_race {
            return Err(ERR_OTHER_RACE);
        }
        if listing.m_dwPrice != price {
            return Err(ERR_PRICE_CHANGED);
        }
        if listing.m_dwOwner == buyer.m_dwAvatorSerial {
            return Err(ERR_OWN_ITEM);
        }
        // Staff accounts cannot list, so every seller is a normal account (`.c:365607`).
        if self.users[idx].m_byUserDgr != 0 {
            return Err(ERR_ACCOUNT_KIND);
        }
        let rate = f32::from(self.trader_tax_percent(buyer_race)) / 100.0;
        let mut tax = (price as f32 * rate) as u32;
        if price <= tax {
            tax = (price as f32 * 0.05) as u32;
        }
        let paid = price - tax;
        let seller = self.online_seller(listing.m_dwOwner);
        let seller_dalant = match seller {
            Some(s) => u64::from(self.players[s].m_dwDalant),
            // An absent seller also has the money of the sales that wait for the login.
            None => self
                .m_AuctionMgr
                .owned_by(listing.m_dwOwner)
                .filter(|l| l.m_eState == ListingState::SellWait)
                .fold(u64::from(listing.m_dwOwnerDalant), |sum, l| {
                    sum + u64::from(l.m_dwPrice - l.m_dwTax)
                }),
        };
        if seller_dalant + u64::from(paid) > u64::from(MAX_DALANT) {
            return Err(ERR_SELLER_MONEY);
        }
        let seller_place = match seller {
            Some(s) => match self.players[s].listed_item(&listing) {
                Some(place) => Some((s, place as u8)),
                None => {
                    tracing::error!(regist, owner = listing.m_dwOwner, "listed item is gone");
                    self.m_AuctionMgr.remove(regist);
                    self.m_AuctionMgr.raise_version(listing.m_Group);
                    self.send_trader_list(s as u16, gate_out);
                    return Err(ERR_SELLER_ITEM);
                }
            },
            None => None,
        };
        let buyer = &mut self.players[idx];
        if price > buyer.m_dwDalant {
            return Err(ERR_BUYER_MONEY);
        }
        let mut item = _STORAGE_LIST_db_con {
            m_bLoad: true,
            m_byTableCode: listing.m_byTableCode,
            m_wItemIndex: listing.m_wItemIndex,
            m_dwDur: listing.m_dwD,
            m_dwLv: listing.m_dwU,
            m_dwT: listing.m_dwT,
            ..Default::default()
        };
        item.m_wSerial = buyer.GetNewItemSerial();
        let entry = _buy_result_entry {
            byRet: 0,
            dwPrice: price,
            wNewItemSerial: item.m_wSerial,
            byItemTableCode: item.m_byTableCode,
            wItemIndex: item.m_wItemIndex,
            dwDur: item.m_dwDur,
            dwLv: item.m_dwLv,
        };
        buyer.Emb_AddInven(item).ok_or(ERR_BAG_FULL)?;
        buyer.m_dwDalant -= price;
        buyer.m_bSaveSoon = true;
        let (buyer_serial, buyer_name) = (buyer.m_dwAvatorSerial, buyer.m_wszAvatorName.clone());

        if let Some((s, place)) = seller_place {
            let paid = self.earned(s as u16, paid);
            let p = &mut self.players[s];
            p.Emb_DelStorage(STORAGE_POS_INVEN, place);
            p.m_dwDalant += paid;
            let frame = _a_trade_sell_inform_zocl {
                wItemSerial: listing.m_wItemSerial,
                dwAddDalant: paid,
                dwTaxDalant: tax,
                dwTotalDalant: p.m_dwDalant,
            };
            Self::trader_send(gate_out, s as u16, frame.encode());
            self.m_AuctionMgr.remove(regist);
        } else if let Some(l) = self.m_AuctionMgr.m_Listings.get_mut(&regist) {
            l.m_eState = ListingState::SellWait;
            l.m_dwTax = tax;
            l.m_dwBuyer = buyer_serial;
            l.m_wszBuyerName = buyer_name;
        }
        tracing::info!(
            regist,
            seller = listing.m_dwOwner,
            buyer = buyer_serial,
            price,
            tax,
            "auction sale"
        );
        self.m_AuctionMgr.raise_version(listing.m_Group);
        self.pay_trader_commission(buyer_race, tax, listing.m_dwOwner, gate_out);
        Ok((entry, paid))
    }

    /// `[30, 34]` -> `[30, 37]`: the answer to expired listings. This server version never
    /// lists an item again (`CheckReRegist` always returns 99, `.c:371652`), so every answer
    /// gives the item back; the player then lists it anew.
    pub fn pc_ATradeReRegistRequest(
        &mut self,
        slot: u16,
        req: &_unmannedtrader_re_regist_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(idx) = self.trader_user(slot, false) else {
            return;
        };
        let num = usize::from(req.byRegedNum);
        if num == 0 || num > MAX_TRADER_LIST {
            return;
        }
        let owner = self.players[idx].m_dwAvatorSerial;
        let mut List = Vec::with_capacity(num);
        for e in &req.List[..num] {
            let closed = self
                .m_AuctionMgr
                .m_Listings
                .get(&e.dwRegistSerial)
                .filter(|l| l.m_dwOwner == owner)
                .map(|l| {
                    matches!(l.m_eState, ListingState::ClosedAway | ListingState::ClosedOnline)
                        && l.m_wItemSerial == e.wItemSerial
                });
            // The native server unlocks the item even when the listing still runs; the buyer
            // would then pay for an item that can already be gone.
            let byRet = match closed {
                None => ERR_NOT_FOUND,
                Some(false) => ERR_NOT_CLOSED,
                Some(true) => {
                    self.m_AuctionMgr.remove(e.dwRegistSerial);
                    self.players[idx].lock_bag_item(e.wItemSerial, false);
                    if e.bRegist {
                        ERR_NO_REREGISTER
                    } else {
                        0
                    }
                }
            };
            List.push(_re_regist_result_entry {
                byRet,
                bRegist: e.bRegist,
                wItemSerial: e.wItemSerial,
                dwPrice: e.dwPrice,
                dwRegedSerial: e.dwRegistSerial,
                dwListIndex: 0,
                dwTax: 0,
            });
        }
        let frame = _unmannedtrader_re_regist_result_zocl {
            dwLeftDalant: self.players[idx].m_dwDalant,
            List,
        };
        Self::trader_send(gate_out, slot, frame.encode());
    }

    /// Finds the listed items of a player in the bag and locks them. Called after
    /// `CPlayer::Load` and again when the item serials have been given out for the session.
    /// Native: `CUnmannedTraderRegistItemInfo::Set` (`.c:366439`).
    pub(crate) fn trader_find_items(&mut self, slot: u16) {
        let p = &mut self.players[usize::from(slot)];
        let mut damaged = Vec::new();
        for l in self.m_AuctionMgr.m_Listings.values_mut() {
            if l.m_dwOwner != p.m_dwAvatorSerial {
                continue;
            }
            let item = p
                .m_dbInven
                .m_pStorageList
                .get_mut(usize::from(l.m_byInvenIndex))
                .filter(|item| l.is_item(item));
            match item {
                Some(item) => {
                    l.m_wItemSerial = item.m_wSerial;
                    item.m_bLock = l.is_regist();
                }
                None => damaged.push(l.m_dwRegistSerial),
            }
        }
        for regist in damaged {
            tracing::error!(regist, owner = p.m_dwAvatorSerial, "listed item is not in the bag");
            self.m_AuctionMgr.remove(regist);
        }
    }

    /// The first entry into the world after a login: pays the sales, tells about ended listings.
    /// Native: `CUnmannedTraderUserInfo::CompleteCreate` (`.c:366978`).
    pub(crate) fn trader_complete_create(
        &mut self,
        slot: u16,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if std::mem::replace(&mut self.players[idx].m_bTraderReady, true) {
            return;
        }
        self.trader_find_items(slot);
        self.send_trader_list(slot, gate_out);
        let owner = self.players[idx].m_dwAvatorSerial;
        let of_state = |state| -> Vec<AuctionListing> {
            self.m_AuctionMgr
                .owned_by(owner)
                .filter(|l| l.m_eState == state)
                .take(MAX_TRADER_LIST)
                .cloned()
                .collect()
        };
        let sold = of_state(ListingState::SellWait);
        let closed = of_state(ListingState::ClosedAway);

        let time = self.play_time_rate(slot);
        let p = &mut self.players[idx];
        let mut List = Vec::with_capacity(sold.len());
        for l in &sold {
            let paid = l.m_dwPrice - l.m_dwTax;
            if u64::from(p.m_dwDalant) + u64::from(paid) > u64::from(MAX_DALANT) {
                // The native server deletes the item and drops the money (`.c:366640`). The sale
                // is checked against the limit, so this needs a full purse from other income:
                // keep the sale waiting instead.
                continue;
            }
            p.m_dwDalant += (f64::from(paid) * time) as u32;
            p.Emb_DelStorage(STORAGE_POS_INVEN, l.m_byInvenIndex);
            List.push((l.m_wItemSerial, paid, l.m_dwTax));
            self.m_AuctionMgr.remove(l.m_dwRegistSerial);
        }
        let frame = _unmannedtrader_Sell_Wait_item_inform_zocl {
            dwCurInvenDalant: p.m_dwDalant,
            List,
        };
        Self::trader_send(gate_out, slot, frame.encode());

        if !closed.is_empty() {
            let List = closed
                .iter()
                .map(|l| (l.m_wItemSerial, l.m_dwRegistSerial, l.m_dwPrice))
                .collect();
            let frame = _unmannedtrader_continue_item_inform_zocl { List };
            Self::trader_send(gate_out, slot, frame.encode());
        }
        Self::trader_send(gate_out, slot, taxrate_inform_frame());
    }

    /// `[30, 25]`. Native: `CUnmannedTraderUserInfo::NotifyRegistItem` (`.c:370271`).
    fn send_trader_list(&self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let owner = self.players[usize::from(slot)].m_dwAvatorSerial;
        let now = zs_db::current_unix_u32();
        let List = self
            .m_AuctionMgr
            .owned_by(owner)
            .filter(|l| l.is_regist())
            .map(|l| _regist_item_entry {
                bWaitingRegister: false,
                wItemSerial: l.m_wItemSerial,
                dwRegistSerial: l.m_dwRegistSerial,
                dwPrice: l.m_dwPrice,
                dwLeftSec: l.left_sec(now),
                dwListIndex: l.m_Group.list_index,
            })
            .collect();
        let frame = _unmannedtrader_Regist_item_inform_zocl { List };
        Self::trader_send(gate_out, slot, frame.encode());
    }

    /// Remembers the purse of a seller who leaves (`dwDalant` of `pSelect_utsellinfo`), and
    /// gives back expired items that got no answer.
    pub(crate) fn trader_logout(&mut self, idx: usize) {
        let p = &self.players[idx];
        for l in self.m_AuctionMgr.m_Listings.values_mut() {
            if l.m_dwOwner == p.m_dwAvatorSerial {
                l.m_dwOwnerDalant = p.m_dwDalant;
                if l.m_eState == ListingState::ClosedOnline {
                    l.m_eState = ListingState::ClosedAway;
                }
            }
        }
    }

    /// Closes the listings whose 72 hours are over. Native: `CUnmannedTraderScheduler` and
    /// `CUnmannedTraderUserInfo::CompleteTimeOutClear` (`.c:368609`).
    pub(crate) fn tick_trader(&mut self, now: u32, gate_out: &mut Vec<ClientGateCommand>) {
        let expired: Vec<(u32, u32)> = self
            .m_AuctionMgr
            .m_Listings
            .values()
            .filter(|l| l.is_regist() && l.left_sec(now) == 0)
            .map(|l| (l.m_dwRegistSerial, l.m_dwOwner))
            .collect();
        for (regist, owner) in expired {
            let seller = self.online_seller(owner);
            let Some(l) = self.m_AuctionMgr.m_Listings.get_mut(&regist) else {
                continue;
            };
            let group = l.m_Group;
            l.m_eState = ListingState::ClosedAway;
            if let Some(s) = seller {
                l.m_eState = ListingState::ClosedOnline;
                let frame = _unmannedtrader_close_item_inform_zocl {
                    wItemSerial: l.m_wItemSerial,
                    dwRegistSerial: regist,
                    dwPrice: l.m_dwPrice,
                };
                Self::trader_send(gate_out, s as u16, frame.encode());
            }
            self.m_AuctionMgr.raise_version(group);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::test_support::{bodies, fighter, flat_world, live_tables};
    use zs_protocol::WireMode;

    const NPC_LINK: i32 = 1;

    /// Seller in place 0, buyer in place 1, both Cora, both with money.
    fn market() -> Option<CMainThread> {
        let mut sim = flat_world(WireMode::Vanilla415, Some(live_tables()?));
        for (slot, serial) in [(0u16, 200u32), (1, 201)] {
            fighter(&mut sim, slot, 2, serial, [0.0; 3]);
            let p = &mut sim.players[usize::from(slot)];
            p.m_dwDalant = 1_000_000;
            p.m_bTraderReady = true;
        }
        Some(sim)
    }

    /// Any tradeable item of a table that the trader takes.
    fn sellable(sim: &CMainThread, table: u8) -> (u16, TraderGroup) {
        let t = sim.data_tables.as_deref().unwrap();
        (0..t.m_tblItemData[usize::from(table)].record_count() as u16)
            .filter(|&i| t.IsExchangeItem(table, i))
            .find_map(|i| Some((i, t.trader_groups.group_of(t, table, i)?)))
            .unwrap()
    }

    fn give(sim: &mut CMainThread, slot: usize, table: u8, index: u16, dur: u64) -> u16 {
        let p = &mut sim.players[slot];
        let serial = p.GetNewItemSerial();
        let item = _STORAGE_LIST_db_con {
            m_byTableCode: table,
            m_wItemIndex: index,
            m_dwDur: dur,
            m_dwLv: 0x0FFF_FFFF,
            m_wSerial: serial,
            ..Default::default()
        };
        p.Emb_AddInven(item).unwrap();
        serial
    }

    fn regist(
        sim: &mut CMainThread,
        serial: u16,
        table: u8,
        index: u16,
        amount: u8,
        price: u32,
    ) -> Vec<ClientGateCommand> {
        let mut out = Vec::new();
        let req = _a_trade_reg_item_request_clzo {
            wItemSerial: serial,
            byAmount: amount,
            byItemTableCode: table,
            wItemIndex: index,
            dwPrice: price,
            bUseNpcLink: NPC_LINK,
            ..Default::default()
        };
        sim.pc_ATradeRegItemRequest(0, &req, &mut out);
        out
    }

    fn buy(sim: &mut CMainThread, group: TraderGroup, list: &[(u32, u32)]) -> Vec<ClientGateCommand> {
        let mut out = Vec::new();
        let mut req = _unmannedtrader_buy_item_request_clzo {
            byDivision: group.division,
            byClass: group.class,
            bySubClass: group.sub_class,
            dwVer: sim.m_AuctionMgr.version(group.division, group.class),
            byNum: list.len() as u8,
            bUseNpcLink: NPC_LINK,
            ..Default::default()
        };
        req.List[..list.len()].copy_from_slice(list);
        sim.pc_ATradeBuyItemRequest(1, &req, &mut out);
        out
    }

    #[test]
    fn live_rf_bin_a_sale_to_an_online_seller_if_present() {
        let Some(mut sim) = market() else { return };
        let (index, group) = sellable(&sim, 6);
        let serial = give(&mut sim, 0, 6, index, 1);
        let out = regist(&mut sim, serial, 6, index, 1, 100_000);
        let got = bodies(&out, 0, (30, 28));
        assert_eq!(got.len(), 1);
        assert_eq!(got[0].len(), 25);
        assert_eq!(got[0][22..24], [0xFF, 0xFF], "the whole item is listed");
        assert_eq!(sim.players[0].m_dwDalant, 999_900, "fee of a thousandth");
        let place = sim.players[0].m_dbInven.find_by_serial(serial).unwrap();
        assert!(sim.players[0].m_dbInven.m_pStorageList[place].m_bLock);

        // The page shows it; asking again with the same version answers "unchanged".
        let mut search = _unmannedtrader_search_list_request_clzo {
            byDivision: group.division,
            byClass: group.class,
            bySubClass: group.sub_class,
            bUseNpcLink: NPC_LINK,
            ..Default::default()
        };
        let mut out = Vec::new();
        sim.pc_ATradeRegedListRequest(1, &search, &mut out);
        let page = &bodies(&out, 1, (30, 33))[0];
        assert_eq!((page.len(), page[0], page[18]), (499, 0, 1));
        search.dwVer = u32::from_le_bytes([page[9], page[10], page[11], page[12]]);
        out.clear();
        sim.pc_ATradeRegedListRequest(1, &search, &mut out);
        assert_eq!(bodies(&out, 1, (30, 33))[0][0], ERR_LIST_UNCHANGED);

        let out = buy(&mut sim, group, &[(1, 99_999)]);
        assert_eq!(bodies(&out, 1, (30, 31))[0][10], ERR_PRICE_CHANGED);
        let out = buy(&mut sim, group, &[(1, 100_000)]);
        let got = &bodies(&out, 1, (30, 31))[0];
        assert_eq!((got[0], got.len()), (0, 32));
        assert_eq!(sim.players[1].m_dwDalant, 900_000);
        assert_eq!(sim.players[0].m_dwDalant, 999_900 + 95_000, "5 % tax");
        assert_eq!(bodies(&out, 0, (30, 9))[0].len(), 14);
        assert!(sim.players[0].m_dbInven.find_by_serial(serial).is_none());
        assert!(sim.m_AuctionMgr.m_Listings.is_empty());
        assert!(sim.players[1].m_dbInven.m_pStorageList.iter().any(|i| i.m_bLoad && !i.m_bLock));
        assert_eq!(bodies(&buy(&mut sim, group, &[(1, 100_000)]), 1, (30, 31))[0][10], ERR_NOT_FOUND);
    }

    #[test]
    fn live_rf_bin_an_absent_seller_is_paid_at_login_if_present() {
        let Some(mut sim) = market() else { return };
        let (index, group) = sellable(&sim, 6);
        let serial = give(&mut sim, 0, 6, index, 1);
        regist(&mut sim, serial, 6, index, 1, 100_000);
        sim.trader_logout(0);
        let mut rec = sim.players[0].to_character_record(1, "seller");
        rec.slot_index = 0;
        sim.players[0].Reset();
        buy(&mut sim, group, &[(1, 100_000)]);
        assert_eq!(sim.players[1].m_dwDalant, 900_000);

        let tables = sim.data_tables.clone();
        let maps = std::mem::take(&mut sim.maps);
        sim.players[0].Load(&rec, tables.as_deref(), &maps);
        sim.maps = maps;
        let mut out = Vec::new();
        sim.trader_find_items(0);
        sim.trader_complete_create(0, &mut out);
        sim.trader_complete_create(0, &mut out);
        let sold = bodies(&out, 0, (30, 26));
        assert_eq!((sold.len(), sold[0].len()), (1, 23), "sent once per login");
        assert_eq!(bodies(&out, 0, (30, 25)), [vec![0]]);
        assert_eq!(bodies(&out, 0, (30, 39)), [vec![1]]);
        assert_eq!(sim.players[0].m_dwDalant, 999_900 + 95_000);
        assert!(!sim.players[0].m_dbInven.m_pStorageList.iter().any(|i| i.m_bLoad));
        assert!(sim.m_AuctionMgr.m_Listings.is_empty());
    }

    #[test]
    fn live_rf_bin_split_reprice_cancel_and_expiry_if_present() {
        let Some(mut sim) = market() else { return };
        let (index, group) = sellable(&sim, 13);
        let serial = give(&mut sim, 0, 13, index, 50);
        assert_eq!(
            bodies(&regist(&mut sim, serial, 13, index, 51, 5_000), 0, (30, 29))[0][0],
            ERR_AMOUNT
        );
        let out = regist(&mut sim, serial, 13, index, 20, 5_000);
        let got = &bodies(&out, 0, (30, 28))[0];
        let split = u16::from_le_bytes([got[22], got[23]]);
        assert_eq!((split != serial, got[24]), (true, 20));
        let amount = |sim: &CMainThread, serial| {
            let bag = &sim.players[0].m_dbInven;
            let item = &bag.m_pStorageList[bag.find_by_serial(serial).unwrap()];
            (item.m_dwDur, item.m_bLock)
        };
        assert_eq!((amount(&sim, serial), amount(&sim, split)), ((30, false), (20, true)));

        let mut out = Vec::new();
        let req = _a_trade_adjust_price_request_clzo {
            wItemSerial: split,
            dwNewPrice: 8_000,
            dwRegistSerial: 1,
            ..Default::default()
        };
        sim.pc_ATradeAdjustPriceRequest(0, &req, &mut out);
        assert_eq!(bodies(&out, 0, (30, 10))[0].len(), 20);
        assert_eq!(sim.players[0].m_dwDalant, 1_000_000 - 5 - 8);
        assert_eq!(sim.m_AuctionMgr.m_Listings[&1].m_dwPrice, 8_000);

        let clear = |sim: &mut CMainThread, serial, regist| {
            let mut out = Vec::new();
            let req = _a_trade_clear_item_request_clzo {
                byStoreIndex: 0,
                wItemSerial: serial,
                dwRegistSerial: regist,
            };
            sim.pc_ATradeClearItemRequest(0, &req, &mut out);
            bodies(&out, 0, (30, 12))[0][0]
        };
        assert_eq!(clear(&mut sim, serial, 1), ERR_SERIAL_MISMATCH);
        assert_eq!(clear(&mut sim, split, 1), 0);
        assert!(!amount(&sim, split).1);
        assert_eq!(clear(&mut sim, split, 1), ERR_NOT_LISTED);

        // 72 hours later the listing closes and the item waits for the answer.
        regist(&mut sim, split, 13, index, 20, 5_000);
        let start = sim.m_AuctionMgr.m_Listings[&2].m_tStartTime;
        let mut out = Vec::new();
        sim.tick_trader(start + 72 * 3_600 - 1, &mut out);
        assert!(out.is_empty());
        sim.tick_trader(start + 72 * 3_600, &mut out);
        assert_eq!(bodies(&out, 0, (30, 27))[0].len(), 11);
        assert!(amount(&sim, split).1);
        assert_eq!(bodies(&buy(&mut sim, group, &[(2, 5_000)]), 1, (30, 31))[0][10], ERR_CLOSED);
        let mut req = _unmannedtrader_re_regist_request_clzo {
            byRegedNum: 1,
            ..Default::default()
        };
        req.List[0] = _re_regist_entry {
            wItemSerial: split,
            dwRegistSerial: 2,
            ..Default::default()
        };
        out.clear();
        sim.pc_ATradeReRegistRequest(0, &req, &mut out);
        let got = &bodies(&out, 0, (30, 37))[0];
        assert_eq!((got.len(), got[5]), (25, 0));
        assert!(!amount(&sim, split).1);
    }

    #[test]
    fn live_rf_bin_normal_players_list_five_items_if_present() {
        let Some(mut sim) = market() else { return };
        let (index, _) = sellable(&sim, 6);
        for i in 0..6 {
            let serial = give(&mut sim, 0, 6, index, 1);
            let out = regist(&mut sim, serial, 6, index, 1, 1_000);
            assert_eq!(bodies(&out, 0, (30, 28)).len(), usize::from(i < 5));
        }
        sim.users[0].m_byUserDgr = 4;
        let serial = give(&mut sim, 0, 6, index, 1);
        let out = regist(&mut sim, serial, 6, index, 1, 1_000);
        assert_eq!(bodies(&out, 0, (30, 29))[0][0], ERR_STAFF_ACCOUNT);
    }
}
