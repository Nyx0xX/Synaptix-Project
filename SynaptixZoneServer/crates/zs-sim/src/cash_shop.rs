//! The cash shop: goods list, orders, coupons and the four kinds of sales.
//!
//! Native: `CashItemRemoteStore` (`.c:321995-327553`), `CashDbWorker::_complete_tsk_cash_update`
//! (`.c:319940`) and `ICsSendInterface` (`.c:331800-332170`).
//!
//! The original asks a billing service for the final price, which is not part of the server. The
//! prices here follow the same shop in its "pay with gold" mode (`_buybygold_*`,
//! `.c:326850-327040`), where the server does the sums itself.

use chrono::{Datelike, Days, Local, NaiveDate, TimeZone, Timelike};
use zs_data::ini::CashEventIni;
use zs_data::m4_tables::IsOverLapItem;
use zs_db::DqsRequest;
use zs_protocol::frame::RfFrame;
use zs_protocol::item_wire::{
    _request_csi_buy_clzo, _result_csi_buy_zocl, _result_csi_buy_zocl_item,
    _result_csi_goods_list_zocl, cash_shop_error,
};

use crate::inventory::{MAX_OVERLAP_STACK, STORAGE_POS_INVEN, _STORAGE_LIST_db_con};
use crate::store_and_trunk::PendingCashOrder;
use crate::upgrade_and_loot::{GetBitAfterSetLimSocket, GetItemUpgLimSocket};
use crate::{CMainThread, CPlayer, ClientGateCommand};

/// `byEventType`: 0 set, 1 one-plus-one, 2 limited sale, and the plain discount here as 3.
pub(crate) const EVENT_SET: usize = 0;
pub(crate) const EVENT_ONE_ONE: usize = 1;
pub(crate) const EVENT_LIMITED: usize = 2;
pub(crate) const EVENT_DISCOUNT: usize = 3;

/// `byEventType` of one ordered item.
const LINE_DISCOUNT: u8 = 1;
const LINE_SET: u8 = 2;
const LINE_ONE_ONE: u8 = 3;
const LINE_LIMITED: u8 = 5;

const TABLE_COUPON: u8 = 36;

/// States of a sale (`m_event_status`).
mod status {
    pub const IDLE: u8 = 0;
    pub const WAITS: u8 = 1;
    pub const RUNS: u8 = 2;
    pub const HALF_HOUR_LEFT: u8 = 3;
    pub const FIVE_MINUTES_LEFT: u8 = 4;
    pub const OVER: u8 = 5;
    pub const EXPIRED: u8 = 7;
}

/// `_mktime32`: a day after the end of the month moves into the next one.
pub(crate) fn unix_of(at: [i32; 5]) -> Option<i64> {
    let [year, month, day, hour, minute] = at;
    let (month, day) = (u32::try_from(month).ok()?, u64::try_from(day).ok()?);
    let first = NaiveDate::from_ymd_opt(year, month, 1)?;
    let date = first.checked_add_days(Days::new(day.checked_sub(1)?))?;
    let time = date.and_hms_opt(u32::try_from(hour).ok()?, u32::try_from(minute).ok()?, 0)?;
    Local.from_local_datetime(&time).earliest().map(|t| t.timestamp())
}

fn parts_of(unix: i64) -> [i32; 5] {
    Local.timestamp_opt(unix, 0).earliest().map_or([0; 5], |t| {
        [t.year(), t.month() as i32, t.day() as i32, t.hour() as i32, t.minute() as i32]
    })
}

/// One sale (`_cash_event`, `_cash_discount_`).
#[derive(Debug, Clone, Default)]
pub struct CashEvent {
    pub ini: CashEventIni,
    /// Begin, end, and the day after which it does not repeat.
    times: [i64; 3],
    status: u8,
    /// Seconds before the end for the two warnings.
    before: [i64; 2],
}

impl CashEvent {
    fn new(ini: CashEventIni, now: i64) -> Self {
        let mut event = Self {
            times: [0; 3],
            status: status::IDLE,
            before: [1800, 300],
            ini,
        };
        for (i, time) in event.times.iter_mut().enumerate() {
            match unix_of(event.ini.times[i]) {
                Some(unix) => *time = unix,
                None if i == 2 => event.ini.repeat = false,
                None => event.ini.in_use = false,
            }
        }
        // `Check_Loaded_Event_Status` (`.c:323965`).
        let left = event.times[1] - now;
        event.status = if !event.ini.in_use || left <= 0 {
            status::IDLE
        } else if now < event.times[0] {
            status::WAITS
        } else if left > event.before[0] {
            status::RUNS
        } else if left > event.before[1] {
            status::HALF_HOUR_LEFT
        } else {
            status::FIVE_MINUTES_LEFT
        };
        event
    }

