//! Buying from and selling to NPC stores.
//!
//! Native: `CItemStore` (`.c:255880-256680`), `CItemStoreManager::Loop` (`.c:362770`) and
//! `CPlayer::pc_BuyItemStore` / `pc_SellItemStore` (`.c:112909-113583`).

use zs_data::m4_tables::IsOverLapItem;
use zs_protocol::item_wire::{
    _buy_store_failure_zocl, _buy_store_request_clzo, _buy_store_success_zocl,
    _buy_store_success_zocl_list, _limit_item_num_info_zocl, _limit_item_num_info_zocl_item,
    _sell_store_request_clzo, _sell_store_result_zocl,
};

use crate::effect_param::have;
use crate::inventory::{
    INVALID_ITEM_SERIAL, MAX_FORCE_SLOTS, MAX_OVERLAP_STACK, STORAGE_POS_ANIMUS,
    STORAGE_POS_EMBELLISH, STORAGE_POS_EQUIP, STORAGE_POS_FORCE, STORAGE_POS_INVEN,
    _STORAGE_LIST_db_con,
};
use crate::store_and_trunk::{dist3, CItemStore, MAX_DALANT, MAX_GOLD, MAX_STORE_DIST};
use crate::{CMainThread, CPlayer, ClientGateCommand};

const TABLE_ORE: u8 = 17;
const TABLE_TRAP: u8 = 26;
const TABLE_TICKET: u8 = 28;
const TABLE_BOX: u8 = 31;
/// `m_nStore_trade` of the store for transport ship tickets.
const TRADE_TICKETS: i32 = 18;
/// Only the race leader can buy it, once after each war.
const LEADER_BOX: &str = "bxgol01";

/// `IsAbrItem` (`.c:45352`): items whose price falls with their durability.
fn IsAbrItem(table_code: u8) -> bool {
    matches!(table_code, 10 | 11 | 16 | 19 | 25 | 27)
}

/// The cost of an order in each kind of money.
#[derive(Debug, Clone, Copy, Default)]
struct Cost {
    dalant: u64,
    gold: u64,
    pvp_cash: u64,
    points: [u64; 3],
}

impl CItemStore {
    /// Whether limited goods are filled up again now (`Loop` and `SetLimitItemInitTime`,
    /// `.c:256640`): after full days, at midnight.
    fn refill(&mut self, now: i64) -> bool {
        if self.m_limits.is_empty() || now < self.m_tLimitInit {
            return false;
        }
        let days = self.m_nLimitMinutes / (24 * 60);
        self.m_tLimitInit = if days > 0 {
            crate::clock::midnight_after(now, days as u32)
        } else {
            now + i64::from(self.m_nLimitMinutes.max(1)) * 60
        };
        self.m_limits.clone_from(&self.m_limits_full);
        true
    }

    fn limits_frame(&self) -> _limit_item_num_info_zocl {
        _limit_item_num_info_zocl {
            dwStoreIndex: self.m_dwStoreIndex,
            LimitItemInfo: self
                .m_limits
                .iter()
                .enumerate()
                .map(|(i, left)| _limit_item_num_info_zocl_item {
                    dwLimitItemIndex: i as u32,
                    wLimitNum: *left as u16,
                })
                .collect(),
        }
    }
}

impl CPlayer {
    /// `100 * (int)have(1)` (`.c:102712`).
    fn discount_shown(&self) -> u8 {
        (100 * self.m_EP.have(have::STORE_DISCOUNT) as i32) as u8
    }

    /// A discount in 1/10000: the common one and the one for buying or selling.
    fn store_discount(&self, own: usize) -> u64 {
        let rate = self.m_EP.have(have::STORE_DISCOUNT) + self.m_EP.have(own);
        (rate.clamp(0.0, 1.0) * 10_000.0) as u64
    }
}

impl CMainThread {
    /// Tickets of the transport ship are limited (`GetLeftTicketIncludeReserNum`, `.c:113092`).
    /// Once per second: limited goods come back at midnight.
    pub(crate) fn refill_stores(&mut self, now: u32) {
        for store in &mut self.m_Stores {
            store.refill(i64::from(now));
        }
    }

