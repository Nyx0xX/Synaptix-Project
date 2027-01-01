//! Direct trade `[18, *]` (server: `zs-sim/src/dtrade.rs`). The window's content is kept here: when a trade
//! is done the server sends only the money and the first new item serial, so the item book is changed from
//! what was in the window.

use crate::frame::WireMessage;
use crate::items::{ItemBook, STORAGE_BAG, STORAGE_FORCE};
use crate::packets::{
    build_dtrade_add_request, build_dtrade_answer_request, build_dtrade_ask_request, build_dtrade_bet_request,
    build_dtrade_cancel_request, build_dtrade_del_request, build_dtrade_lock_request, build_dtrade_ok_request,
    msg_type,
};
use serde::{Deserialize, Serialize};
use serde_json::Value;

pub const NAME: &str = "trade";
pub const MSG_TYPE: u8 = msg_type::DTRADE;
pub const PLACES: u8 = 15;

/// Why a window closed without a trade.
pub const CLOSED_BY_SELF: u8 = 0;
/// The other player cancelled, logged out or changed map.
pub const CLOSED_BY_OTHER: u8 = 1;
/// The server closed it: a refused step, no reason is sent.
pub const CLOSED_BY_SERVER: u8 = 2;

/// Items that stack (server: `IsOverLapItem`): part of a stack can be given, the rest stays.
pub fn stacks(table_code: u8) -> bool {
    matches!(table_code, 13 | 17 | 18 | 20 | 22 | 23 | 26 | 30 | 31 | 32 | 34 | 35)
}

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
#[serde(tag = "op", rename_all = "snake_case")]
pub enum TradeRequest {
    Ask { net_index: u16 },
    /// There is no "no": a request that is not answered is dropped.
    Answer { asker_index: u16, asker_serial: u32 },
    Put { place: u8, bag_serial: u16, amount: u8 },
    Take { place: u8 },
    /// `unit`: 0 Dalant, 1 gold. The whole offer, not an addition.
    Money { unit: u8, amount: u32 },
    Lock,
    Ok,
    Cancel,
}

#[derive(Debug, Clone, Copy, PartialEq, Serialize, Deserialize)]
pub struct Offer {
    pub place: u8,
    pub table_code: u8,
    pub item_index: u16,
    /// How many of a stack; for anything else the durability the item has.
    pub amount: u64,
    pub upgrade: u32,
    /// Own offers only, 0 on the other side.
    pub serial: u16,
    pub storage: u8,
}

#[derive(Debug, Clone, Default, PartialEq, Serialize, Deserialize)]
pub struct Window {
    pub peer_index: u16,
    pub peer_serial: u32,
    pub own: Vec<Offer>,
    pub other: Vec<Offer>,
    /// `[Dalant, gold]`
    pub own_money: [u32; 2],
    pub other_money: [u32; 2],
    pub own_locked: bool,
    pub other_locked: bool,
    pub own_ok: bool,
    pub other_ok: bool,
}

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub enum TradeEvent {
    Asked { asker_index: u16, serial: u32 },
    /// The window as it is now, after every change.
    Window { window: Window },
    /// `money` is `[Dalant, gold]` after a done trade, empty otherwise. `code`: one of the `CLOSED_*` numbers,
    /// 0 for a done trade.
    Closed { done: bool, code: u8, money: Vec<u32> },
    Refused { op: String, code: u8 },
}

#[derive(Debug, Clone, Copy)]
enum Pending {
    Put(Offer),
    Take(u8),
    Money(u8, u32),
}

#[derive(Debug, Default)]
pub struct Trade {
    window: Option<Window>,
    key: [u32; 4],
    pending: Vec<Pending>,
    /// Which of the two in `[18, 6]` is the other player.
    answered: bool,
}

fn u16_at(p: &[u8], o: usize) -> u16 {
    u16::from_le_bytes([p[o], p[o + 1]])
}
fn u32_at(p: &[u8], o: usize) -> u32 {
    u32::from_le_bytes([p[o], p[o + 1], p[o + 2], p[o + 3]])
}

