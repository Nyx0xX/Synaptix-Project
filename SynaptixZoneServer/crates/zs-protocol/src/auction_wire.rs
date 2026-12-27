//! Unmanned trader (auction house) packets, major 30. All layouts are the packed structs of the
//! AoP 4.15 server; the line numbers point into its header (`.h`).
//!
//! Every list is written with only the entries in use, exactly like the native `size()` methods,
//! except the search result, which the server always sends in full (499 B, `.c:369186-369269`).

#![allow(non_snake_case, non_camel_case_types)]

use crate::economy_social_wire::{read_u16_le, read_u32_le, read_u8, write_cstr};
use crate::frame::RfFrame;
use crate::Result;

pub const MSG_TYPE_UNMANNED_TRADER: u8 = 30;
/// Entries of every list packet.
pub const MAX_TRADER_LIST: usize = 10;
const NAME_LEN: usize = 17;

fn frame(minor: u8, body: Vec<u8>) -> RfFrame {
    RfFrame::new(MSG_TYPE_UNMANNED_TRADER, minor, body)
}

macro_rules! put {
    ($out:ident, $($value:expr),+ $(,)?) => {
        $($out.extend_from_slice(&$value.to_le_bytes());)+
    };
}

/// C→S `[30, 3]` (`.h:84558`, 16 B): put a bag item up for sale.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _a_trade_reg_item_request_clzo {
    pub byStoreIndex: u8,
    pub wItemSerial: u16,
    pub byAmount: u8,
    pub byItemTableCode: u8,
    pub wItemIndex: u16,
    pub dwPrice: u32,
    pub byTax: u8,
    pub bUseNpcLink: i32,
}

impl _a_trade_reg_item_request_clzo {
    pub const WIRE_SIZE: usize = 16;

    pub fn decode(buf: &[u8]) -> Result<Self> {
        Ok(Self {
            byStoreIndex: read_u8(buf, 0)?,
            wItemSerial: read_u16_le(buf, 1)?,
            byAmount: read_u8(buf, 3)?,
            byItemTableCode: read_u8(buf, 4)?,
            wItemIndex: read_u16_le(buf, 5)?,
            dwPrice: read_u32_le(buf, 7)?,
            byTax: read_u8(buf, 11)?,
            bUseNpcLink: read_u32_le(buf, 12)? as i32,
        })
    }

    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(Self::WIRE_SIZE);
        put!(
            out,
            self.byStoreIndex,
            self.wItemSerial,
            self.byAmount,
            self.byItemTableCode,
            self.wItemIndex,
            self.dwPrice,
            self.byTax,
            self.bUseNpcLink,
        );
        frame(3, out)
    }
}

/// C→S `[30, 9]` (`.h:84445`, 12 B): change the price of a listing.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _a_trade_adjust_price_request_clzo {
    pub byStoreIndex: u8,
    pub wItemSerial: u16,
    pub dwNewPrice: u32,
    pub dwRegistSerial: u32,
    pub byTaxRate: u8,
}

impl _a_trade_adjust_price_request_clzo {
    pub fn decode(buf: &[u8]) -> Result<Self> {
        Ok(Self {
            byStoreIndex: read_u8(buf, 0)?,
            wItemSerial: read_u16_le(buf, 1)?,
            dwNewPrice: read_u32_le(buf, 3)?,
            dwRegistSerial: read_u32_le(buf, 7)?,
            byTaxRate: read_u8(buf, 11)?,
        })
    }

    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(12);
        put!(
            out,
            self.byStoreIndex,
            self.wItemSerial,
            self.dwNewPrice,
            self.dwRegistSerial,
            self.byTaxRate,
        );
        frame(9, out)
    }
}

/// C→S `[30, 11]` (`.h:84589`, 7 B): take a listing back.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _a_trade_clear_item_request_clzo {
    pub byStoreIndex: u8,
    pub wItemSerial: u16,
    pub dwRegistSerial: u32,
}

impl _a_trade_clear_item_request_clzo {
    pub fn decode(buf: &[u8]) -> Result<Self> {
        Ok(Self {
            byStoreIndex: read_u8(buf, 0)?,
            wItemSerial: read_u16_le(buf, 1)?,
            dwRegistSerial: read_u32_le(buf, 3)?,
        })
    }

    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(7);
        put!(out, self.byStoreIndex, self.wItemSerial, self.dwRegistSerial);
        frame(11, out)
    }
}