    /// Native: `CPlayer::pc_LimitItemNumRequest` @ `0x1400B10B0` (`.c:113888-113952`): the client
    /// asks when a store opens, `[12, 17]` -> `[12, 18]`.
    pub fn pc_LimitItemNumRequest(
        &self,
        slot: u16,
        dw_store_index: u32,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(player) = self.players.get(usize::from(slot)).filter(|p| p.m_bLoad) else {
            return;
        };
        let store = self.m_Stores.iter().find(|s| s.m_dwStoreIndex == dw_store_index);
        let answer = match store.filter(|s| s.m_wMapIndex == player.m_wMapIndex) {
            Some(store) => store.limits_frame(),
            None => _limit_item_num_info_zocl {
                dwStoreIndex: dw_store_index,
                LimitItemInfo: Vec::new(),
            },
        };
        out.push(Self::frame_for_slot(slot, answer.encode()));
    }

    /// Map, race and distance: errors 1, 2 and 3.
    fn check_store(&self, slot: u16, store: u32, by_link: bool) -> Result<usize, u8> {
        let p = &self.players[usize::from(slot)];
        let at = self.m_Stores.iter().position(|s| s.m_dwStoreIndex == store).ok_or(1)?;
        let store = &self.m_Stores[at];
        if !by_link && store.m_wMapIndex != p.m_wMapIndex {
            return Err(1);
        }
        if store.m_byNpcRaceCode != 0xFF && store.m_byNpcRaceCode != p.race_index() {
            return Err(2);
        }
        if !by_link && dist3(store.m_fCenterPos, p.m_fCurPos) > MAX_STORE_DIST {
            return Err(3);
        }
        Ok(at)
    }

    /// Native: `CPlayer::pc_BuyItemStore` @ `0x1400AEF40` (`[12, 1]` -> `[12, 2]` / `[12, 3]`).
    pub fn pc_BuyItemStore(
        &mut self,
        slot: u16,
        req: &_buy_store_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= self.players.len() {
            return;
        }
        let done = self.buy_from_store(slot, req, out);
        let p = &self.players[idx];
        let frame = match done {
            Ok((cost, OfferList)) => _buy_store_success_zocl {
                dwLeftDalant: p.m_dwDalant,
                dwLeftGold: p.m_dwGold,
                dwConsumDanlant: cost.dalant as u32,
                dwConsumGold: cost.gold as u32,
                dwLeftPoint: p.m_dPvpCash as i32 as u32,
                dwConsumPoint: cost.pvp_cash as u32,
                dwLeftActPoint: p.m_dwActionPoint,
                dwConsumActPoint: cost.points.map(|c| c as u32),
                byDiscountRate: p.discount_shown(),
                OfferList,
            }
            .encode(),
            Err(byErrCode) => {
                tracing::debug!(slot, byErrCode, "store buy rejected");
                _buy_store_failure_zocl {
                    dwDalant: p.m_dwDalant,
                    dwGold: p.m_dwGold,
                    dPvpCash: p.m_dPvpCash,
                    dwActPoint: p.m_dwActionPoint,
                    byErrCode,
                }
                .encode()
            }
        };
        // The numbers of limited goods come first (`.c:113330`).
        if done_or_sold_out(&frame) {
            let store = self.m_Stores.iter().find(|s| s.m_dwStoreIndex == req.dwStoreIndex);
            if let Some(store) = store.filter(|s| !s.m_limits.is_empty()) {
                out.push(Self::frame_for_slot(slot, store.limits_frame().encode()));
            }
        }
        out.push(Self::frame_for_slot(slot, frame));
    }