    /// Begin and end moved by the repeat days.
    fn next_times(&self) -> Option<[[i32; 5]; 2]> {
        let mut next = [self.ini.times[0], self.ini.times[1]];
        for at in &mut next {
            at[2] += i32::from(self.ini.repeat_days);
            *at = parts_of(unix_of(*at)?);
        }
        Some(next)
    }

    /// `Check_CashEvent_Status` (`.c:324236`) and `check_cash_discount_status` (`.c:323376`), once
    /// per second. Answers the status that everybody hears.
    fn step(&mut self, now: i64, discount: bool) -> Option<u8> {
        let [begin, end, expire] = self.times;
        let expired = expire <= now;
        let repeats = self.ini.in_use && self.ini.repeat;
        let (next, told) = match self.status {
            status::IDLE => {
                let moved = if repeats { self.next_times() } else { None };
                if let Some(next) = moved {
                    (self.ini.times[0], self.ini.times[1]) = (next[0], next[1]);
                    for (time, at) in self.times.iter_mut().zip(next) {
                        *time = unix_of(at).unwrap_or(0);
                    }
                }
                let again = moved.is_some() && self.times[1] > now;
                (if again { status::WAITS } else { status::OVER }, false)
            }
            // The plain discount looks at its last day even when it does not repeat.
            status::WAITS if expired && (discount || self.ini.repeat) => (status::OVER, false),
            status::WAITS if now >= begin => (status::RUNS, true),
            status::RUNS if end - now <= self.before[0] => (status::HALF_HOUR_LEFT, true),
            status::HALF_HOUR_LEFT if end - now <= self.before[1] => (status::FIVE_MINUTES_LEFT, true),
            status::FIVE_MINUTES_LEFT if now >= end => (status::OVER, true),
            status::OVER if repeats && !expired => (status::IDLE, false),
            status::OVER => {
                if repeats {
                    (self.ini.in_use, self.ini.repeat) = (false, false);
                }
                (status::EXPIRED, false)
            }
            same => (same, false),
        };
        self.status = next;
        told.then_some(next)
    }

    fn runs(&self, now: i64) -> bool {
        self.ini.in_use && now > self.times[0] && now < self.times[1]
    }

    /// A sale from an operator (`start_cashevent`, `start_cde`).
    fn start(&mut self, begin: i64, seconds: i64) {
        self.ini.in_use = true;
        self.ini.repeat = false;
        // The original keeps the old last day, so an old file would end the discount at once.
        self.times = [begin, begin + seconds, begin + seconds];
        self.ini.times = self.times.map(parts_of);
        self.before = [seconds / 2, seconds / 10];
        self.status = status::WAITS;
    }

    fn stop(&mut self) {
        self.ini.in_use = false;
        self.status = status::EXPIRED;
    }
}

/// `_con_event_`: a sale of its own kind, which hides the others while it runs.
#[derive(Debug, Clone, Default)]
struct ConditionalEvent {
    on: bool,
    /// 0 set, 1 one-plus-one, 2 limited sale and discount together.
    kind: u8,
    times: [i64; 2],
    status: u8,
    texts: [String; 3],
}

#[derive(Debug, Clone, Default)]
pub struct CashEvents {
    events: [CashEvent; 4],
    conditional: ConditionalEvent,
    /// Goods of the limited sale: table, item and how many are left.
    pub(crate) limited: Vec<(u8, u16, u16)>,
}

impl CashEvents {
    pub(crate) fn runs(&self, kind: usize, now: i64) -> bool {
        let c = &self.conditional;
        if c.on {
            let same = usize::from(c.kind) == kind || (kind == EVENT_DISCOUNT && c.kind == 2);
            return same && now > c.times[0] && now < c.times[1];
        }
        self.events[kind].runs(now)
    }

    /// Begin of the limited sale: counts of another one do not matter any more.
    pub(crate) fn limited_begin(&self) -> i64 {
        self.events[EVENT_LIMITED].times[0]
    }