/// C→S `[30, 30]` (`.h:41122`, 93 B): buy up to ten listings of one category page.
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _unmannedtrader_buy_item_request_clzo {
    pub byDivision: u8,
    pub byClass: u8,
    pub bySubClass: u8,
    /// Version of the category the client last saw (`dwVer` of `[30, 33]`).
    pub dwVer: u32,
    pub byStoreIndex: u8,
    pub byNum: u8,
    /// `(dwRegistSerial, dwPrice)`.
    pub List: [(u32, u32); MAX_TRADER_LIST],
    pub bUseNpcLink: i32,
}

impl _unmannedtrader_buy_item_request_clzo {
    pub const WIRE_SIZE: usize = 93;

    pub fn decode(buf: &[u8]) -> Result<Self> {
        let mut List = [(0, 0); MAX_TRADER_LIST];
        for (i, entry) in List.iter_mut().enumerate() {
            *entry = (read_u32_le(buf, 9 + 8 * i)?, read_u32_le(buf, 13 + 8 * i)?);
        }
        Ok(Self {
            byDivision: read_u8(buf, 0)?,
            byClass: read_u8(buf, 1)?,
            bySubClass: read_u8(buf, 2)?,
            dwVer: read_u32_le(buf, 3)?,
            byStoreIndex: read_u8(buf, 7)?,
            byNum: read_u8(buf, 8)?,
            List,
            bUseNpcLink: read_u32_le(buf, 89)? as i32,
        })
    }

    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(Self::WIRE_SIZE);
        put!(
            out,
            self.byDivision,
            self.byClass,
            self.bySubClass,
            self.dwVer,
            self.byStoreIndex,
            self.byNum,
        );
        for (serial, price) in self.List {
            put!(out, serial, price);
        }
        put!(out, self.bUseNpcLink);
        frame(30, out)
    }
}

/// C→S `[30, 32]` (`.h:84597`, 14 B): one page of one category.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _unmannedtrader_search_list_request_clzo {
    pub byStoreIndex: u8,
    pub byDivision: u8,
    pub byClass: u8,
    pub bySubClass: u8,
    pub bySortType: u8,
    pub dwVer: u32,
    pub byPage: u8,
    pub bUseNpcLink: i32,
}

impl _unmannedtrader_search_list_request_clzo {
    pub fn decode(buf: &[u8]) -> Result<Self> {
        Ok(Self {
            byStoreIndex: read_u8(buf, 0)?,
            byDivision: read_u8(buf, 1)?,
            byClass: read_u8(buf, 2)?,
            bySubClass: read_u8(buf, 3)?,
            bySortType: read_u8(buf, 4)?,
            dwVer: read_u32_le(buf, 5)?,
            byPage: read_u8(buf, 9)?,
            bUseNpcLink: read_u32_le(buf, 10)? as i32,
        })
    }

    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(14);
        put!(
            out,
            self.byStoreIndex,
            self.byDivision,
            self.byClass,
            self.bySubClass,
            self.bySortType,
            self.dwVer,
            self.byPage,
            self.bUseNpcLink,
        );
        frame(32, out)
    }
}

/// Entry of `[30, 34]` (`.h:37629`, 15 B).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _re_regist_entry {
    pub bRegist: bool,
    pub wItemSerial: u16,
    pub byAmount: u8,
    pub byItemTableCode: u8,
    pub wItemIndex: u16,
    pub dwPrice: u32,
    pub dwRegistSerial: u32,
}

/// C→S `[30, 34]` (`.h:37641`, 152 B): answer to the expired listings of `[30, 27]`/`[30, 38]`.
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _unmannedtrader_re_regist_request_clzo {
    pub byTaxRate: u8,
    pub byRegedNum: u8,
    pub List: [_re_regist_entry; MAX_TRADER_LIST],
}

impl _unmannedtrader_re_regist_request_clzo {
    pub const WIRE_SIZE: usize = 152;