    /// `CItemStore::IsSell` (`.c:256095`): goods, limits and money.
    fn store_cost(&self, slot: u16, at: usize, req: &_buy_store_request_clzo) -> Result<Cost, u8> {
        let (p, store) = (&self.players[usize::from(slot)], &self.m_Stores[at]);
        let tax = 10_000 + u64::from(self.eGetTexRate(p.race_index()));
        let off = p.store_discount(have::BUY_DISCOUNT);
        let mut cost = Cost::default();
        let mut wanted = [0i32; 16];
        for line in &req.OfferList {
            let index = line.dwGoodSerial as usize;
            let good = store.m_items.get(index).and_then(Option::as_ref).ok_or(17)?;
            if line.byAmount == 0 || (line.byAmount > 1 && !IsOverLapItem(good.table_code)) {
                return Err(17);
            }
            if let Some(left) = store.m_limits.get(index) {
                wanted[index] += i32::from(line.byAmount);
                if wanted[index] > *left {
                    return Err(19);
                }
            }
            let one = match good.money_type {
                1 => good.gold_price,
                2..=6 => good.point_price,
                _ => good.dalant_price,
            };
            let mut price = u64::from(one) * u64::from(line.byAmount);
            if off > 0 {
                price = (price - off * price / 10_000).max(1);
            }
            price = price * tax / 10_000;
            match good.money_type {
                1 => cost.gold += price,
                2 | 3 => cost.pvp_cash += price,
                4..=6 => cost.points[good.money_type as usize - 4] += price,
                _ => cost.dalant += price,
            }
            // The first money that does not suffice decides the message.
            if cost.gold > u64::from(p.m_dwGold) || cost.gold >= u64::from(MAX_GOLD) {
                return Err(14);
            }
            if cost.pvp_cash > 0 && cost.pvp_cash as f64 > p.m_dPvpCash {
                return Err(21);
            }
            if let Some(kind) =
                (0..3).find(|&k| cost.points[k] > u64::from(p.m_dwActionPoint[k]))
            {
                return Err(25 + kind as u8);
            }
            if cost.dalant > u64::from(p.m_dwDalant) || cost.dalant >= u64::from(MAX_DALANT) {
                return Err(13);
            }
        }
        Ok(cost)
    }

    /// Whether every bought item may go where the client wants it (`.c:113075-113215`).
    fn check_store_places(
        &self,
        slot: u16,
        goods: &[(u8, _STORAGE_LIST_db_con)],
        store_trade: i32,
    ) -> Result<(), u8> {
        let p = &self.players[usize::from(slot)];
        let tables = self.data_tables.as_deref();
        for (n, (place, item)) in goods.iter().enumerate() {
            let (table, index) = (item.m_byTableCode, item.m_wItemIndex);
            let code = tables.and_then(|t| t.item_code(table, index));
            if table == TABLE_TRAP
                && tables.and_then(|t| t.trap_row(index)).is_some_and(|t| t.m_nType == 1)
                && !self.is_race_boss(p)
            {
                return Err(6);
            }
            if store_trade == TRADE_TICKETS && table == TABLE_TICKET {
                let tickets: Vec<u16> = goods[..=n]
                    .iter()
                    .filter(|(_, i)| i.m_byTableCode == TABLE_TICKET)
                    .map(|(_, i)| i.m_wItemIndex)
                    .collect();
                if !self.can_buy_tickets(slot, &tickets) {
                    return Err(16);
                }
            }
            if table == TABLE_BOX && code.as_deref() == Some(LEADER_BOX) {
                // `IsBuyRaceBossGoldBox` (`.c:461357`).
                if !self.is_race_boss(p) {
                    return Err(29);
                }
                if self.m_HolySys.m_byMasterRace != p.race_index() {
                    return Err(30);
                }
                if !self.m_EventPoints.leader_box {
                    return Err(31);
                }
                if !self.m_EventPoints.golden_runs() {
                    return Err(17);
                }
            }
            let earlier = goods[..n].iter().filter(|g| g.0 == *place).map(|g| &g.1);
            match *place {
                STORAGE_POS_INVEN => {}
                STORAGE_POS_EQUIP => {
                    let worn = p.m_dbEquip.m_pStorageList.get(usize::from(table));
                    if worn.is_none_or(|w| w.m_bLoad) || earlier.clone().any(|e| e.m_byTableCode == table) {
                        return Err(5);
                    }
                    if !self.may_equip(slot, item) {
                        return Err(7);
                    }
                }
                STORAGE_POS_EMBELLISH => {
                    if !matches!(table, 8..=10) {
                        return Err(5);
                    }
                    let worn = p.m_dbEmbellish.m_pStorageList.iter().filter(|w| w.m_bLoad);
                    if worn.chain(earlier).filter(|w| w.m_byTableCode == table).count() > 1 {
                        return Err(5);
                    }
                    if !p.fits_as_jewel(tables, table, index) {
                        return Err(7);
                    }
                }
                STORAGE_POS_FORCE => {
                    if table != 15 {
                        return Err(5);
                    }
                    let effect = |i: &_STORAGE_LIST_db_con| {
                        tables.and_then(|t| t.resolve_force_effect_index_from_item(i.m_wItemIndex))
                    };
                    let own = p.m_dbForce.m_pStorageList.iter().filter(|f| f.m_bLoad);
                    if own.chain(earlier).any(|f| effect(f).is_some() && effect(f) == effect(item)) {
                        return Err(7);
                    }
                }
                STORAGE_POS_ANIMUS => {
                    if table != 24 {
                        return Err(5);
                    }
                    let own = p.m_dbAnimus.m_pStorageList.iter().filter(|a| a.m_bLoad);
                    if own.chain(earlier).any(|a| a.m_wItemIndex == index) {
                        return Err(7);
                    }
                }
                _ => return Err(5),
            }
        }
        Ok(())
    }