    pub(crate) fn limited_left(&mut self, table: u8, item: u16) -> Option<&mut u16> {
        self.limited.iter_mut().find(|l| (l.0, l.1) == (table, item)).map(|l| &mut l.2)
    }

    /// `[57, 7]` (`.c:331940`).
    fn discount_frame(&self, state: u8) -> RfFrame {
        let ini = &self.events[EVENT_DISCOUNT].ini;
        let state = if self.conditional.on && self.conditional.kind == 2 { 2 } else { state };
        let mut body = vec![state];
        body.extend(ini.sale.to_le_bytes());
        push_times(&mut body, &ini.times);
        RfFrame::new(57, 7, body)
    }

    /// `[57, 8]` (`.c:331990`), always 156 bytes.
    fn event_frame(&self, kind: usize, state: u8, now: i64) -> RfFrame {
        let ini = &self.events[kind].ini;
        let mut body = vec![kind as u8, state];
        let mut times = ini.times;
        if kind == EVENT_LIMITED {
            times[0] = parts_of(now);
        }
        push_times(&mut body, &times);
        if kind == EVENT_LIMITED {
            body.extend([self.limited.len() as u8, ini.limited_sale]);
            for &(table, item, left) in &self.limited {
                body.push(table);
                body.extend(u32::from(item).to_le_bytes());
                body.extend(left.to_le_bytes());
            }
        }
        body.resize(156, 0);
        RfFrame::new(57, 8, body)
    }

    /// `[57, 9]` (`.c:332095`).
    fn conditional_frame(&self, state: u8) -> RfFrame {
        let c = &self.conditional;
        let mut body = vec![c.kind, state];
        let mut text = [0u8; 8];
        let msg = usize::from(state.saturating_sub(2)).min(2);
        for (to, from) in text[..7].iter_mut().zip(c.texts[msg].bytes()) {
            *to = from;
        }
        body.extend(text);
        let sale = if c.kind == 2 && state < 4 { self.events[EVENT_DISCOUNT].ini.sale } else { 0 };
        body.extend(sale.to_le_bytes());
        RfFrame::new(57, 9, body)
    }
}

/// Year, month, day, hour and minute of begin and end, field by field.
fn push_times(body: &mut Vec<u8>, times: &[[i32; 5]; 3]) {
    for at in &times[..2] {
        body.extend((at[0] as u16).to_le_bytes());
    }
    for field in 1..5 {
        body.extend(times[..2].iter().map(|at| at[field] as u8));
    }
}

/// A price after `percent` off; the discount is rounded to tens (`.c:326990`).
fn percent_off(price: i64, percent: i64) -> i64 {
    10 * ((price * percent / 100) as f64 * 0.1 + 0.5) as i64
}

/// `_CouponItem_fld` as far as the shop needs it.
struct Coupon {
    serial: u16,
    kind: i32,
    /// `true`: per cent; otherwise a fixed amount.
    percent: bool,
    value: i64,
}

impl CPlayer {
    fn lock_items(&mut self, serials: &[u16], locked: bool) {
        for &serial in serials {
            if let Some(item) = self.m_dbInven.GetPtrFromSerialMut(serial) {
                item.m_bLock = locked;
            }
        }
    }
}

impl CMainThread {
    /// Reads the sales of `cash_discount.ini`, `cash_discount_limitsale.ini` and
    /// `condistional_event.ini` (the original spells it so).
    pub fn load_cash_events(&mut self, now: u32) {
        let Some(tables) = self.data_tables.clone() else { return };
        let ini = &tables.cash_events;
        self.m_CashEvents = CashEvents {
            events: std::array::from_fn(|i| CashEvent::new(ini.events[i].clone(), i64::from(now))),
            conditional: ConditionalEvent {
                kind: ini.conditional_kind,
                texts: ini.conditional_texts.clone(),
                ..Default::default()
            },
            limited: ini.events[EVENT_LIMITED]
                .limited
                .iter()
                .filter_map(|(code, count)| {
                    let item = tables.get_item_proto_by_code(code)?;
                    Some((item.table_code, item.item_index, *count))
                })
                .collect(),
        };
    }

    fn tell_all(&self, frame: &RfFrame, out: &mut Vec<ClientGateCommand>) {
        for p in self.players.iter().filter(|p| p.m_bMapIn && p.m_bLive) {
            Self::send_to(out, p.m_wSlotIndex, frame.clone());
        }
    }