    pub fn decode(buf: &[u8]) -> Result<Self> {
        let mut List = [_re_regist_entry::default(); MAX_TRADER_LIST];
        for (i, entry) in List.iter_mut().enumerate() {
            let at = 2 + 15 * i;
            *entry = _re_regist_entry {
                bRegist: read_u8(buf, at)? != 0,
                wItemSerial: read_u16_le(buf, at + 1)?,
                byAmount: read_u8(buf, at + 3)?,
                byItemTableCode: read_u8(buf, at + 4)?,
                wItemIndex: read_u16_le(buf, at + 5)?,
                dwPrice: read_u32_le(buf, at + 7)?,
                dwRegistSerial: read_u32_le(buf, at + 11)?,
            };
        }
        Ok(Self {
            byTaxRate: read_u8(buf, 0)?,
            byRegedNum: read_u8(buf, 1)?,
            List,
        })
    }

    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(Self::WIRE_SIZE);
        put!(out, self.byTaxRate, self.byRegedNum);
        for e in self.List {
            put!(
                out,
                u8::from(e.bRegist),
                e.wItemSerial,
                e.byAmount,
                e.byItemTableCode,
                e.wItemIndex,
                e.dwPrice,
                e.dwRegistSerial,
            );
        }
        frame(34, out)
    }
}

/// S→C `[30, 9]` (`.h:85479`, 14 B): one of your items was sold while you are online.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _a_trade_sell_inform_zocl {
    pub wItemSerial: u16,
    pub dwAddDalant: u32,
    pub dwTaxDalant: u32,
    pub dwTotalDalant: u32,
}

impl _a_trade_sell_inform_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(14);
        put!(
            out,
            self.wItemSerial,
            self.dwAddDalant,
            self.dwTaxDalant,
            self.dwTotalDalant,
        );
        frame(9, out)
    }
}

/// S→C `[30, 10]` (`.h:41634`, 20 B). An error sends zeros after the code and `byTaxRate` 1.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _a_trade_adjust_price_result_zocl {
    pub byRetCode: u8,
    pub dwLeftDalant: u32,
    pub dwTax: u32,
    pub wItemSerial: u16,
    pub dwNewPrice: u32,
    pub dwRegistSerial: u32,
}

impl _a_trade_adjust_price_result_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(20);
        put!(
            out,
            self.byRetCode,
            1u8,
            self.dwLeftDalant,
            self.dwTax,
            self.wItemSerial,
            self.dwNewPrice,
            self.dwRegistSerial,
        );
        frame(10, out)
    }
}

/// S→C `[30, 12]` (`.h:32489`, 7 B).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _a_trade_clear_item_result_zocl {
    pub byRetCode: u8,
    pub wItemSerial: u16,
    pub dwRegistSerial: u32,
}

impl _a_trade_clear_item_result_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(7);
        put!(out, self.byRetCode, self.wItemSerial, self.dwRegistSerial);
        frame(12, out)
    }
}

/// S→C `[30, 24]` (`.h:38874`, 26 B): sales tax of the race and the guild that owns the market.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _atrade_taxrate_result_zocl {
    pub byTaxRate: u8,
    pub dwEmblemBack: u32,
    pub dwEmblemMark: u32,
    pub wszGuildName: String,
}

impl _atrade_taxrate_result_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(26);
        put!(out, self.byTaxRate, self.dwEmblemBack, self.dwEmblemMark);
        write_cstr(&mut out, &self.wszGuildName, NAME_LEN);
        frame(24, out)
    }
}

/// Entry of `[30, 25]` (`.h:39084`, 19 B).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _regist_item_entry {
    pub bWaitingRegister: bool,
    pub wItemSerial: u16,
    pub dwRegistSerial: u32,
    pub dwPrice: u32,
    pub dwLeftSec: u32,
    pub dwListIndex: u32,
}

/// S→C `[30, 25]` (`.h:39095`, 1 + 19 n B): your running listings.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _unmannedtrader_Regist_item_inform_zocl {
    pub List: Vec<_regist_item_entry>,
}

impl _unmannedtrader_Regist_item_inform_zocl {
    pub fn encode(&self) -> RfFrame {
        let num = self.List.len().min(MAX_TRADER_LIST);
        let mut out = vec![num as u8];
        for e in &self.List[..num] {
            put!(
                out,
                u8::from(e.bWaitingRegister),
                e.wItemSerial,
                e.dwRegistSerial,
                e.dwPrice,
                e.dwLeftSec,
                e.dwListIndex,
            );
        }
        frame(25, out)
    }
}

/// S→C `[30, 26]` (`.h:42090`, 13 + 10 n B): items sold while you were away.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _unmannedtrader_Sell_Wait_item_inform_zocl {
    pub dwCurInvenDalant: u32,
    /// `(wItemSerial, dwSellDalant after tax, dwTax)`.
    pub List: Vec<(u16, u32, u32)>,
}