    fn buy_from_store(
        &mut self,
        slot: u16,
        req: &_buy_store_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) -> Result<(Cost, Vec<_buy_store_success_zocl_list>), u8> {
        let idx = usize::from(slot);
        if self.played_too_long(slot) {
            return Err(23);
        }
        let at = self.check_store(slot, req.dwStoreIndex, req.bUseNPCLinkIntem != 0)?;
        if req.OfferList.is_empty() || req.OfferList.len() > 100 {
            return Err(17);
        }
        let p = &self.players[idx];
        for (place, list, room) in [
            (STORAGE_POS_INVEN, &p.m_dbInven, p.active_inven_capacity()),
            (STORAGE_POS_EQUIP, &p.m_dbEquip, p.m_dbEquip.m_pStorageList.len()),
            (STORAGE_POS_EMBELLISH, &p.m_dbEmbellish, p.m_dbEmbellish.m_pStorageList.len()),
            (STORAGE_POS_FORCE, &p.m_dbForce, MAX_FORCE_SLOTS),
            (STORAGE_POS_ANIMUS, &p.m_dbAnimus, p.m_dbAnimus.m_pStorageList.len()),
        ] {
            let need = req.OfferList.iter().filter(|l| l.byStorageCode == place).count();
            if list.GetNumEmptyCon(room) < need {
                return Err(4);
            }
        }
        let cost = self.store_cost(slot, at, req)?;
        let (store, tables) = (&self.m_Stores[at], self.data_tables.as_deref());
        let goods: Vec<(u8, _STORAGE_LIST_db_con)> = req
            .OfferList
            .iter()
            .filter_map(|line| {
                let good = store.m_items.get(line.dwGoodSerial as usize)?.as_ref()?;
                let (table, index) = (good.table_code, good.item_index);
                let (m_byCsMethod, m_dwT) = crate::lend_items::new_limit(tables, table, index);
                let item = _STORAGE_LIST_db_con {
                    m_bLoad: true,
                    m_byTableCode: table,
                    m_wItemIndex: index,
                    m_dwDur: if IsOverLapItem(table) {
                        u64::from(line.byAmount).min(MAX_OVERLAP_STACK)
                    } else {
                        good.default_dur
                    },
                    // Every good of a store has the sockets of the store (`.c:256255`).
                    m_dwLv: match store.m_dwItemUpCode {
                        Some(code) if table != 24 => code,
                        _ => crate::inventory::new_item_lv(tables, table, index, good.max_sockets),
                    },
                    m_wSerial: INVALID_ITEM_SERIAL,
                    m_byCsMethod,
                    m_dwT,
                    ..Default::default()
                };
                Some((line.byStorageCode, item))
            })
            .collect();
        self.check_store_places(slot, &goods, store.m_nStoreTrade)?;

        let store = &mut self.m_Stores[at];
        for line in &req.OfferList {
            if let Some(left) = store.m_limits.get_mut(line.dwGoodSerial as usize) {
                *left = (*left - i32::from(line.byAmount)).max(0);
            }
        }
        let p = &mut self.players[idx];
        p.m_dwDalant -= cost.dalant as u32;
        p.m_dwGold -= cost.gold as u32;
        p.m_dPvpCash -= cost.pvp_cash as f64;
        for (have, spent) in p.m_dwActionPoint.iter_mut().zip(cost.points) {
            *have -= spent as u32;
        }
        let mut list = Vec::with_capacity(goods.len());
        for (place, mut item) in goods {
            let p = &mut self.players[idx];
            item.m_wSerial = p.GetNewItemSerial();
            list.push(_buy_store_success_zocl_list {
                wSerial: item.m_wSerial,
                byCsMethod: item.m_byCsMethod,
                dwT: item.m_dwT,
            });
            self.ticket_bought(slot, item.m_byTableCode, item.m_wItemIndex);
            if item.m_byTableCode == TABLE_BOX && self.is_leader_box(item.m_wItemIndex) {
                self.m_EventPoints.leader_box = false;
                self.tell_golden_box(slot, crate::event_points::BOX_BOUGHT, &item, out);
            }
            let p = &mut self.players[idx];
            match place {
                STORAGE_POS_FORCE => _ = p.Emb_AddForce(item),
                STORAGE_POS_EQUIP | STORAGE_POS_EMBELLISH | STORAGE_POS_ANIMUS => {
                    let list = match place {
                        STORAGE_POS_EQUIP => &mut p.m_dbEquip,
                        STORAGE_POS_EMBELLISH => &mut p.m_dbEmbellish,
                        _ => &mut p.m_dbAnimus,
                    };
                    let to = if place == STORAGE_POS_EQUIP {
                        Some(item.m_byTableCode)
                    } else {
                        list.GetIndexEmptyCon(list.m_pStorageList.len())
                    };
                    if let Some(to) = to {
                        (item.m_byStorageIndex, item.m_byClientIndex) = (to, to);
                        list.m_pStorageList[usize::from(to)] = item;
                    }
                    p.Emb_EquipLink();
                }
                _ => _ = p.Emb_AddInven(item),
            }
        }
        if req.OfferList.iter().any(|l| matches!(l.byStorageCode, STORAGE_POS_EQUIP | STORAGE_POS_EMBELLISH)) {
            self.refresh_vitals_after_equip_change(slot, out);
        }
        self.economy_trade(slot, cost.dalant as i64, cost.gold as i64);
        Ok((cost, list))
    }