impl Trade {
    /// The message for a request, `None` when it makes no sense now (the server would close the window).
    pub fn request(&mut self, data: &Value, items: &ItemBook) -> Option<WireMessage> {
        let request = TradeRequest::deserialize(data).ok()?;
        match request {
            TradeRequest::Ask { net_index } => {
                self.answered = false;
                return Some(build_dtrade_ask_request(net_index));
            }
            TradeRequest::Answer { asker_index, asker_serial } => {
                self.answered = true;
                return Some(build_dtrade_answer_request(asker_index, asker_serial));
            }
            _ => {}
        }
        let w = self.window.as_ref()?;
        match request {
            TradeRequest::Cancel => Some(build_dtrade_cancel_request()),
            TradeRequest::Lock if !w.own_locked => Some(build_dtrade_lock_request()),
            TradeRequest::Ok if w.own_locked && w.other_locked && !w.own_ok => Some(build_dtrade_ok_request(&self.key)),
            TradeRequest::Put { place, bag_serial, amount } if !w.own_locked => {
                let taken = |p: &Offer| p.place == place || p.serial == bag_serial;
                let waiting = self.pending.iter().any(|p| matches!(p, Pending::Put(o) if taken(o)));
                if place >= PLACES || w.own.iter().any(taken) || waiting {
                    return None;
                }
                let offer = offer_of(items, place, bag_serial, amount)?;
                self.pending.push(Pending::Put(offer));
                let sent = if stacks(offer.table_code) { amount } else { 1 };
                Some(build_dtrade_add_request(place, offer.storage, u32::from(bag_serial), sent))
            }
            TradeRequest::Take { place } if !w.own_locked && w.own.iter().any(|o| o.place == place) => {
                self.pending.push(Pending::Take(place));
                Some(build_dtrade_del_request(place))
            }
            TradeRequest::Money { unit, amount } if !w.own_locked && unit < 2 => {
                self.pending.push(Pending::Money(unit, amount));
                Some(build_dtrade_bet_request(unit, amount))
            }
            _ => None,
        }
    }

    fn take_pending(&mut self, wanted: impl Fn(&Pending) -> bool) -> Option<Pending> {
        let at = self.pending.iter().position(wanted)?;
        Some(self.pending.remove(at))
    }

    fn reset(&mut self) {
        self.window = None;
        self.pending.clear();
    }