impl _unmannedtrader_Sell_Wait_item_inform_zocl {
    pub fn encode(&self) -> RfFrame {
        let list = &self.List[..self.List.len().min(MAX_TRADER_LIST)];
        let sold = list.iter().fold(0u32, |sum, e| sum.saturating_add(e.1));
        let tax = list.iter().fold(0u32, |sum, e| sum.saturating_add(e.2));
        let mut out = vec![list.len() as u8];
        put!(out, sold, tax, self.dwCurInvenDalant);
        for (serial, dalant, tax) in list {
            put!(out, serial, dalant, tax);
        }
        frame(26, out)
    }
}

/// S→C `[30, 27]` (`.h:38193`, 11 B): one listing ran out while you are online.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _unmannedtrader_close_item_inform_zocl {
    pub wItemSerial: u16,
    pub dwRegistSerial: u32,
    pub dwPrice: u32,
}

impl _unmannedtrader_close_item_inform_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(11);
        put!(out, 1u8, self.wItemSerial, self.dwRegistSerial, self.dwPrice);
        frame(27, out)
    }
}

/// S→C `[30, 28]` (`.h:37547`, 25 B): the item is listed.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _unmannedtrader_regist_item_success_result_zocl {
    /// Serial of the stack the item was taken from.
    pub wItemSerial: u16,
    pub dwPrice: u32,
    pub dwRegedSerial: u32,
    pub dwListIndex: u32,
    pub dwTax: u32,
    pub dwLeftDalant: u32,
    /// Serial of the split-off stack, `0xFFFF` when the whole item was listed.
    pub wSepaSerial: u16,
    pub bySepaAmount: u8,
}

impl _unmannedtrader_regist_item_success_result_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(25);
        put!(
            out,
            self.wItemSerial,
            self.dwPrice,
            self.dwRegedSerial,
            self.dwListIndex,
            self.dwTax,
            self.dwLeftDalant,
            self.wSepaSerial,
            self.bySepaAmount,
        );
        frame(28, out)
    }
}

/// S→C `[30, 29]` (`.h:85471`, 7 B): the item was not listed.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _unmannedtrader_regist_item_error_result_zocl {
    pub byRet: u8,
    pub wItemSerial: u16,
    pub dwRetParam1: u32,
}

impl _unmannedtrader_regist_item_error_result_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(7);
        put!(out, self.byRet, self.wItemSerial, self.dwRetParam1);
        frame(29, out)
    }
}

/// Entry of `[30, 31]` (`.h:35120`, 22 B).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _buy_result_entry {
    pub byRet: u8,
    pub dwPrice: u32,
    pub wNewItemSerial: u16,
    pub byItemTableCode: u8,
    pub wItemIndex: u16,
    pub dwDur: u64,
    pub dwLv: u32,
}

/// S→C `[30, 31]` (`.h:35132`). `byRetCode` 0 (all bought) or `0xFF` (some or none bought) is
/// followed by the list (10 + 22 n B); every other code is sent alone (1 B, `.c:366205`).
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _unmannedtrader_buy_item_result_zocl {
    pub byRetCode: u8,
    pub dwPayDalant: u32,
    pub dwLeftDalant: u32,
    pub List: Vec<_buy_result_entry>,
}

impl _unmannedtrader_buy_item_result_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut out = vec![self.byRetCode];
        if matches!(self.byRetCode, 0 | 0xFF) {
            let num = self.List.len().min(MAX_TRADER_LIST);
            put!(out, self.dwPayDalant, self.dwLeftDalant, num as u8);
            for e in &self.List[..num] {
                put!(
                    out,
                    e.byRet,
                    e.dwPrice,
                    e.wNewItemSerial,
                    e.byItemTableCode,
                    e.wItemIndex,
                    e.dwDur,
                    e.dwLv,
                );
            }
        }
        frame(31, out)
    }
}

/// Entry of `[30, 33]` (`.h:42540`, 48 B).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _search_entry {
    pub dwRegistSerial: u32,
    pub byTableCode: u8,
    pub wItemIndex: u16,
    pub dwD: u64,
    pub dwU: u32,
    pub dwPrice: u32,
    pub dwOwner: u32,
    pub wszOwnerName: String,
    pub dwLeftSec: u32,
}

/// S→C `[30, 33]` (`.h:42554`, always 499 B).
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _unmannedtrader_search_list_result_zocl {
    pub byRet: u8,
    pub dwListIndex: u32,
    pub byDivision: u8,
    pub byClass: u8,
    pub bySubClass: u8,
    pub bySortType: u8,
    pub dwVer: u32,
    pub byPage: u8,
    pub dwMaxPage: u32,
    pub List: Vec<_search_entry>,
}

