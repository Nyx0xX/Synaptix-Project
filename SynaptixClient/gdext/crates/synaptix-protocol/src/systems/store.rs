//! NPC Shop & Currency Exchange `[12, *]` (server: `zs-sim/src/item_store.rs`, `store_and_trunk.rs`, `economy.rs`).
//!
//! Strictly server-authoritative:
//! - Buy (`[12, 1]` -> `[12, 2]` / `[12, 3]`) caches the pending cart so `[12, 2]` adds the server-assigned
//!   `wSerial`s to `ItemBook` (nothing is added before `[12, 2]`).
//! - Sell (`[12, 4]` -> `[12, 5]`) caches the pending sell list so `[12, 5]` (`bSucc == 1`) updates `ItemBook`
//!   (nothing is removed before `[12, 5]`).
//! - Item Repair (`[12, 6]` / `[12, 7]`) is not yet implemented in `zs-sim` (`REPAIR_SUPPORTED = false`).

use crate::frame::WireMessage;
use crate::items::{ItemBook, STORAGE_BAG};
use crate::packets::msg_type;
use crate::systems::trade::stacks;
use serde::{Deserialize, Serialize};
use serde_json::Value;

pub const NAME: &str = "store";
pub const MSG_TYPE: u8 = msg_type::STORE;
pub const MAX_STORE_OFFERS: usize = 100;
pub const MAX_STORE_LIST: usize = 100;
pub const MAX_LIMIT_ITEMS: usize = 16;
pub const REPAIR_SUPPORTED: bool = false;

/// Verified `money_type` enum (`item_store.rs:207-237`). Unknown values fail closed (`None`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum MoneyType {
    Dalant,
    Gold,
    PvpCash,
    ProcessingPoint,
    KillPoint,
    GoldPoint,
}

impl MoneyType {
    /// Fail-closed mapping for `money_type` (`0..=6`). Any value `< 0` or `> 6` returns `None`.
    pub fn from_code(code: i32) -> Option<Self> {
        match code {
            0 => Some(Self::Dalant),
            1 => Some(Self::Gold),
            2 | 3 => Some(Self::PvpCash),
            4 => Some(Self::ProcessingPoint),
            5 => Some(Self::KillPoint),
            6 => Some(Self::GoldPoint),
            _ => None,
        }
    }
}

/// Preview of Dalant <-> Gold exchange (`10%` fee, exact match to `store_and_trunk.rs:479-541`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct ExchangePreview {
    pub rate: u32,
    pub cost: u32,
    pub receive: u32,
    pub fee: u32,
}