    /// The events of a server message, and true when the item book changed.
    pub fn event(&mut self, sub_type: u8, p: &[u8], items: &mut ItemBook) -> (Vec<TradeEvent>, bool) {
        let mut out = Vec::new();
        let code = p.first().copied().unwrap_or(0);
        let mut items_changed = false;
        match sub_type {
            2 if code != 0 => out.push(TradeEvent::Refused { op: "ask".into(), code }),
            3 if p.len() >= 6 => out.push(TradeEvent::Asked { asker_index: u16_at(p, 0), serial: u32_at(p, 2) }),
            5 => out.push(TradeEvent::Refused { op: "answer".into(), code }),
            6 if p.len() >= 30 => {
                self.reset();
                for (i, k) in self.key.iter_mut().enumerate() {
                    *k = u32_at(p, 14 + i * 4);
                }
                // asker at 0, answerer at 7: the other one is the asker for the one who answered
                let o = if self.answered { 0 } else { 7 };
                let window = Window { peer_index: u16_at(p, o), peer_serial: u32_at(p, o + 2), ..Window::default() };
                self.window = Some(window.clone());
                out.push(TradeEvent::Window { window });
            }
            8 | 9 | 26 => {
                if self.window.is_some() {
                    self.reset();
                    let code = match sub_type {
                        8 => CLOSED_BY_SELF,
                        9 => CLOSED_BY_OTHER,
                        _ => CLOSED_BY_SERVER,
                    };
                    out.push(TradeEvent::Closed { done: false, code, money: Vec::new() });
                }
            }
            25 if p.len() >= 11 && self.window.is_some() => {
                let w = self.window.take().unwrap_or_default();
                self.reset();
                items_changed = give_and_take(items, &w, u16_at(p, 8));
                out.push(TradeEvent::Closed { done: true, code: 0, money: vec![u32_at(p, 0), u32_at(p, 4)] });
            }
            _ => {
                let put = (sub_type == 14).then(|| self.take_pending(|x| matches!(x, Pending::Put(_)))).flatten();
                let take = (sub_type == 17).then(|| self.take_pending(|x| matches!(x, Pending::Take(_)))).flatten();
                let money = (sub_type == 20).then(|| self.take_pending(|x| matches!(x, Pending::Money(..)))).flatten();
                let Some(w) = self.window.as_mut() else {
                    return (out, false);
                };
                let changed = match sub_type {
                    11 => { w.own_locked = true; true }
                    12 => { w.other_locked = true; true }
                    14 => match put {
                        Some(Pending::Put(offer)) => { w.own.push(offer); true }
                        _ => false,
                    },
                    // slot, table, index, dur u64, upgrade u32, amount, free places, method, time
                    15 if p.len() >= 18 => {
                        let table_code = p[1];
                        let dur = u64::from(u32_at(p, 4)) | (u64::from(u32_at(p, 8)) << 32);
                        w.other.retain(|o| o.place != p[0]);
                        w.other.push(Offer {
                            place: p[0],
                            table_code,
                            item_index: u16_at(p, 2),
                            amount: if stacks(table_code) { u64::from(p[16]) } else { dur },
                            upgrade: u32_at(p, 12),
                            serial: 0,
                            storage: STORAGE_BAG,
                        });
                        true
                    }
                    17 => match take {
                        Some(Pending::Take(place)) => { w.own.retain(|o| o.place != place); true }
                        _ => false,
                    },
                    18 => { w.other.retain(|o| o.place != code); true }
                    20 => match money {
                        Some(Pending::Money(unit, amount)) => { w.own_money[usize::from(unit & 1)] = amount; true }
                        _ => false,
                    },
                    21 if p.len() >= 5 && p[0] < 2 => { w.other_money[usize::from(p[0])] = u32_at(p, 1); true }
                    23 => { w.own_ok = true; true }
                    24 => { w.other_ok = true; true }
                    _ => false,
                };
                if changed {
                    w.own.sort_by_key(|o| o.place);
                    w.other.sort_by_key(|o| o.place);
                    out.push(TradeEvent::Window { window: w.clone() });
                }
            }
        }
        (out, items_changed)
    }
}

fn offer_of(items: &ItemBook, place: u8, serial: u16, amount: u8) -> Option<Offer> {
    if let Some(item) = items.bag.iter().find(|i| i.serial == serial) {
        let amount = if stacks(item.table_code) {
            (amount > 0 && u64::from(amount) <= item.amount).then_some(u64::from(amount))?
        } else {
            item.amount
        };
        return Some(Offer {
            place,
            table_code: item.table_code,
            item_index: item.item_index,
            amount,
            upgrade: item.upgrade,
            serial,
            storage: STORAGE_BAG,
        });
    }
    // A force from the force box arrives in the other player's bag as an item of table 15.
    let force = items.forces.iter().find(|f| f.serial == serial)?;
    Some(Offer {
        place,
        table_code: 15,
        item_index: force.force_index,
        amount: u64::from(force.exp),
        upgrade: 0x0FFF_FFFF,
        serial,
        storage: STORAGE_FORCE,
    })
}

/// What was offered leaves, what the other offered arrives; new serials count up from `first`.
fn give_and_take(items: &mut ItemBook, w: &Window, first: u16) -> bool {
    for offer in &w.own {
        items.give(offer.storage, offer.serial, offer.amount, stacks(offer.table_code));
    }
    let mut serial = first;
    for offer in &w.other {
        if serial == u16::MAX {
            serial = 0;
        }
        items.receive(serial, offer.table_code, offer.item_index, offer.amount, offer.upgrade);
        serial = serial.wrapping_add(1);
    }
    !w.own.is_empty() || !w.other.is_empty()
}

#[cfg(test)]
#[path = "trade_tests.rs"]
mod tests;