    /// `Loop_TatalCashEvent` (`.c:325029`), once per second.
    pub(crate) fn tick_cash_events(&mut self, now: u32, out: &mut Vec<ClientGateCommand>) {
        let now = i64::from(now);
        for kind in [EVENT_DISCOUNT, EVENT_SET, EVENT_ONE_ONE, EVENT_LIMITED] {
            if let Some(state) = self.m_CashEvents.events[kind].step(now, kind == EVENT_DISCOUNT) {
                let frame = if kind == EVENT_DISCOUNT {
                    self.m_CashEvents.discount_frame(state)
                } else {
                    self.m_CashEvents.event_frame(kind, state, now)
                };
                self.tell_all(&frame, out);
            }
        }
        // `Check_Conditional_Event_Status` (`.c:325386`): it makes room for a sale of the files.
        let events = &self.m_CashEvents;
        let soon = events.events.iter().any(|e| (1..300).contains(&(e.times[0] - now)));
        let c = &events.conditional;
        let [begin, end] = c.times;
        let next = match c.status {
            _ if soon && c.on => 4,
            1 if now >= begin => 2,
            2 if (end - begin) / 2 >= end - now => 3,
            3 if end <= now => 4,
            _ => return,
        };
        let frame = events.conditional_frame(next);
        let c = &mut self.m_CashEvents.conditional;
        c.status = next;
        if next == 4 {
            (c.status, c.on) = (0, false);
        }
        self.tell_all(&frame, out);
    }

    /// The sales, for a character that just came in (`.c:50818`).
    pub(crate) fn cash_events_at_login(&self, slot: u16, now: u32, out: &mut Vec<ClientGateCommand>) {
        let (events, now) = (&self.m_CashEvents, i64::from(now));
        Self::send_to(out, slot, events.discount_frame(events.events[EVENT_DISCOUNT].status));
        for kind in [EVENT_SET, EVENT_ONE_ONE, EVENT_LIMITED] {
            let event = &events.events[kind];
            if event.ini.in_use && events.runs(kind, now) {
                Self::send_to(out, slot, events.event_frame(kind, event.status, now));
            }
        }
        if events.conditional.on && events.conditional.status >= 2 {
            Self::send_to(out, slot, events.conditional_frame(events.conditional.status));
        }
    }

    /// `%cashevent <set|oneone|limited|discount|conditional|stop> [seconds]`.
    pub(crate) fn gm_cash_event(
        &mut self,
        args: &[&str],
        now: u32,
        out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let begin = i64::from(now) + 3;
        let seconds = args.get(1).and_then(|a| a.parse().ok()).unwrap_or(600i64).clamp(20, 86_400);
        let kind = match args.first().map(|a| a.to_ascii_lowercase()).as_deref() {
            Some("set") => EVENT_SET,
            Some("oneone" | "1+1") => EVENT_ONE_ONE,
            Some("limited") => EVENT_LIMITED,
            Some("discount") => EVENT_DISCOUNT,
            Some("conditional") => {
                let c = &mut self.m_CashEvents.conditional;
                (c.on, c.status, c.times) = (true, 1, [begin, begin + seconds]);
                return true;
            }
            Some("stop") => EVENT_DISCOUNT + 1,
            _ => return false,
        };
        // Only one of the three packet `[57, 8]` sales runs at a time (`.c:324990`).
        for other in 0..self.m_CashEvents.events.len() {
            let running = self.m_CashEvents.events[other].runs(i64::from(now));
            if other == kind || kind == EVENT_DISCOUNT || (kind <= EVENT_LIMITED && other == EVENT_DISCOUNT) {
                continue;
            }
            self.m_CashEvents.events[other].stop();
            if running {
                let frame = if other == EVENT_DISCOUNT {
                    self.m_CashEvents.discount_frame(status::OVER)
                } else {
                    self.m_CashEvents.event_frame(other, status::OVER, i64::from(now))
                };
                self.tell_all(&frame, out);
            }
        }
        match self.m_CashEvents.events.get_mut(kind) {
            Some(event) => event.start(begin, seconds),
            None if self.m_CashEvents.conditional.on => {
                let frame = self.m_CashEvents.conditional_frame(4);
                (self.m_CashEvents.conditional.on, self.m_CashEvents.conditional.status) = (false, 0);
                self.tell_all(&frame, out);
            }
            None => {}
        }
        true
    }