impl _unmannedtrader_search_list_result_zocl {
    pub const WIRE_SIZE: usize = 499;

    pub fn encode(&self) -> RfFrame {
        let num = self.List.len().min(MAX_TRADER_LIST);
        let mut out = Vec::with_capacity(Self::WIRE_SIZE);
        put!(
            out,
            self.byRet,
            self.dwListIndex,
            self.byDivision,
            self.byClass,
            self.bySubClass,
            self.bySortType,
            self.dwVer,
            self.byPage,
            self.dwMaxPage,
            num as u8,
        );
        for e in &self.List[..num] {
            put!(
                out,
                e.dwRegistSerial,
                e.byTableCode,
                e.wItemIndex,
                e.dwD,
                e.dwU,
                e.dwPrice,
                e.dwOwner,
            );
            write_cstr(&mut out, &e.wszOwnerName, NAME_LEN);
            put!(out, e.dwLeftSec);
        }
        out.resize(Self::WIRE_SIZE, 0);
        frame(33, out)
    }
}

/// Entry of `[30, 37]` (`.h:39917`, 20 B).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _re_regist_result_entry {
    pub byRet: u8,
    pub bRegist: bool,
    pub wItemSerial: u16,
    pub dwPrice: u32,
    pub dwRegedSerial: u32,
    pub dwListIndex: u32,
    pub dwTax: u32,
}

/// S→C `[30, 37]` (`.h:39929`, 5 + 20 n B).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _unmannedtrader_re_regist_result_zocl {
    pub dwLeftDalant: u32,
    pub List: Vec<_re_regist_result_entry>,
}

impl _unmannedtrader_re_regist_result_zocl {
    pub fn encode(&self) -> RfFrame {
        let num = self.List.len().min(MAX_TRADER_LIST);
        let mut out = Vec::with_capacity(5 + 20 * num);
        put!(out, self.dwLeftDalant, num as u8);
        for e in &self.List[..num] {
            put!(
                out,
                e.byRet,
                u8::from(e.bRegist),
                e.wItemSerial,
                e.dwPrice,
                e.dwRegedSerial,
                e.dwListIndex,
                e.dwTax,
            );
        }
        frame(37, out)
    }
}

/// S→C `[30, 38]` (`.h:38932`, 2 + 10 n B): listings that ran out while you were away.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _unmannedtrader_continue_item_inform_zocl {
    /// `(wItemSerial, dwRegistSerial, dwPrice)`.
    pub List: Vec<(u16, u32, u32)>,
}

impl _unmannedtrader_continue_item_inform_zocl {
    pub fn encode(&self) -> RfFrame {
        let num = self.List.len().min(MAX_TRADER_LIST);
        let mut out = vec![1, num as u8];
        for (serial, regist, price) in &self.List[..num] {
            put!(out, serial, regist, price);
        }
        frame(38, out)
    }
}