    fn is_leader_box(&self, index: u16) -> bool {
        let code = self.data_tables.as_deref().and_then(|t| t.item_code(TABLE_BOX, index));
        code.as_deref() == Some(LEADER_BOX)
    }

    /// Native: `CPlayer::pc_SellItemStore` @ `0x1400B0390` (`[12, 4]` -> `[12, 5]`).
    pub fn pc_SellItemStore(
        &mut self,
        slot: u16,
        req: &_sell_store_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        if usize::from(slot) >= self.players.len() {
            return;
        }
        let done = self.sell_to_store(slot, req);
        let p = &self.players[usize::from(slot)];
        let (dalant, gold) = done.unwrap_or((0, 0));
        let result = _sell_store_result_zocl {
            bSucc: u8::from(done.is_ok()),
            dwLeftDalant: p.m_dwDalant,
            dwLeftGold: p.m_dwGold,
            dwProfitDanlant: dalant,
            dwProfitGold: gold,
            byDiscountRate: p.discount_shown(),
            byRetCode: done.err().unwrap_or(0),
        };
        out.push(Self::frame_for_slot(slot, result.encode()));
    }

    fn sell_to_store(&mut self, slot: u16, req: &_sell_store_request_clzo) -> Result<(u32, u32), u8> {
        if self.played_too_long(slot) {
            return Err(23);
        }
        self.check_store(slot, req.dwStoreIndex, req.bUseNPCLinkIntem != 0)?;
        let idx = usize::from(slot);
        let tables = self.data_tables.clone();
        let p = &self.players[idx];
        let race = p.race_index();
        let tax = u64::from(self.eGetTexRate(race));
        let ore_rate = (self.m_Economy.ore_rate[usize::from(race.min(2))] * 10_000.0) as u64;
        let bonus = p.store_discount(have::SELL_BONUS);

        let mut seen_serials = Vec::with_capacity(req.Item.len());
        let (mut profit_dalant, mut profit_gold) = (0u64, 0u64);
        let mut mutations: Vec<(u8, u64)> = Vec::with_capacity(req.Item.len());
        for line in &req.Item {
            if line.byStorageCode != STORAGE_POS_INVEN {
                return Err(8);
            }
            if seen_serials.contains(&line.wSerial) {
                return Err(11);
            }
            seen_serials.push(line.wSerial);
            let item = p.m_dbInven.GetPtrFromSerial(line.wSerial).ok_or(8)?;
            let table = item.m_byTableCode;
            if table == 19 {
                return Err(9);
            }
            if item.m_bLock {
                return Err(10);
            }
            let (sellable, _, _, std_price, _) =
                Self::item_proto_flags(tables.as_deref(), table, item.m_wItemIndex);
            if !sellable {
                return Err(15);
            }
            let amount = if IsOverLapItem(table) { u64::from(line.byAmount) } else { 1 };
            if IsOverLapItem(table) && (amount > item.m_dwDur || amount == 0) {
                return Err(12);
            }
            // `CItemStore::IsBuy` (`.c:256270`): half price, less for worn items, less tax for
            // items of the seller's own race, and the ore rate for ore.
            let mut price = amount * u64::from(std_price) / 2;
            let t = tables.as_deref();
            let proto = t.and_then(|t| t.get_item_proto(table, item.m_wItemIndex));
            if IsAbrItem(table) {
                let full = t.map_or(0, |t| t.GetItemDurPoint(table, item.m_wItemIndex));
                if full > 0 {
                    let rate = (item.m_dwDur as f64 / f64::from(full)).min(1.0);
                    price = price * (rate * 10_000.0) as u64 / 10_000;
                }
            }
            let own_race = proto.as_ref().is_none_or(|p| {
                p.civil.as_bytes().get(usize::from(race) * 2) == Some(&b'1')
            });
            if own_race {
                price = price * (10_000 - tax) / 10_000;
            }
            if table == TABLE_ORE {
                price = price * ore_rate / 10_000;
            }
            if matches!(proto.map_or(0, |p| p.money_type), 1 | 3) {
                profit_gold = profit_gold.saturating_add(price);
            } else {
                profit_dalant = profit_dalant.saturating_add(price);
            }
            mutations.push((item.m_byStorageIndex, amount));
        }
        if profit_dalant > 1 {
            profit_dalant += bonus * profit_dalant / 10_000;
        }

        if u64::from(p.m_dwDalant).saturating_add(profit_dalant) > u64::from(MAX_DALANT)
            || u64::from(p.m_dwGold).saturating_add(profit_gold) > u64::from(MAX_GOLD)
        {
            return Err(18);
        }
        let profit_dalant = self.earned(slot, profit_dalant as u32);
        let profit_gold = self.earned(slot, profit_gold as u32);
        let p = &mut self.players[idx];
        for (at, amount) in mutations {
            if IsOverLapItem(p.m_dbInven.m_pStorageList[usize::from(at)].m_byTableCode) {
                let _ = p.Emb_AlterDurPoint(STORAGE_POS_INVEN, at, -(amount as i64));
            } else {
                let _ = p.Emb_DelStorage(STORAGE_POS_INVEN, at);
            }
        }
        p.m_dwDalant += profit_dalant;
        p.m_dwGold += profit_gold;
        self.economy_trade(slot, i64::from(profit_dalant), i64::from(profit_gold));
        Ok((profit_dalant, profit_gold))
    }
}

/// `[12, 18]` also follows a purchase and error 19.
fn done_or_sold_out(frame: &zs_protocol::frame::RfFrame) -> bool {
    frame.type1 == 2 || frame.payload.last() == Some(&19)
}
