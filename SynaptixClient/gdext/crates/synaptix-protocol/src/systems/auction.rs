//! Auction House / Unmanned Trader `[30, *]` (server: `zs-sim/src/auction.rs`, `zs-protocol/src/auction_wire.rs`).
//!
//! Strictly server-authoritative:
//! - Replaces legacy mismatched `[30, *]` decoders with the verified `auction_wire.rs` layouts (`[30, 3/9/10/11/12/23/24/25/26/27/28/29/30/31/32/33/34/37/38/39]`).
//! - Tracks per-session `tax_rate` from `[30, 24]` and updates `ItemBook` only after authoritative server replies:
//!   - `[30, 28]` partial stack split (`wSepaSerial != 0xFFFF`): splits `bySepaAmount` into `wSepaSerial`.
//!   - `[30, 31]` buy result: adds every bought item (`entry.ret == 0`) to `ItemBook.bag`.
//!   - `[30, 9]` online sale: removes sold `wItemSerial` from `ItemBook.bag`.
//! - `[30, 34]` always sends `bRegist = 0` (Claim / Unlock) because `zs-sim` returns `ERR_NO_REREGISTER (99)` on `bRegist != 0`.

use crate::frame::WireMessage;
use crate::items::{ItemBook, STORAGE_BAG};
use crate::packets::msg_type;
use serde::{Deserialize, Serialize};
use serde_json::Value;