    /// Native: `CashItemRemoteStore::BuyByCash` and `_check_buyitem` (`.c:326176`, `.c:322555`).
    /// The client sends the price it showed; it must be the one of our table. `None` when the
    /// request is dropped without an answer.
    pub fn prepare_cash_shop_purchase(
        &mut self,
        slot: u16,
        account_serial: u32,
        req: &_request_csi_buy_clzo,
    ) -> Option<Result<PendingCashOrder, u8>> {
        let p = &self.players[usize::from(slot)];
        if !p.m_bMapIn || !p.m_bLive {
            return None;
        }
        let order = self.check_cash_order(p, req, i64::from(zs_db::current_unix_u32()));
        Some(order.map(|mut order| {
            self.m_u64NextCashOrderId = self.m_u64NextCashOrderId.wrapping_add(1).max(1);
            order.request_id = self.m_u64NextCashOrderId;
            order.account_serial = account_serial;
            // Nobody else can get these while the database works.
            self.players[usize::from(slot)].lock_items(&order.coupons, true);
            for &(table, item) in &order.limited {
                if let Some(left) = self.m_CashEvents.limited_left(table, item) {
                    *left = left.saturating_sub(1);
                }
            }
            order
        }))
    }

    /// The coupons of an order, or the error (`CheckCouponType`, `.c:322639`).
    fn cash_coupons(&self, p: &CPlayer, req: &_request_csi_buy_clzo) -> Result<Vec<Coupon>, u8> {
        let count = usize::from(req.byCouponNum);
        let wanted = req.CouponItem.get(..count).ok_or(19)?;
        let tables = self.data_tables.as_deref().ok_or(19)?;
        let mut coupons: Vec<Coupon> = Vec::with_capacity(count);
        for pos in wanted {
            // Only the bag: the original deletes a used coupon only from there (`.c:112000` area).
            let item = p.m_dbInven.GetPtrFromSerial(pos.wItemSerial);
            let item = item.filter(|i| {
                pos.byStorageCode == STORAGE_POS_INVEN && !i.m_bLock && i.m_byTableCode == TABLE_COUPON
            });
            let (kind, percent, value) =
                item.and_then(|i| tables.coupon_row(i.m_wItemIndex)).ok_or(19)?;
            let coupon = Coupon { serial: pos.wItemSerial, kind, percent, value: i64::from(value) };
            // The original counts a coupon that is named twice two times.
            if coupons.iter().any(|c| c.serial == coupon.serial) {
                return Err(19);
            }
            coupons.push(coupon);
        }
        let good = match coupons.as_slice() {
            [a, b] => a.percent == b.percent,
            [a, b, c] => {
                !(a.kind == b.kind && b.kind == c.kind)
                    && (a.percent == b.percent || b.percent == c.percent)
            }
            _ => true,
        };
        if good { Ok(coupons) } else { Err(19) }
    }