/// S→C `[30, 39]` (`.h:86611`, 1 B): the registration tax notice after login, always 1.
pub fn taxrate_inform_frame() -> RfFrame {
    frame(39, vec![1])
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn requests_have_the_native_sizes_and_round_trip() {
        let reg = _a_trade_reg_item_request_clzo {
            byStoreIndex: 1,
            wItemSerial: 77,
            byAmount: 5,
            byItemTableCode: 20,
            wItemIndex: 12,
            dwPrice: 250_000,
            byTax: 5,
            bUseNpcLink: 1,
        };
        let f = reg.encode();
        assert_eq!((f.type0, f.type1, f.payload.len()), (30, 3, 16));
        assert_eq!(_a_trade_reg_item_request_clzo::decode(&f.payload).unwrap(), reg);

        let price = _a_trade_adjust_price_request_clzo {
            byStoreIndex: 1,
            wItemSerial: 2,
            dwNewPrice: 3,
            dwRegistSerial: 4,
            byTaxRate: 5,
        };
        let f = price.encode();
        assert_eq!((f.type1, f.payload.len()), (9, 12));
        assert_eq!(_a_trade_adjust_price_request_clzo::decode(&f.payload).unwrap(), price);

        let clear = _a_trade_clear_item_request_clzo {
            byStoreIndex: 1,
            wItemSerial: 2,
            dwRegistSerial: 3,
        };
        let f = clear.encode();
        assert_eq!((f.type1, f.payload.len()), (11, 7));
        assert_eq!(_a_trade_clear_item_request_clzo::decode(&f.payload).unwrap(), clear);

        let mut buy = _unmannedtrader_buy_item_request_clzo {
            byDivision: 1,
            byClass: 2,
            bySubClass: 3,
            dwVer: 4,
            byStoreIndex: 5,
            byNum: 2,
            bUseNpcLink: 1,
            ..Default::default()
        };
        buy.List[0] = (6, 7);
        buy.List[9] = (8, 9);
        let f = buy.encode();
        assert_eq!((f.type1, f.payload.len()), (30, 93));
        assert_eq!(_unmannedtrader_buy_item_request_clzo::decode(&f.payload).unwrap(), buy);

        let search = _unmannedtrader_search_list_request_clzo {
            byStoreIndex: 1,
            byDivision: 2,
            byClass: 3,
            bySubClass: 4,
            bySortType: 5,
            dwVer: 6,
            byPage: 7,
            bUseNpcLink: 8,
        };
        let f = search.encode();
        assert_eq!((f.type1, f.payload.len()), (32, 14));
        assert_eq!(_unmannedtrader_search_list_request_clzo::decode(&f.payload).unwrap(), search);

        let mut again = _unmannedtrader_re_regist_request_clzo {
            byTaxRate: 1,
            byRegedNum: 1,
            ..Default::default()
        };
        again.List[0] = _re_regist_entry {
            bRegist: true,
            wItemSerial: 1,
            byAmount: 2,
            byItemTableCode: 3,
            wItemIndex: 4,
            dwPrice: 5,
            dwRegistSerial: 6,
        };
        let f = again.encode();
        assert_eq!((f.type1, f.payload.len()), (34, 152));
        assert_eq!(_unmannedtrader_re_regist_request_clzo::decode(&f.payload).unwrap(), again);
    }

    #[test]
    fn replies_have_the_native_sizes() {
        let regist = _regist_item_entry {
            bWaitingRegister: false,
            wItemSerial: 0,
            dwRegistSerial: 0,
            dwPrice: 0,
            dwLeftSec: 0,
            dwListIndex: 0,
        };
        let sizes = [
            (_unmannedtrader_Regist_item_inform_zocl { List: vec![regist; 10] }.encode(), 191),
            (_unmannedtrader_Regist_item_inform_zocl { List: vec![] }.encode(), 1),
            (
                _unmannedtrader_Sell_Wait_item_inform_zocl {
                    dwCurInvenDalant: 0,
                    List: vec![(1, 2, 3); 10],
                }
                .encode(),
                113,
            ),
            (_unmannedtrader_continue_item_inform_zocl { List: vec![(1, 2, 3); 10] }.encode(), 102),
            (
                _unmannedtrader_buy_item_result_zocl {
                    byRetCode: 0xFF,
                    List: vec![_buy_result_entry::default(); 10],
                    ..Default::default()
                }
                .encode(),
                230,
            ),
            (
                _unmannedtrader_buy_item_result_zocl { byRetCode: 52, ..Default::default() }
                    .encode(),
                1,
            ),
            (_unmannedtrader_search_list_result_zocl::default().encode(), 499),
            (_a_trade_adjust_price_result_zocl::default().encode(), 20),
            (
                _atrade_taxrate_result_zocl {
                    byTaxRate: 5,
                    dwEmblemBack: u32::MAX,
                    dwEmblemMark: u32::MAX,
                    wszGuildName: String::new(),
                }
                .encode(),
                26,
            ),
        ];
        for (frame, size) in sizes {
            assert_eq!(frame.payload.len(), size, "[30, {}]", frame.type1);
        }
    }

    #[test]
    fn a_search_entry_is_48_bytes() {
        let entry = _search_entry {
            dwRegistSerial: 1,
            byTableCode: 2,
            wItemIndex: 3,
            dwD: 4,
            dwU: 5,
            dwPrice: 6,
            dwOwner: 7,
            wszOwnerName: "Nyx".into(),
            dwLeftSec: 8,
        };
        let f = _unmannedtrader_search_list_result_zocl {
            List: vec![entry; 2],
            ..Default::default()
        }
        .encode();
        assert_eq!(f.payload[18], 2);
        assert_eq!(f.payload[19..23], [1, 0, 0, 0]);
        assert_eq!(f.payload[19 + 27..19 + 30], *b"Nyx");
        assert_eq!(f.payload[19 + 44], 8);
        assert_eq!(f.payload[19 + 48..19 + 52], [1, 0, 0, 0]);
    }
}