pub const NAME: &str = "auction";
pub const MSG_TYPE: u8 = msg_type::AUCTION;
pub const MAX_TRADER_LIST: usize = 10;
pub const MAX_AUCTION_PRICE: u32 = 2_000_000_000;
pub const NAME_LEN: usize = 17;

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct BuyListing {
    pub regist_serial: u32,
    pub price: u32,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct ClaimItem {
    pub bag_serial: u16,
    pub amount: u8,
    pub table_code: u8,
    pub item_index: u16,
    pub price: u32,
    pub regist_serial: u32,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(tag = "op", rename_all = "snake_case")]
pub enum AuctionRequest {
    TaxRate,
    Search {
        store_index: u8,
        division: u8,
        class: u8,
        #[serde(default)]
        sub_class: u8,
        #[serde(default)]
        sort_type: u8,
        #[serde(default)]
        ver: u32,
        #[serde(default)]
        page: u8,
        #[serde(default)]
        use_npc_link: bool,
    },
    Register {
        store_index: u8,
        bag_serial: u16,
        amount: u8,
        price: u32,
        #[serde(default)]
        table_code: Option<u8>,
        #[serde(default)]
        item_index: Option<u16>,
        #[serde(default)]
        use_npc_link: bool,
    },
    AdjustPrice {
        store_index: u8,
        bag_serial: u16,
        regist_serial: u32,
        new_price: u32,
    },
    Cancel {
        store_index: u8,
        bag_serial: u16,
        regist_serial: u32,
    },
    Buy {
        store_index: u8,
        division: u8,
        class: u8,
        #[serde(default)]
        sub_class: u8,
        ver: u32,
        #[serde(default)]
        use_npc_link: bool,
        items: Vec<BuyListing>,
    },
    ClaimExpired {
        items: Vec<ClaimItem>,
    },
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct AuctionRow {
    pub regist_serial: u32,
    pub table_code: u8,
    pub item_index: u16,
    pub amount: u64,
    pub upgrade: u32,
    pub price: u32,
    pub owner_serial: u32,
    pub owner_name: String,
    pub left_sec: u32,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct OwnListing {
    pub waiting_register: bool,
    pub bag_serial: u16,
    pub regist_serial: u32,
    pub price: u32,
    pub left_sec: u32,
    pub list_index: u32,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct ExpiredListing {
    pub bag_serial: u16,
    pub regist_serial: u32,
    pub price: u32,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct BuyResultEntry {
    pub ret: u8,
    pub price: u32,
    pub new_serial: u16,
    pub table_code: u8,
    pub item_index: u16,
    pub amount: u64,
    pub upgrade: u32,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct ClaimResultEntry {
    pub ret: u8,
    pub re_registered: bool,
    pub bag_serial: u16,
    pub price: u32,
    pub regist_serial: u32,
    pub list_index: u32,
    pub tax: u32,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct OfflineSaleEntry {
    pub bag_serial: u16,
    pub sold_dalant_after_tax: u32,
    pub tax: u32,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub enum AuctionEvent {
    TaxRate {
        tax_rate: u8,
        emblem_back: u32,
        emblem_mark: u32,
        guild_name: String,
    },
    SearchPage {
        ret: u8,
        list_index: u32,
        division: u8,
        class: u8,
        sub_class: u8,
        sort_type: u8,
        ver: u32,
        page: u8,
        max_page: u32,
        rows: Vec<AuctionRow>,
    },
    OwnListings {
        active: Vec<OwnListing>,
    },
    RegisterResult {
        ok: bool,
        ret: u8,
        bag_serial: u16,
        regist_serial: u32,
        list_index: u32,
        price: u32,
        tax: u32,
        dalant: u32,
        sepa_serial: u16,
        sepa_amount: u8,
    },
    AdjustPriceResult {
        ret: u8,
        tax_rate: u8,
        dalant: u32,
        tax: u32,
        bag_serial: u16,
        new_price: u32,
        regist_serial: u32,
    },
    CancelResult {
        ret: u8,
        bag_serial: u16,
        regist_serial: u32,
    },
    BuyResult {
        ret: u8,
        pay_dalant: u32,
        dalant: u32,
        entries: Vec<BuyResultEntry>,
    },
    ClaimResult {
        dalant: u32,
        entries: Vec<ClaimResultEntry>,
    },
    SoldOnline {
        bag_serial: u16,
        added_dalant: u32,
        tax_dalant: u32,
        total_dalant: u32,
    },
    SoldOffline {
        total_sold: u32,
        total_tax: u32,
        dalant: u32,
        entries: Vec<OfflineSaleEntry>,
    },
    ExpiredOnline {
        flag: u8,
        bag_serial: u16,
        regist_serial: u32,
        price: u32,
    },
    ExpiredOffline {
        flag: u8,
        entries: Vec<ExpiredListing>,
    },
    FixedTaxNotice {
        enabled: bool,
    },
}

#[derive(Debug)]
pub struct Auction {
    tax_rate: u8,
}

impl Default for Auction {
    fn default() -> Self {
        Self { tax_rate: 5 }
    }
}

fn u16_at(p: &[u8], o: usize) -> u16 {
    u16::from_le_bytes([p[o], p[o + 1]])
}
fn u32_at(p: &[u8], o: usize) -> u32 {
    u32::from_le_bytes([p[o], p[o + 1], p[o + 2], p[o + 3]])
}
fn u64_at(p: &[u8], o: usize) -> u64 {
    u64::from_le_bytes([p[o], p[o + 1], p[o + 2], p[o + 3], p[o + 4], p[o + 5], p[o + 6], p[o + 7]])
}
fn decode_cstr(bytes: &[u8]) -> String {
    let end = bytes.iter().position(|&b| b == 0).unwrap_or(bytes.len());
    String::from_utf8_lossy(&bytes[..end]).into_owned()
}

/// Preview 0.1% registration / reprice fee (`price / 1000`, matching `auction.rs`).
pub fn preview_registration_fee(price: u32) -> u32 {
    price / 1000
}

impl Auction {
    pub fn request(&mut self, data: &Value, items: &ItemBook) -> Option<WireMessage> {
        let req = AuctionRequest::deserialize(data).ok()?;
        match req {
            AuctionRequest::TaxRate => Some(WireMessage {
                msg_type: MSG_TYPE,
                sub_type: 23,
                payload: Vec::new(),
            }),
            AuctionRequest::Search {
                store_index,
                division,
                class,
                sub_class,
                sort_type,
                ver,
                page,
                use_npc_link,
            } => {
                let mut payload = Vec::with_capacity(14);
                payload.push(store_index);
                payload.push(division);
                payload.push(class);
                payload.push(sub_class);
                payload.push(sort_type);
                payload.extend_from_slice(&ver.to_le_bytes());
                payload.push(page);
                payload.extend_from_slice(&(if use_npc_link { 1i32 } else { 0i32 }).to_le_bytes());
                Some(WireMessage {
                    msg_type: MSG_TYPE,
                    sub_type: 32,
                    payload,
                })
            }
            AuctionRequest::Register {
                store_index,
                bag_serial,
                amount,
                price,
                table_code,
                item_index,
                use_npc_link,
            } => {
                if amount == 0 || price == 0 || price > MAX_AUCTION_PRICE {
                    return None;
                }
                let bag_item = items.bag.iter().find(|i| i.serial == bag_serial);
                let (tc, idx) = match (bag_item, table_code, item_index) {
                    (Some(b), _, _) => (b.table_code, b.item_index),
                    (None, Some(tc), Some(idx)) => (tc, idx),
                    _ => return None,
                };
                let mut payload = Vec::with_capacity(16);
                payload.push(store_index);
                payload.extend_from_slice(&bag_serial.to_le_bytes());
                payload.push(amount);
                payload.push(tc);
                payload.extend_from_slice(&idx.to_le_bytes());
                payload.extend_from_slice(&price.to_le_bytes());
                payload.push(self.tax_rate);
                payload.extend_from_slice(&(if use_npc_link { 1i32 } else { 0i32 }).to_le_bytes());
                Some(WireMessage {
                    msg_type: MSG_TYPE,
                    sub_type: 3,
                    payload,
                })
            }
            AuctionRequest::AdjustPrice {
                store_index,
                bag_serial,
                regist_serial,
                new_price,
            } => {
                if new_price == 0 || new_price > MAX_AUCTION_PRICE {
                    return None;
                }
                let mut payload = Vec::with_capacity(12);
                payload.push(store_index);
                payload.extend_from_slice(&bag_serial.to_le_bytes());
                payload.extend_from_slice(&new_price.to_le_bytes());
                payload.extend_from_slice(&regist_serial.to_le_bytes());
                payload.push(self.tax_rate);
                Some(WireMessage {
                    msg_type: MSG_TYPE,
                    sub_type: 9,
                    payload,
                })
            }
            AuctionRequest::Cancel {
                store_index,
                bag_serial,
                regist_serial,
            } => {
                let mut payload = Vec::with_capacity(7);
                payload.push(store_index);
                payload.extend_from_slice(&bag_serial.to_le_bytes());
                payload.extend_from_slice(&regist_serial.to_le_bytes());
                Some(WireMessage {
                    msg_type: MSG_TYPE,
                    sub_type: 11,
                    payload,
                })
            }
            AuctionRequest::Buy {
                store_index,
                division,
                class,
                sub_class,
                ver,
                use_npc_link,
                items: list,
            } => {
                if list.is_empty() || list.len() > MAX_TRADER_LIST {
                    return None;
                }
                let mut payload = vec![0u8; 93];
                payload[0] = division;
                payload[1] = class;
                payload[2] = sub_class;
                payload[3..7].copy_from_slice(&ver.to_le_bytes());
                payload[7] = store_index;
                payload[8] = list.len() as u8;
                for (i, entry) in list.iter().enumerate() {
                    let o = 9 + i * 8;
                    payload[o..o + 4].copy_from_slice(&entry.regist_serial.to_le_bytes());
                    payload[o + 4..o + 8].copy_from_slice(&entry.price.to_le_bytes());
                }
                payload[89..93].copy_from_slice(&(if use_npc_link { 1i32 } else { 0i32 }).to_le_bytes());
                Some(WireMessage {
                    msg_type: MSG_TYPE,
                    sub_type: 30,
                    payload,
                })
            }
            AuctionRequest::ClaimExpired { items: list } => {
                if list.is_empty() || list.len() > MAX_TRADER_LIST {
                    return None;
                }
                let mut payload = vec![0u8; 152];
                payload[0] = self.tax_rate;
                payload[1] = list.len() as u8;
                for (i, entry) in list.iter().enumerate() {
                    let o = 2 + i * 15;
                    payload[o] = 0; // bRegist = false (claim/unlock; server returns 99 if true)
                    payload[o + 1..o + 3].copy_from_slice(&entry.bag_serial.to_le_bytes());
                    payload[o + 3] = entry.amount;
                    payload[o + 4] = entry.table_code;
                    payload[o + 5..o + 7].copy_from_slice(&entry.item_index.to_le_bytes());
                    payload[o + 7..o + 11].copy_from_slice(&entry.price.to_le_bytes());
                    payload[o + 11..o + 15].copy_from_slice(&entry.regist_serial.to_le_bytes());
                }
                Some(WireMessage {
                    msg_type: MSG_TYPE,
                    sub_type: 34,
                    payload,
                })
            }
        }
    }

    pub fn event(&mut self, sub: u8, p: &[u8], items: &mut ItemBook) -> (Vec<AuctionEvent>, bool) {
        match sub {
            // [30, 9] _a_trade_sell_inform_zocl (14B): online seller paid; remove bag item
            9 if p.len() >= 14 => {
                let bag_serial = u16_at(p, 0);
                let mut bag_changed = false;
                if let Some(bi) = items.bag.iter().find(|i| i.serial == bag_serial).copied() {
                    items.give(STORAGE_BAG, bag_serial, bi.amount, false);
                    bag_changed = true;
                }
                (
                    vec![AuctionEvent::SoldOnline {
                        bag_serial,
                        added_dalant: u32_at(p, 2),
                        tax_dalant: u32_at(p, 6),
                        total_dalant: u32_at(p, 10),
                    }],
                    bag_changed,
                )
            }
            // [30, 10] _a_trade_adjust_price_result_zocl (20B)
            10 if p.len() >= 20 => (
                vec![AuctionEvent::AdjustPriceResult {
                    ret: p[0],
                    tax_rate: p[1],
                    dalant: u32_at(p, 2),
                    tax: u32_at(p, 6),
                    bag_serial: u16_at(p, 10),
                    new_price: u32_at(p, 12),
                    regist_serial: u32_at(p, 16),
                }],
                false,
            ),
            // [30, 12] _a_trade_clear_item_result_zocl (7B)
            12 if p.len() >= 7 => (
                vec![AuctionEvent::CancelResult {
                    ret: p[0],
                    bag_serial: u16_at(p, 1),
                    regist_serial: u32_at(p, 3),
                }],
                false,
            ),
            // [30, 24] _atrade_taxrate_result_zocl (26B, no ret_code byte!)
            24 if p.len() >= 26 => {
                self.tax_rate = p[0];
                (
                    vec![AuctionEvent::TaxRate {
                        tax_rate: p[0],
                        emblem_back: u32_at(p, 1),
                        emblem_mark: u32_at(p, 5),
                        guild_name: decode_cstr(&p[9..26]),
                    }],
                    false,
                )
            }
            // [30, 25] active listings inform (1 + 19N B)
            25 if !p.is_empty() => {
                let n = usize::from(p[0]);
                let mut active = Vec::with_capacity(n);
                for i in 0..n {
                    let o = 1 + i * 19;
                    if o + 19 > p.len() {
                        break;
                    }
                    active.push(OwnListing {
                        waiting_register: p[o] != 0,
                        bag_serial: u16_at(p, o + 1),
                        regist_serial: u32_at(p, o + 3),
                        price: u32_at(p, o + 7),
                        left_sec: u32_at(p, o + 11),
                        list_index: u32_at(p, o + 15),
                    });
                }
                (vec![AuctionEvent::OwnListings { active }], false)
            }
            // [30, 26] offline sales settled inform (13 + 10N B)
            26 if p.len() >= 13 => {
                let n = usize::from(p[0]);
                let mut entries = Vec::with_capacity(n);
                for i in 0..n {
                    let o = 13 + i * 10;
                    if o + 10 > p.len() {
                        break;
                    }
                    entries.push(OfflineSaleEntry {
                        bag_serial: u16_at(p, o),
                        sold_dalant_after_tax: u32_at(p, o + 2),
                        tax: u32_at(p, o + 6),
                    });
                }
                (
                    vec![AuctionEvent::SoldOffline {
                        total_sold: u32_at(p, 1),
                        total_tax: u32_at(p, 5),
                        dalant: u32_at(p, 9),
                        entries,
                    }],
                    false,
                )
            }
            // [30, 27] online 72h expiry inform (11B)
            27 if p.len() >= 11 => (
                vec![AuctionEvent::ExpiredOnline {
                    flag: p[0],
                    bag_serial: u16_at(p, 1),
                    regist_serial: u32_at(p, 3),
                    price: u32_at(p, 7),
                }],
                false,
            ),
            // [30, 28] _unmannedtrader_regist_item_success_result_zocl (25B)
            28 if p.len() >= 25 => {
                let bag_serial = u16_at(p, 0);
                let sepa_serial = u16_at(p, 22);
                let sepa_amount = p[24];
                let mut bag_changed = false;
                if sepa_serial != 0xFFFF && sepa_amount > 0 {
                    if let Some(orig) = items.bag.iter().find(|i| i.serial == bag_serial).copied() {
                        items.give(STORAGE_BAG, bag_serial, u64::from(sepa_amount), true);
                        items.receive(
                            sepa_serial,
                            orig.table_code,
                            orig.item_index,
                            u64::from(sepa_amount),
                            orig.upgrade,
                        );
                        bag_changed = true;
                    }
                }
                (
                    vec![AuctionEvent::RegisterResult {
                        ok: true,
                        ret: 0,
                        bag_serial,
                        price: u32_at(p, 2),
                        regist_serial: u32_at(p, 6),
                        list_index: u32_at(p, 10),
                        tax: u32_at(p, 14),
                        dalant: u32_at(p, 18),
                        sepa_serial,
                        sepa_amount,
                    }],
                    bag_changed,
                )
            }
            // [30, 29] _unmannedtrader_regist_item_error_result_zocl (7B)
            29 if p.len() >= 3 => (
                vec![AuctionEvent::RegisterResult {
                    ok: false,
                    ret: p[0],
                    bag_serial: u16_at(p, 1),
                    regist_serial: 0,
                    list_index: 0,
                    price: 0,
                    tax: 0,
                    dalant: 0,
                    sepa_serial: 0xFFFF,
                    sepa_amount: 0,
                }],
                false,
            ),
            // [30, 31] _unmannedtrader_buy_item_result_zocl (1B or 10 + 22N B)
            31 if !p.is_empty() => {
                let ret = p[0];
                if (ret != 0 && ret != 0xFF) || p.len() < 10 {
                    return (
                        vec![AuctionEvent::BuyResult {
                            ret,
                            pay_dalant: 0,
                            dalant: 0,
                            entries: Vec::new(),
                        }],
                        false,
                    );
                }
                let pay_dalant = u32_at(p, 1);
                let dalant = u32_at(p, 5);
                let n = usize::from(p[9]).min(MAX_TRADER_LIST);
                let mut entries = Vec::with_capacity(n);
                let mut bag_changed = false;
                for i in 0..n {
                    let o = 10 + i * 22;
                    if o + 22 > p.len() {
                        break;
                    }
                    let e = BuyResultEntry {
                        ret: p[o],
                        price: u32_at(p, o + 1),
                        new_serial: u16_at(p, o + 5),
                        table_code: p[o + 7],
                        item_index: u16_at(p, o + 8),
                        amount: u64_at(p, o + 10),
                        upgrade: u32_at(p, o + 18),
                    };
                    if e.ret == 0 {
                        items.receive(e.new_serial, e.table_code, e.item_index, e.amount, e.upgrade);
                        bag_changed = true;
                    }
                    entries.push(e);
                }
                (
                    vec![AuctionEvent::BuyResult {
                        ret,
                        pay_dalant,
                        dalant,
                        entries,
                    }],
                    bag_changed,
                )
            }
            // [30, 33] _unmannedtrader_search_list_result_zocl (499B fixed, 10x48B @ offset 19)
            33 if p.len() >= 19 => {
                let ret = p[0];
                let list_index = u32_at(p, 1);
                let division = p[5];
                let class = p[6];
                let sub_class = p[7];
                let sort_type = p[8];
                let ver = u32_at(p, 9);
                let page = p[13];
                let max_page = u32_at(p, 14);
                let n = usize::from(p[18]).min(MAX_TRADER_LIST);
                let mut rows = Vec::with_capacity(n);
                for i in 0..n {
                    let o = 19 + i * 48;
                    if o + 48 > p.len() {
                        break;
                    }
                    rows.push(AuctionRow {
                        regist_serial: u32_at(p, o),
                        table_code: p[o + 4],
                        item_index: u16_at(p, o + 5),
                        amount: u64_at(p, o + 7),
                        upgrade: u32_at(p, o + 15),
                        price: u32_at(p, o + 19),
                        owner_serial: u32_at(p, o + 23),
                        owner_name: decode_cstr(&p[o + 27..o + 44]),
                        left_sec: u32_at(p, o + 44),
                    });
                }
                (
                    vec![AuctionEvent::SearchPage {
                        ret,
                        list_index,
                        division,
                        class,
                        sub_class,
                        sort_type,
                        ver,
                        page,
                        max_page,
                        rows,
                    }],
                    false,
                )
            }
            // [30, 37] _unmannedtrader_re_regist_result_zocl (5 + 20N B)
            37 if p.len() >= 5 => {
                let dalant = u32_at(p, 0);
                let n = usize::from(p[4]).min(MAX_TRADER_LIST);
                let mut entries = Vec::with_capacity(n);
                for i in 0..n {
                    let o = 5 + i * 20;
                    if o + 20 > p.len() {
                        break;
                    }
                    entries.push(ClaimResultEntry {
                        ret: p[o],
                        re_registered: p[o + 1] != 0,
                        bag_serial: u16_at(p, o + 2),
                        price: u32_at(p, o + 4),
                        regist_serial: u32_at(p, o + 8),
                        list_index: u32_at(p, o + 12),
                        tax: u32_at(p, o + 16),
                    });
                }
                (vec![AuctionEvent::ClaimResult { dalant, entries }], false)
            }
            // [30, 38] offline 72h expiry inform (2 + 10N B)
            38 if p.len() >= 2 => {
                let flag = p[0];
                let n = usize::from(p[1]);
                let mut entries = Vec::with_capacity(n);
                for i in 0..n {
                    let o = 2 + i * 10;
                    if o + 10 > p.len() {
                        break;
                    }
                    entries.push(ExpiredListing {
                        bag_serial: u16_at(p, o),
                        regist_serial: u32_at(p, o + 2),
                        price: u32_at(p, o + 6),
                    });
                }
                (vec![AuctionEvent::ExpiredOffline { flag, entries }], false)
            }
            // [30, 39] fixed registration tax notice (1B)
            39 if !p.is_empty() => (vec![AuctionEvent::FixedTaxNotice { enabled: p[0] != 0 }], false),
            _ => (Vec::new(), false),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;

    #[test]
    fn encodes_all_c2s_layouts_exact_sizes() {
        let mut ah = Auction::default();
        let mut items = ItemBook::default();
        items.receive(12, 6, 55, 1, 0x0FFF_FFFF);

        let tr = ah.request(&json!({"op": "tax_rate"}), &items).unwrap();
        assert_eq!((tr.msg_type, tr.sub_type, tr.payload.len()), (30, 23, 0));

        let sr = ah
            .request(
                &json!({"op": "search", "store_index": 1, "division": 2, "class": 3, "sub_class": 0, "sort_type": 1, "ver": 7, "page": 0}),
                &items,
            )
            .unwrap();
        assert_eq!((sr.msg_type, sr.sub_type, sr.payload.len()), (30, 32, 14));
        assert_eq!(u32_at(&sr.payload, 5), 7);

        let reg = ah
            .request(&json!({"op": "register", "store_index": 1, "bag_serial": 12, "amount": 1, "price": 50000}), &items)
            .unwrap();
        assert_eq!((reg.msg_type, reg.sub_type, reg.payload.len()), (30, 3, 16));
        assert_eq!(u16_at(&reg.payload, 1), 12);
        assert_eq!(reg.payload[4], 6);
        assert_eq!(u16_at(&reg.payload, 5), 55);
        assert_eq!(u32_at(&reg.payload, 7), 50000);

        let adj = ah
            .request(&json!({"op": "adjust_price", "store_index": 1, "bag_serial": 12, "regist_serial": 99, "new_price": 45000}), &items)
            .unwrap();
        assert_eq!((adj.msg_type, adj.sub_type, adj.payload.len()), (30, 9, 12));

        let can = ah
            .request(&json!({"op": "cancel", "store_index": 1, "bag_serial": 12, "regist_serial": 99}), &items)
            .unwrap();
        assert_eq!((can.msg_type, can.sub_type, can.payload.len()), (30, 11, 7));

        let buy = ah
            .request(
                &json!({"op": "buy", "store_index": 1, "division": 2, "class": 3, "ver": 7, "items": [{"regist_serial": 99, "price": 45000}]}),
                &items,
            )
            .unwrap();
        assert_eq!((buy.msg_type, buy.sub_type, buy.payload.len()), (30, 30, 93));
        assert_eq!(buy.payload[8], 1);
        assert_eq!(u32_at(&buy.payload, 9), 99);
        assert_eq!(u32_at(&buy.payload, 13), 45000);

        let clm = ah
            .request(
                &json!({"op": "claim_expired", "items": [{"bag_serial": 12, "amount": 1, "table_code": 6, "item_index": 55, "price": 45000, "regist_serial": 99}]}),
                &items,
            )
            .unwrap();
        assert_eq!((clm.msg_type, clm.sub_type, clm.payload.len()), (30, 34, 152));
        assert_eq!(clm.payload[1], 1);
        assert_eq!(clm.payload[2], 0); // bRegist = false
    }

    #[test]
    fn decodes_taxrate_search_page_and_updates_itembook_on_split_buy_sell() {
        let mut ah = Auction::default();
        let mut items = ItemBook::default();
        items.receive(10, 13, 0, 20, 0x0FFF_FFFF);

        // [30, 24] tax rate (no ret_code byte!)
        let mut tx = vec![0u8; 26];
        tx[0] = 8;
        tx[9..14].copy_from_slice(b"Alpha");
        let (evs, changed) = ah.event(24, &tx, &mut items);
        assert!(!changed);
        assert!(matches!(&evs[0], AuctionEvent::TaxRate { tax_rate: 8, guild_name, .. } if guild_name == "Alpha"));

        // [30, 28] partial stack split (20 -> 15 + new serial 50 with 5)
        let mut reg_ok = vec![0u8; 25];
        reg_ok[0..2].copy_from_slice(&10u16.to_le_bytes());
        reg_ok[2..6].copy_from_slice(&10000u32.to_le_bytes());
        reg_ok[6..10].copy_from_slice(&77u32.to_le_bytes());
        reg_ok[14..18].copy_from_slice(&10u32.to_le_bytes());
        reg_ok[18..22].copy_from_slice(&99990u32.to_le_bytes());
        reg_ok[22..24].copy_from_slice(&50u16.to_le_bytes());
        reg_ok[24] = 5;
        let (evs, changed) = ah.event(28, &reg_ok, &mut items);
        assert!(changed);
        assert!(matches!(evs[0], AuctionEvent::RegisterResult { ok: true, regist_serial: 77, sepa_serial: 50, .. }));
        assert_eq!(items.bag.iter().find(|i| i.serial == 10).unwrap().amount, 15);
        assert_eq!(items.bag.iter().find(|i| i.serial == 50).unwrap().amount, 5);

        // [30, 9] online sale removes serial 50 from bag
        let mut sold = vec![0u8; 14];
        sold[0..2].copy_from_slice(&50u16.to_le_bytes());
        sold[2..6].copy_from_slice(&9200u32.to_le_bytes());
        sold[6..10].copy_from_slice(&800u32.to_le_bytes());
        sold[10..14].copy_from_slice(&109190u32.to_le_bytes());
        let (evs, changed) = ah.event(9, &sold, &mut items);
        assert!(changed);
        assert!(matches!(evs[0], AuctionEvent::SoldOnline { bag_serial: 50, total_dalant: 109190, .. }));
        assert!(items.bag.iter().all(|i| i.serial != 50));

        // [30, 31] buy result adds new item 88 to bag
        let mut buy_ok = vec![0u8; 10 + 22];
        buy_ok[0] = 0;
        buy_ok[1..5].copy_from_slice(&5000u32.to_le_bytes());
        buy_ok[5..9].copy_from_slice(&45000u32.to_le_bytes());
        buy_ok[9] = 1;
        buy_ok[10] = 0;
        buy_ok[11..15].copy_from_slice(&5000u32.to_le_bytes());
        buy_ok[15..17].copy_from_slice(&88u16.to_le_bytes());
        buy_ok[17] = 6;
        buy_ok[18..20].copy_from_slice(&55u16.to_le_bytes());
        buy_ok[20..28].copy_from_slice(&1u64.to_le_bytes());
        buy_ok[28..32].copy_from_slice(&0x0FFF_FFFFu32.to_le_bytes());
        let (evs, changed) = ah.event(31, &buy_ok, &mut items);
        assert!(changed);
        assert!(matches!(evs[0], AuctionEvent::BuyResult { ret: 0, dalant: 45000, .. }));
        assert!(items.bag.iter().any(|i| i.serial == 88 && i.table_code == 6 && i.item_index == 55));

        // [30, 33] 499B search page with 1 row at offset 19
        let mut sp = vec![0u8; 499];
        sp[0] = 0;
        sp[5] = 2; // division
        sp[6] = 3; // class
        sp[9..13].copy_from_slice(&42u32.to_le_bytes()); // ver
        sp[13] = 0; // page
        sp[14..18].copy_from_slice(&1u32.to_le_bytes()); // max_page
        sp[18] = 1; // num
        sp[19..23].copy_from_slice(&77u32.to_le_bytes());
        sp[23] = 6;
        sp[24..26].copy_from_slice(&55u16.to_le_bytes());
        sp[26..34].copy_from_slice(&1u64.to_le_bytes());
        sp[38..42].copy_from_slice(&50000u32.to_le_bytes());
        sp[46..53].copy_from_slice(b"Testtwo");
        let (evs, _) = ah.event(33, &sp, &mut items);
        match &evs[0] {
            AuctionEvent::SearchPage { ret: 0, ver: 42, rows, .. } => {
                assert_eq!(rows.len(), 1);
                assert_eq!(rows[0].regist_serial, 77);
                assert_eq!(rows[0].price, 50000);
                assert_eq!(rows[0].owner_name, "Testtwo");
            }
            other => panic!("unexpected: {other:?}"),
        }
    }
}