    fn check_cash_order(
        &self,
        p: &CPlayer,
        req: &_request_csi_buy_clzo,
        now: i64,
    ) -> Result<PendingCashOrder, u8> {
        let waiting = self.m_PendingCashOrders.iter().filter(|o| o.slot == p.m_wSlotIndex);
        let promised: usize = waiting.map(|o| o.items.len()).sum();
        let empty = p.m_dbInven.GetNumEmptyCon(p.active_inven_capacity());
        let twice = req.item.iter().filter(|l| l.byEventType == LINE_ONE_ONE).count();
        if req.item.is_empty() || req.item.len() + twice + promised > empty {
            return Err(16);
        }
        let events = &self.m_CashEvents;
        let on = |kind| events.runs(kind, now);
        let sales: [bool; 4] = std::array::from_fn(on);
        let coupons = if req.byCouponNum == 0 {
            Vec::new()
        } else if sales[EVENT_DISCOUNT] || sales[EVENT_ONE_ONE] {
            return Err(20);
        } else {
            self.cash_coupons(p, req)?
        };
        let tables = self.data_tables.as_deref().ok_or(1)?;
        let mut order = PendingCashOrder {
            request_id: 0,
            account_serial: 0,
            slot: p.m_wSlotIndex,
            total_cash_cost: 0,
            items: Vec::with_capacity(req.item.len() + twice),
            coupons: coupons.iter().map(|c| c.serial).collect(),
            limited: Vec::new(),
        };
        // Price of one, how many, and the per cent off.
        let mut prices: Vec<(i64, i64, i64)> = Vec::with_capacity(req.item.len());
        for line in &req.item {
            let good = tables.cash_shop_item(line.wStoreIdx).ok_or(4)?;
            let table = line.byTblCode;
            let proto = tables.get_item_proto(table, line.wItemIdx).ok_or(11)?;
            if !proto.allows_race_sex(p.m_byRaceCode) {
                return Err(12);
            }
            let code = tables.item_code(table, line.wItemIdx).ok_or(11)?;
            if !good.m_bView || code.get(..7) != good.m_strCsItemCode.get(..7) {
                return Err(11);
            }
            let amount = u64::from(line.byOverlapNum);
            let stacks = IsOverLapItem(table);
            if amount > MAX_OVERLAP_STACK || (amount > 1 && !stacks) {
                return Err(6);
            }
            if line.nPrice != good.m_nCsPrice {
                return Err(5);
            }
            let limited = line.byEventType == LINE_LIMITED;
            let limited_sale = events.events[EVENT_LIMITED].ini.limited_sale;
            let shown = if limited { limited_sale } else { good.m_nCsDiscount as u8 };
            if line.byDiscount != shown {
                return Err(7);
            }
            if line.nEvent != good.m_nCsEvent {
                return Err(18);
            }
            if limited {
                let key = (table, line.wItemIdx);
                let taken = order.limited.iter().filter(|l| **l == key).count();
                let left = events.limited.iter().find(|l| (l.0, l.1) == key).map_or(0, |l| l.2);
                if usize::from(left) <= taken {
                    return Err(21);
                }
                order.limited.push(key);
            }
            match line.byEventType {
                LINE_DISCOUNT if !sales[EVENT_DISCOUNT] => return Err(18),
                LINE_SET if !sales[EVENT_SET] => return Err(18),
                LINE_ONE_ONE if !sales[EVENT_ONE_ONE] => return Err(18),
                LINE_LIMITED if !sales[EVENT_LIMITED] => return Err(22),
                LINE_SET if empty < 3 => return Err(16),
                LINE_ONE_ONE if empty < 2 => return Err(16),
                _ => {}
            }
            let mut off = 0;
            if line.byEventType == LINE_DISCOUNT {
                off = match line.byDiscount {
                    0xFF => i64::from(events.events[EVENT_DISCOUNT].ini.sale),
                    own => i64::from(own),
                };
            }
            if sales[EVENT_SET] && (1..=4).contains(&req.bySetKind) {
                off = i64::from(events.events[EVENT_SET].ini.set_sales[usize::from(req.bySetKind) - 1]);
            }
            if limited {
                off = i64::from(limited_sale);
            }
            let amount = amount.max(1);
            prices.push((i64::from(good.m_nCsPrice), amount as i64, off.min(100)));
            let item = _STORAGE_LIST_db_con {
                m_bLoad: true,
                m_byTableCode: table,
                m_wItemIndex: line.wItemIdx,
                m_dwDur: if stacks {
                    amount
                } else {
                    u64::from(tables.GetItemDurPoint(table, line.wItemIdx))
                },
                m_dwLv: GetBitAfterSetLimSocket(proto.max_upgrade_sockets),
                m_wSerial: crate::inventory::INVALID_ITEM_SERIAL,
                ..Default::default()
            };
            if line.byEventType == LINE_ONE_ONE {
                order.items.push(item.clone());
            }
            order.items.push(item);
        }

        let total: i64 = prices.iter().map(|(price, amount, _)| price * amount).sum();
        let mut costs: Vec<i64> = prices
            .iter()
            .map(|&(price, amount, off)| (price - percent_off(price, off)) * amount)
            .collect();
        // A fixed coupon goes to the first line that costs more than ten times its value and has
        // none yet; a per cent coupon counts for every line (`UseDiscountCoupon`, `.c:322705`).
        let mut used = vec![false; prices.len()];
        for coupon in &coupons {
            if coupon.percent {
                for (cost, &(price, amount, _)) in costs.iter_mut().zip(&prices) {
                    *cost = (*cost - percent_off(price, coupon.value) * amount).max(0);
                }
                continue;
            }
            let least = 10 * coupon.value;
            let line = prices.iter().zip(&used).position(|((price, n, _), used)| price * n > least && !used);
            let line = line.filter(|_| total > least).ok_or(19)?;
            used[line] = true;
            costs[line] -= coupon.value;
        }
        order.total_cash_cost = costs.iter().sum();
        // The billing database does not book empty orders.
        if order.total_cash_cost <= 0 {
            return Err(4);
        }
        Ok(order)
    }