/// Compute exact exchange preview matching `pc_ExchangeDalantForGold` / `pc_ExchangeGoldForDalant`.
/// Returns `None` if `amount == 0` or (for Dalant -> Gold) `amount < clamped_rate`.
pub fn preview_exchange(to_gold: bool, amount: u32, exchange_rate: f32) -> Option<ExchangePreview> {
    if amount == 0 {
        return None;
    }
    let clamped = if exchange_rate.is_finite() {
        exchange_rate.clamp(1000.0, 3000.0) as u32
    } else {
        2000
    };
    if clamped == 0 {
        return None;
    }
    if to_gold {
        if amount < clamped {
            return None;
        }
        let price = amount - (amount % clamped);
        let gold = price / clamped;
        let fee = (f64::from(price) * 0.10).floor() as u32;
        let cost = price.checked_add(fee)?;
        Some(ExchangePreview {
            rate: clamped,
            cost,
            receive: gold,
            fee,
        })
    } else {
        let gross = clamped.checked_mul(amount)?;
        let fee = (f64::from(gross) * 0.10).floor() as u32;
        let receive = gross.saturating_sub(fee);
        Some(ExchangePreview {
            rate: clamped,
            cost: amount,
            receive,
            fee,
        })
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct BuyOffer {
    pub storage: u8,
    pub good_serial: u32,
    pub amount: u8,
    #[serde(default)]
    pub table_code: u8,
    #[serde(default)]
    pub item_index: u16,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct SellOffer {
    pub storage: u8,
    pub serial: u16,
    pub amount: u8,
}

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
#[serde(tag = "op", rename_all = "snake_case")]
pub enum StoreRequest {
    ListStores,
    QueryLimits {
        store_index: u32,
    },
    Buy {
        store_index: u32,
        #[serde(default)]
        use_npc_link: bool,
        items: Vec<BuyOffer>,
    },
    Sell {
        store_index: u32,
        #[serde(default)]
        use_npc_link: bool,
        items: Vec<SellOffer>,
    },
    Exchange {
        to_gold: bool,
        amount: u32,
    },
}

#[derive(Debug, Clone, Copy, PartialEq, Serialize, Deserialize)]
pub struct StorePos {
    pub store_index: u32,
    pub pos: [f32; 3],
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct LimitItem {
    pub limit_index: u32,
    pub left: u16,
}

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub enum StoreEvent {
    Stores {
        stores: Vec<StorePos>,
    },
    Limits {
        store_index: u32,
        items: Vec<LimitItem>,
    },
    EconomyRate {
        start: bool,
        exchange_rate: f32,
        tax_rate: f32,
        mgr_value: u16,
        guides: [u16; 3],
        ore_sell_rate: f32,
    },
    EconomyHistory {
        guides: [[u16; 12]; 3],
    },
    BuyResult {
        ok: bool,
        err: u8,
        dalant: u32,
        gold: u32,
        consumed_dalant: u32,
        consumed_gold: u32,
        pvp_cash: f64,
        act_points: [u32; 3],
        discount_rate: u8,
        new_serials: Vec<u16>,
    },
    SellResult {
        ok: bool,
        err: u8,
        dalant: u32,
        gold: u32,
        profit_dalant: u32,
        profit_gold: u32,
        discount_rate: u8,
    },
    ExchangeResult {
        err: u8,
        dalant: u32,
        gold: u32,
    },
}

#[derive(Debug, Default)]
pub struct Store {
    pending_buy: Vec<BuyOffer>,
    pending_sell: Vec<SellOffer>,
}

fn u16_at(p: &[u8], o: usize) -> u16 {
    u16::from_le_bytes([p[o], p[o + 1]])
}
fn u32_at(p: &[u8], o: usize) -> u32 {
    u32::from_le_bytes([p[o], p[o + 1], p[o + 2], p[o + 3]])
}
fn f32_at(p: &[u8], o: usize) -> f32 {
    f32::from_le_bytes([p[o], p[o + 1], p[o + 2], p[o + 3]])
}
fn f64_at(p: &[u8], o: usize) -> f64 {
    f64::from_le_bytes([p[o], p[o + 1], p[o + 2], p[o + 3], p[o + 4], p[o + 5], p[o + 6], p[o + 7]])
}

impl Store {
    pub fn request(&mut self, data: &Value, _items: &ItemBook) -> Option<WireMessage> {
        let req = StoreRequest::deserialize(data).ok()?;
        match req {
            StoreRequest::ListStores => Some(WireMessage {
                msg_type: MSG_TYPE,
                sub_type: 8,
                payload: Vec::new(),
            }),
            StoreRequest::QueryLimits { store_index } => Some(WireMessage {
                msg_type: MSG_TYPE,
                sub_type: 17,
                payload: store_index.to_le_bytes().to_vec(),
            }),
            StoreRequest::Buy {
                store_index,
                use_npc_link,
                items,
            } => {
                if items.is_empty() || items.len() > MAX_STORE_OFFERS {
                    return None;
                }
                let mut payload = Vec::with_capacity(9 + items.len() * 6);
                payload.extend_from_slice(&store_index.to_le_bytes());
                payload.push(items.len() as u8);
                payload.extend_from_slice(&(if use_npc_link { 1i32 } else { 0i32 }).to_le_bytes());
                for it in &items {
                    if it.amount == 0 {
                        return None;
                    }
                    payload.push(it.storage);
                    payload.extend_from_slice(&it.good_serial.to_le_bytes());
                    payload.push(it.amount);
                }
                self.pending_buy = items;
                Some(WireMessage {
                    msg_type: MSG_TYPE,
                    sub_type: 1,
                    payload,
                })
            }
            StoreRequest::Sell {
                store_index,
                use_npc_link,
                items,
            } => {
                if items.is_empty() || items.len() > MAX_STORE_OFFERS {
                    return None;
                }
                let mut payload = Vec::with_capacity(9 + items.len() * 4);
                payload.extend_from_slice(&store_index.to_le_bytes());
                payload.push(items.len() as u8);
                payload.extend_from_slice(&(if use_npc_link { 1i32 } else { 0i32 }).to_le_bytes());
                for it in &items {
                    if it.amount == 0 {
                        return None;
                    }
                    payload.push(it.storage);
                    payload.extend_from_slice(&it.serial.to_le_bytes());
                    payload.push(it.amount);
                }
                self.pending_sell = items;
                Some(WireMessage {
                    msg_type: MSG_TYPE,
                    sub_type: 4,
                    payload,
                })
            }
            StoreRequest::Exchange { to_gold, amount } => {
                if amount == 0 {
                    return None;
                }
                Some(WireMessage {
                    msg_type: MSG_TYPE,
                    sub_type: if to_gold { 10 } else { 11 },
                    payload: amount.to_le_bytes().to_vec(),
                })
            }
        }
    }

    /// Decode a `[12, sub]` server frame and apply authoritative `ItemBook` mutations on success.
    pub fn event(&mut self, sub_type: u8, p: &[u8], items: &mut ItemBook) -> (Vec<StoreEvent>, bool) {
        match sub_type {
            // [12, 2] _buy_store_success_zocl (50 + 7N B)
            2 if p.len() >= 50 => {
                let dalant = u32_at(p, 0);
                let gold = u32_at(p, 4);
                let consumed_dalant = u32_at(p, 8);
                let consumed_gold = u32_at(p, 12);
                let left_point = u32_at(p, 16);
                let act_points = [u32_at(p, 24), u32_at(p, 28), u32_at(p, 32)];
                let discount_rate = p[48];
                let count = usize::from(p[49]).min(MAX_STORE_OFFERS);
                if p.len() < 50 + count * 7 {
                    return (Vec::new(), false);
                }
                let mut new_serials = Vec::with_capacity(count);
                for i in 0..count {
                    new_serials.push(u16_at(p, 50 + i * 7));
                }
                let pending = std::mem::take(&mut self.pending_buy);
                let mut changed = false;
                if pending.len() == new_serials.len() {
                    for (offer, &serial) in pending.iter().zip(new_serials.iter()) {
                        if offer.storage == STORAGE_BAG && (offer.table_code != 0 || offer.item_index != 0) {
                            items.receive(
                                serial,
                                offer.table_code,
                                offer.item_index,
                                u64::from(offer.amount),
                                0,
                            );
                            changed = true;
                        }
                    }
                }
                (
                    vec![StoreEvent::BuyResult {
                        ok: true,
                        err: 0,
                        dalant,
                        gold,
                        consumed_dalant,
                        consumed_gold,
                        pvp_cash: f64::from(left_point),
                        act_points,
                        discount_rate,
                        new_serials,
                    }],
                    changed,
                )
            }
            // [12, 3] _buy_store_failure_zocl (29 B)
            3 if p.len() >= 29 => {
                self.pending_buy.clear();
                (
                    vec![StoreEvent::BuyResult {
                        ok: false,
                        err: p[28],
                        dalant: u32_at(p, 0),
                        gold: u32_at(p, 4),
                        consumed_dalant: 0,
                        consumed_gold: 0,
                        pvp_cash: f64_at(p, 8),
                        act_points: [u32_at(p, 16), u32_at(p, 20), u32_at(p, 24)],
                        discount_rate: 0,
                        new_serials: Vec::new(),
                    }],
                    false,
                )
            }
            // [12, 5] _sell_store_result_zocl (19 B)
            5 if p.len() >= 19 => {
                let ok = p[0] != 0;
                let dalant = u32_at(p, 1);
                let gold = u32_at(p, 5);
                let profit_dalant = u32_at(p, 9);
                let profit_gold = u32_at(p, 13);
                let discount_rate = p[17];
                let err = p[18];
                let pending = std::mem::take(&mut self.pending_sell);
                let mut changed = false;
                if ok {
                    for offer in pending {
                        let table_code = items
                            .bag
                            .iter()
                            .find(|b| b.serial == offer.serial)
                            .map(|b| b.table_code);
                        let is_stack = table_code.map(stacks).unwrap_or(false);
                        items.give(offer.storage, offer.serial, u64::from(offer.amount), is_stack);
                        changed = true;
                    }
                }
                (
                    vec![StoreEvent::SellResult {
                        ok,
                        err,
                        dalant,
                        gold,
                        profit_dalant,
                        profit_gold,
                        discount_rate,
                    }],
                    changed,
                )
            }
            // [12, 9] _store_list_result_zocl (1 + 16N B)
            9 if !p.is_empty() => {
                let count = usize::from(p[0]).min(MAX_STORE_LIST);
                if p.len() < 1 + count * 16 {
                    return (Vec::new(), false);
                }
                let mut stores = Vec::with_capacity(count);
                for i in 0..count {
                    let o = 1 + i * 16;
                    stores.push(StorePos {
                        store_index: u32_at(p, o),
                        pos: [f32_at(p, o + 4), f32_at(p, o + 8), f32_at(p, o + 12)],
                    });
                }
                (vec![StoreEvent::Stores { stores }], false)
            }
            // [12, 13] _exchange_money_result_zocl (9 B)
            13 if p.len() >= 9 => (
                vec![StoreEvent::ExchangeResult {
                    err: p[0],
                    dalant: u32_at(p, 1),
                    gold: u32_at(p, 5),
                }],
                false,
            ),
            // [12, 14] _economy_history_inform_zocl (72 B: [[u16; 12]; 3])
            14 if p.len() >= 72 => {
                let mut guides = [[0u16; 12]; 3];
                for (r, row) in guides.iter_mut().enumerate() {
                    for (d, cell) in row.iter_mut().enumerate() {
                        *cell = u16_at(p, (r * 12 + d) * 2);
                    }
                }
                (vec![StoreEvent::EconomyHistory { guides }], false)
            }
            // [12, 15] _economy_rate_inform_zocl (21 B)
            15 if p.len() >= 21 => (
                vec![StoreEvent::EconomyRate {
                    start: p[0] != 0,
                    exchange_rate: f32_at(p, 1),
                    tax_rate: f32_at(p, 5),
                    mgr_value: u16_at(p, 9),
                    guides: [u16_at(p, 11), u16_at(p, 13), u16_at(p, 15)],
                    ore_sell_rate: f32_at(p, 17),
                }],
                false,
            ),
            // [12, 18] _limit_item_num_info_zocl (5 + 6N B)
            18 if p.len() >= 5 => {
                let store_index = u32_at(p, 0);
                let count = usize::from(p[4]).min(MAX_LIMIT_ITEMS);
                if p.len() < 5 + count * 6 {
                    return (Vec::new(), false);
                }
                let mut limit_items = Vec::with_capacity(count);
                for i in 0..count {
                    let o = 5 + i * 6;
                    limit_items.push(LimitItem {
                        limit_index: u32_at(p, o),
                        left: u16_at(p, o + 4),
                    });
                }
                (
                    vec![StoreEvent::Limits {
                        store_index,
                        items: limit_items,
                    }],
                    false,
                )
            }
            _ => (Vec::new(), false),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;

    #[test]
    fn money_type_maps_known_codes_and_fails_closed() {
        assert_eq!(MoneyType::from_code(0), Some(MoneyType::Dalant));
        assert_eq!(MoneyType::from_code(1), Some(MoneyType::Gold));
        assert_eq!(MoneyType::from_code(2), Some(MoneyType::PvpCash));
        assert_eq!(MoneyType::from_code(3), Some(MoneyType::PvpCash));
        assert_eq!(MoneyType::from_code(4), Some(MoneyType::ProcessingPoint));
        assert_eq!(MoneyType::from_code(5), Some(MoneyType::KillPoint));
        assert_eq!(MoneyType::from_code(6), Some(MoneyType::GoldPoint));
        assert_eq!(MoneyType::from_code(-1), None);
        assert_eq!(MoneyType::from_code(7), None);
        assert_eq!(MoneyType::from_code(99), None);
    }

    #[test]
    fn exchange_preview_matches_10_percent_server_formula() {
        // Dalant -> Gold at rate 2000: 4500 truncates to 4000 -> 2 gold, 10% fee = 400, total cost = 4400
        let d2g = preview_exchange(true, 4500, 2000.0).unwrap();
        assert_eq!(d2g, ExchangePreview { rate: 2000, cost: 4400, receive: 2, fee: 400 });
        assert!(preview_exchange(true, 1999, 2000.0).is_none());
        assert!(preview_exchange(true, 0, 2000.0).is_none());

        // Gold -> Dalant at rate 2000: 5 gold -> gross 10000, 10% fee = 1000, net = 9000
        let g2d = preview_exchange(false, 5, 2000.0).unwrap();
        assert_eq!(g2d, ExchangePreview { rate: 2000, cost: 5, receive: 9000, fee: 1000 });
        assert!(preview_exchange(false, 0, 2000.0).is_none());

        // Rate clamping (1000..=3000)
        assert_eq!(preview_exchange(false, 1, 500.0).unwrap().rate, 1000);
        assert_eq!(preview_exchange(false, 1, 9000.0).unwrap().rate, 3000);
    }

    #[test]
    fn store_list_and_limits_roundtrip() {
        let mut s = Store::default();
        let mut items = ItemBook::default();

        let msg = s.request(&json!({"op": "list_stores"}), &items).unwrap();
        assert_eq!((msg.msg_type, msg.sub_type, msg.payload.len()), (12, 8, 0));

        let mut p9 = vec![2u8];
        p9.extend_from_slice(&10u32.to_le_bytes());
        p9.extend_from_slice(&1.5f32.to_le_bytes());
        p9.extend_from_slice(&2.5f32.to_le_bytes());
        p9.extend_from_slice(&(-3.0f32).to_le_bytes());
        p9.extend_from_slice(&22u32.to_le_bytes());
        p9.extend_from_slice(&0.0f32.to_le_bytes());
        p9.extend_from_slice(&0.0f32.to_le_bytes());
        p9.extend_from_slice(&0.0f32.to_le_bytes());
        let (evs, ch) = s.event(9, &p9, &mut items);
        assert!(!ch);
        assert_eq!(
            evs,
            vec![StoreEvent::Stores {
                stores: vec![
                    StorePos { store_index: 10, pos: [1.5, 2.5, -3.0] },
                    StorePos { store_index: 22, pos: [0.0, 0.0, 0.0] },
                ]
            }]
        );

        let lmsg = s.request(&json!({"op": "query_limits", "store_index": 10}), &items).unwrap();
        assert_eq!((lmsg.msg_type, lmsg.sub_type), (12, 17));
        assert_eq!(lmsg.payload, 10u32.to_le_bytes());

        let mut p18 = Vec::new();
        p18.extend_from_slice(&10u32.to_le_bytes());
        p18.push(1);
        p18.extend_from_slice(&77u32.to_le_bytes());
        p18.extend_from_slice(&5u16.to_le_bytes());
        let (evs18, _) = s.event(18, &p18, &mut items);
        assert_eq!(
            evs18,
            vec![StoreEvent::Limits {
                store_index: 10,
                items: vec![LimitItem { limit_index: 77, left: 5 }]
            }]
        );
    }

    #[test]
    fn buy_success_failure_and_item_book_sync() {
        let mut s = Store::default();
        let mut items = ItemBook::default();

        let msg = s
            .request(
                &json!({
                    "op": "buy",
                    "store_index": 3,
                    "use_npc_link": false,
                    "items": [{"storage": 0, "good_serial": 12, "amount": 5, "table_code": 13, "item_index": 0}]
                }),
                &items,
            )
            .unwrap();
        assert_eq!((msg.msg_type, msg.sub_type, msg.payload.len()), (12, 1, 15));
        assert_eq!(u32_at(&msg.payload, 0), 3);
        assert_eq!(msg.payload[4], 1);
        assert_eq!(u32_at(&msg.payload, 5), 0);
        assert_eq!(msg.payload[9], 0);
        assert_eq!(u32_at(&msg.payload, 10), 12);
        assert_eq!(msg.payload[14], 5);

        // [12, 2] success (50 + 7*1 = 57 B)
        let mut p2 = vec![0u8; 57];
        p2[0..4].copy_from_slice(&9500u32.to_le_bytes());
        p2[4..8].copy_from_slice(&100u32.to_le_bytes());
        p2[8..12].copy_from_slice(&500u32.to_le_bytes());
        p2[48] = 5;
        p2[49] = 1;
        p2[50..52].copy_from_slice(&321u16.to_le_bytes());
        let (evs, ch) = s.event(2, &p2, &mut items);
        assert!(ch);
        assert_eq!(items.bag.len(), 1);
        assert_eq!(items.bag[0].serial, 321);
        assert_eq!(items.bag[0].amount, 5);
        assert!(matches!(
            evs[0],
            StoreEvent::BuyResult { ok: true, err: 0, dalant: 9500, gold: 100, discount_rate: 5, .. }
        ));

        // [12, 3] failure (29 B) — insufficient Dalant (13)
        let mut p3 = vec![0u8; 29];
        p3[0..4].copy_from_slice(&9500u32.to_le_bytes());
        p3[28] = 13;
        let (evs3, ch3) = s.event(3, &p3, &mut items);
        assert!(!ch3);
        assert!(matches!(evs3[0], StoreEvent::BuyResult { ok: false, err: 13, .. }));
    }

    #[test]
    fn sell_and_exchange_and_economy_rate_roundtrip() {
        let mut s = Store::default();
        let mut items = ItemBook::default();
        items.receive(77, 13, 0, 10, 0); // stackable potion x10

        // Sell 4 of 10 -> 6 remain after [12, 5] bSucc=1
        let smsg = s
            .request(
                &json!({
                    "op": "sell",
                    "store_index": 3,
                    "use_npc_link": false,
                    "items": [{"storage": 0, "serial": 77, "amount": 4}]
                }),
                &items,
            )
            .unwrap();
        assert_eq!((smsg.msg_type, smsg.sub_type, smsg.payload.len()), (12, 4, 13));

        let mut p5 = vec![0u8; 19];
        p5[0] = 1;
        p5[1..5].copy_from_slice(&12000u32.to_le_bytes());
        p5[9..13].copy_from_slice(&2500u32.to_le_bytes());
        let (evs5, ch5) = s.event(5, &p5, &mut items);
        assert!(ch5);
        assert_eq!(items.bag[0].amount, 6);
        assert!(matches!(evs5[0], StoreEvent::SellResult { ok: true, err: 0, dalant: 12000, profit_dalant: 2500, .. }));

        // Exchange [12, 10] / [12, 11] -> [12, 13]
        assert!(s.request(&json!({"op": "exchange", "to_gold": true, "amount": 0}), &items).is_none());
        let ex1 = s.request(&json!({"op": "exchange", "to_gold": true, "amount": 4000}), &items).unwrap();
        assert_eq!((ex1.msg_type, ex1.sub_type), (12, 10));
        let ex2 = s.request(&json!({"op": "exchange", "to_gold": false, "amount": 2}), &items).unwrap();
        assert_eq!((ex2.msg_type, ex2.sub_type), (12, 11));

        let mut p13 = vec![0u8; 9];
        p13[0] = 13; // not near bank
        p13[1..5].copy_from_slice(&12000u32.to_le_bytes());
        p13[5..9].copy_from_slice(&50u32.to_le_bytes());
        let (evs13, _) = s.event(13, &p13, &mut items);
        assert_eq!(evs13, vec![StoreEvent::ExchangeResult { err: 13, dalant: 12000, gold: 50 }]);

        // Economy rate [12, 15] (21 B) & history [12, 14] (72 B)
        let mut p15 = vec![0u8; 21];
        p15[0] = 1;
        p15[1..5].copy_from_slice(&2000.0f32.to_le_bytes());
        p15[5..9].copy_from_slice(&0.10f32.to_le_bytes());
        p15[9..11].copy_from_slice(&100u16.to_le_bytes());
        p15[11..13].copy_from_slice(&10u16.to_le_bytes());
        p15[13..15].copy_from_slice(&20u16.to_le_bytes());
        p15[15..17].copy_from_slice(&30u16.to_le_bytes());
        p15[17..21].copy_from_slice(&1.25f32.to_le_bytes());
        let (evs15, _) = s.event(15, &p15, &mut items);
        assert!(matches!(
            evs15[0],
            StoreEvent::EconomyRate { start: true, mgr_value: 100, guides: [10, 20, 30], .. }
        ));

        let mut p14 = vec![0u8; 72];
        p14[0..2].copy_from_slice(&555u16.to_le_bytes());
        let (evs14, _) = s.event(14, &p14, &mut items);
        assert!(matches!(evs14[0], StoreEvent::EconomyHistory { guides } if guides[0][0] == 555));
    }
}