    /// The order did not work: coupons and limited goods come back.
    fn undo_cash_order(&mut self, order: &PendingCashOrder, here: bool) {
        if here {
            self.players[usize::from(order.slot)].lock_items(&order.coupons, false);
        }
        for &(table, item) in &order.limited {
            if let Some(left) = self.m_CashEvents.limited_left(table, item) {
                *left = left.saturating_add(1);
            }
        }
    }

    /// Native: `_complete_tsk_cash_update` (`.c:319940`): `[57, 4]` with the items, or the error
    /// `[57, 0]`. Items that do not fit any more are paid back.
    pub fn complete_cash_shop_purchase(
        &mut self,
        id_world: zs_protocol::_CLID,
        order: PendingCashOrder,
        new_cash_balance: Result<i64, String>,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(order.slot);
        let here = self.users.get(idx).is_some_and(|u| {
            u.m_bActive && u.m_idWorld == id_world && u.m_dwAccountSerial == order.account_serial
        }) && self.players[idx].m_bLoad;
        let Ok(balance) = new_cash_balance else {
            self.undo_cash_order(&order, here);
            if here {
                out.push(Self::frame_for_slot(order.slot, cash_shop_error(1)));
            }
            return;
        };
        let p = &self.players[idx];
        let fits = here
            && p.m_dbInven.GetNumEmptyCon(p.active_inven_capacity()) >= order.items.len();
        if !fits {
            self.undo_cash_order(&order, here);
            self.m_DqsQueue.push(DqsRequest::RefundCashItems {
                id_world,
                account_serial: order.account_serial,
                char_serial: if here { self.players[idx].m_dwAvatorSerial } else { 0 },
                amount: order.total_cash_cost,
                order_ref: format!("refund:{}:{}", order.account_serial, order.request_id),
            });
            if here {
                out.push(Self::frame_for_slot(order.slot, cash_shop_error(15)));
            }
            return;
        }
        self.give_cash_goods(order, balance, out);
    }

    /// The items of a paid order, `[57, 4]`, and the new count of limited goods, `[57, 10]`.
    fn give_cash_goods(
        &mut self,
        order: PendingCashOrder,
        balance: i64,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let tables = self.data_tables.clone();
        let now = i64::from(zs_db::current_unix_u32());
        let p = &mut self.players[usize::from(order.slot)];
        for &serial in &order.coupons {
            let place = p.m_dbInven.GetPtrFromSerial(serial).map(|i| i.m_byStorageIndex);
            if let Some(place) = place {
                p.Emb_DelStorage(STORAGE_POS_INVEN, place);
            }
        }
        let mut item = Vec::with_capacity(order.items.len());
        for mut bought in order.items {
            if let Some(tables) = &tables {
                (bought.m_byCsMethod, bought.m_dwT) =
                    Self::time_limit_from_now(tables, bought.m_byTableCode, bought.m_wItemIndex);
            }
            let Some(at) = p.Emb_AddInven(bought) else { continue };
            let got = &p.m_dbInven.m_pStorageList[usize::from(at)];
            item.push(_result_csi_buy_zocl_item {
                byTblCode: got.m_byTableCode,
                wItemIdx: got.m_wItemIndex,
                dwDur: got.m_dwDur as u32,
                // The packet carries the number of sockets, not the packed state (`.c:331914`).
                dwUp: u32::from(GetItemUpgLimSocket(got.m_dwLv)),
                dwItemSerial: u32::from(got.m_wSerial),
                byCsMethod: got.m_byCsMethod,
                dwT: got.m_dwT,
            });
        }
        let nCashAmount = balance.clamp(0, i64::from(i32::MAX)) as i32;
        let bAdjustDiscount = self.m_CashEvents.runs(EVENT_DISCOUNT, now);
        let result = _result_csi_buy_zocl { nCashAmount, bAdjustDiscount, item };
        out.push(Self::frame_for_slot(order.slot, result.encode()));
        for (table, item) in order.limited {
            let left = self.m_CashEvents.limited_left(table, item).map_or(0, |l| *l);
            let mut body = vec![table];
            body.extend(u32::from(item).to_le_bytes());
            body.extend(left.to_le_bytes());
            self.tell_all(&RfFrame::new(57, 10, body), out);
        }
    }

    /// `BuyCashItemByGold = true` of `WorldInfo.ini`: the shop takes gold (`.c:326468`).
    pub(crate) fn buy_cash_items_with_gold(
        &mut self,
        slot: u16,
        req: &_request_csi_buy_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let order = match self.prepare_cash_shop_purchase(slot, 0, req) {
            None => return,
            Some(Err(code)) => {
                out.push(Self::frame_for_slot(slot, cash_shop_error(code)));
                return;
            }
            Some(Ok(order)) => order,
        };
        let idx = usize::from(slot);
        let left = i64::from(self.players[idx].m_dwGold) - order.total_cash_cost;
        let Ok(gold) = u32::try_from(left) else {
            self.undo_cash_order(&order, true);
            out.push(Self::frame_for_slot(slot, cash_shop_error(13)));
            return;
        };
        self.players[idx].m_dwGold = gold;
        self.give_cash_goods(order, left, out);
    }

    /// `[57, 2]`, the answer to `[57, 1]`: the cash of the account and the running sales.
    pub(crate) fn send_cash_goods(&self, slot: u16, balance: i64, out: &mut Vec<ClientGateCommand>) {
        let now = i64::from(zs_db::current_unix_u32());
        let events = &self.m_CashEvents;
        let sales: [bool; 4] = std::array::from_fn(|kind| events.runs(kind, now));
        let list = _result_csi_goods_list_zocl {
            nCashAmount: balance.clamp(0, i64::from(i32::MAX)) as i32,
            bAdjustDiscountRate: sales[EVENT_DISCOUNT],
            bOneNOne: sales[EVENT_ONE_ONE],
            bSetDiscount: sales[EVENT_SET],
            bySetDiscount: if sales[EVENT_SET] {
                events.events[EVENT_SET].ini.set_sales
            } else {
                [0; 4]
            },
            bLimSale: sales[EVENT_LIMITED],
            byLimDiscount: if sales[EVENT_LIMITED] {
                events.events[EVENT_LIMITED].ini.limited_sale
            } else {
                0
            },
        };
        out.push(Self::frame_for_slot(slot, list.encode()));
    }

    pub(crate) fn send_cash_balance(
        &self,
        id_world: zs_protocol::_CLID,
        account_serial: u32,
        balance: i64,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let user = self.users.get(usize::from(id_world.wIndex));
        if user.is_some_and(|u| {
            u.m_bActive && u.m_idWorld == id_world && u.m_dwAccountSerial == account_serial
        }) {
            self.send_cash_goods(id_world.wIndex, balance, out);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn at(unix: i64) -> [i32; 5] {
        parts_of(unix)
    }

    #[test]
    fn a_sale_warns_twice_and_comes_back_after_its_days() {
        let begin = unix_of([2026, 11, 30, 10, 0]).unwrap();
        let ini = CashEventIni {
            in_use: true,
            repeat: true,
            repeat_days: 2,
            times: [at(begin), at(begin + 7200), at(begin + 3 * 86_400)],
            ..Default::default()
        };
        let mut event = CashEvent::new(ini, begin - 60);
        assert_eq!(event.status, status::WAITS);
        let told = |event: &mut CashEvent, from: i64, to: i64| {
            (from..to).filter_map(|now| event.step(now, false).map(|s| (now - begin, s))).collect::<Vec<_>>()
        };
        assert_eq!(
            told(&mut event, begin - 60, begin + 7300),
            [(0, 2), (5400, 3), (6900, 4), (7200, 5)]
        );
        // The end of November plus two days is in December.
        assert_eq!((event.status, event.ini.times[0]), (status::WAITS, [2026, 12, 2, 10, 0]));
        let second = begin + 2 * 86_400;
        assert_eq!(told(&mut event, second, second + 7300).len(), 4);
        // The next one would start after the last day.
        told(&mut event, begin + 4 * 86_400, begin + 4 * 86_400 + 5);
        assert_eq!(event.status, status::EXPIRED);
    }

    #[test]
    fn discounts_round_to_tens() {
        assert_eq!(percent_off(330, 15), 50, "49 -> 5.4 -> 5 tens");
        assert_eq!(percent_off(1000, 30), 300);
        assert_eq!(percent_off(20, 10), 0);
    }
}
