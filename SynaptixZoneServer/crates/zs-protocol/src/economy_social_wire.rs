//! Milestone 9 (`M9`) Economy-Social Wire Codecs:
//! - P2P Direct Trade (`CDTrade` / `CPlayer::pc_DTrade*`, Major `18`)
//! - Unmanned Trader / Auction House (`CUnmannedTraderController`, Major `30`)
//! - Post / Mail (`CPostData` / `CPlayer::pc_Post*`, Major `58`)
//!
//! Verified 1:1 against `ZoneServer_Regular_1_0_x64 (Default).exe` (`CNetworkEX::ClientLineAnalysis`
//! @ `0x14016EE90`, `ImageBase = 0x140000000`).

#![allow(non_snake_case, non_camel_case_types)]

use crate::frame::RfFrame;
use crate::{ProtocolError, Result, _CLID};

pub const MSG_TYPE_DTRADE: u8 = 18;
pub const MSG_TYPE_UNMANNED_TRADER: u8 = 30;
pub const MSG_TYPE_POST: u8 = 58;

pub const MAX_DTRADE_SLOTS: usize = 15;
pub const MAX_POST_TITLE_LEN: usize = 21;
pub const MAX_POST_CONTENT_LEN: usize = 201;

fn read_u8(buf: &[u8], off: usize) -> Result<u8> {
    buf.get(off)
        .copied()
        .ok_or(ProtocolError::TruncatedFrame {
            expected: off + 1,
            actual: buf.len(),
        })
}

fn read_u16_le(buf: &[u8], off: usize) -> Result<u16> {
    let b = buf.get(off..off + 2).ok_or(ProtocolError::TruncatedFrame {
        expected: off + 2,
        actual: buf.len(),
    })?;
    Ok(u16::from_le_bytes([b[0], b[1]]))
}

fn read_u32_le(buf: &[u8], off: usize) -> Result<u32> {
    let b = buf.get(off..off + 4).ok_or(ProtocolError::TruncatedFrame {
        expected: off + 4,
        actual: buf.len(),
    })?;
    Ok(u32::from_le_bytes([b[0], b[1], b[2], b[3]]))
}

fn read_cstr(buf: &[u8], off: usize, max_len: usize) -> Result<String> {
    let slice = buf
        .get(off..off + max_len)
        .ok_or(ProtocolError::TruncatedFrame {
            expected: off + max_len,
            actual: buf.len(),
        })?;
    let end = slice.iter().position(|&b| b == 0).unwrap_or(max_len);
    Ok(String::from_utf8_lossy(&slice[..end]).into_owned())
}

fn write_cstr(out: &mut Vec<u8>, s: &str, fixed_len: usize) {
    let bytes = s.as_bytes();
    let copy_len = bytes.len().min(fixed_len.saturating_sub(1));
    out.extend_from_slice(&bytes[..copy_len]);
    for _ in copy_len..fixed_len {
        out.push(0);
    }
}

// ============================================================================
// 1. P2P Direct Trade (`CDTrade`, Major `18`)
// ============================================================================

/// C→S `[18, 1]` `CNetworkEX::DTradeAskRequest` (`0x140167F20`, `2B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _d_trade_ask_request_clzo {
    pub wDstIndex: u16,
}

impl _d_trade_ask_request_clzo {
    pub fn decode(buf: &[u8]) -> Result<Self> {
        Ok(Self {
            wDstIndex: read_u16_le(buf, 0)?,
        })
    }

    pub fn encode(&self) -> RfFrame {
        RfFrame::new(MSG_TYPE_DTRADE, 1, self.wDstIndex.to_le_bytes().to_vec())
    }
}

/// S→C `[18, 2]` trade ask result (`1B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _d_trade_ask_result_zocl {
    pub byErrCode: u8,
}

impl _d_trade_ask_result_zocl {
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(MSG_TYPE_DTRADE, 2, vec![self.byErrCode])
    }
}

/// S→C `[18, 3]` (`6B`, `_d_trade_ask_inform_zocl`, `.exe.c:107354`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _d_trade_ask_inform_zocl {
    pub idAsker: _CLID,
}

impl _d_trade_ask_inform_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(6);
        out.extend_from_slice(&self.idAsker.wIndex.to_le_bytes());
        out.extend_from_slice(&self.idAsker.dwSerial.to_le_bytes());
        RfFrame::new(MSG_TYPE_DTRADE, 3, out)
    }
}

/// C→S `[18, 4]` `CNetworkEX::DTradeAnswerRequest` (`0x1401680B0`, `6B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _d_trade_answer_request_clzo {
    pub idAsker: _CLID,
}

impl _d_trade_answer_request_clzo {
    pub fn decode(buf: &[u8]) -> Result<Self> {
        Ok(Self {
            idAsker: _CLID {
                wIndex: read_u16_le(buf, 0)?,
                dwSerial: read_u32_le(buf, 2)?,
            },
        })
    }

    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(6);
        out.extend_from_slice(&self.idAsker.wIndex.to_le_bytes());
        out.extend_from_slice(&self.idAsker.dwSerial.to_le_bytes());
        RfFrame::new(MSG_TYPE_DTRADE, 4, out)
    }
}

/// S→C `[18, 6]` trade window opens (`30B`, `_d_trade_start_inform_zocl`, `.exe.c:107406`).
/// Each side gets its own `dwKey`.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _d_trade_start_inform_zocl {
    pub idAsker: _CLID,
    pub byAskerEmptyNum: u8,
    pub idAnswer: _CLID,
    pub byAnswerEmptyNum: u8,
    pub dwKey: [u32; 4],
}

impl _d_trade_start_inform_zocl {
    pub const WIRE_SIZE: usize = 30;

    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(Self::WIRE_SIZE);
        out.extend_from_slice(&self.idAsker.wIndex.to_le_bytes());
        out.extend_from_slice(&self.idAsker.dwSerial.to_le_bytes());
        out.push(self.byAskerEmptyNum);
        out.extend_from_slice(&self.idAnswer.wIndex.to_le_bytes());
        out.extend_from_slice(&self.idAnswer.dwSerial.to_le_bytes());
        out.push(self.byAnswerEmptyNum);
        for k in self.dwKey {
            out.extend_from_slice(&k.to_le_bytes());
        }
        RfFrame::new(MSG_TYPE_DTRADE, 6, out)
    }
}

/// Native: `CalcCodeKey` (`.exe.c:522431`). The client answers `[18, 22]` with this value.
pub fn CalcCodeKey(code: [u32; 4]) -> [u32; 4] {
    const S_DW_KEY: u32 = 313_210_060;
    let dw0 = code[2].wrapping_add(code[0]);
    let dw1 = code[3].wrapping_add(code[1]);
    let mask = dw0.wrapping_sub(dw1).wrapping_mul(S_DW_KEY);
    code.map(|c| mask ^ c)
}

/// C→S `[18, 13]` `CNetworkEX::DTradeAddRequest` (`7B`, `.exe.c:198477`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _d_trade_add_request_clzo {
    pub byStorageCode: u8,
    pub dwSerial: u32,
    pub bySlotIndex: u8,
    pub byAmount: u8,
}

impl _d_trade_add_request_clzo {
    pub const WIRE_SIZE: usize = 7;

    pub fn decode(buf: &[u8]) -> Result<Self> {
        Ok(Self {
            byStorageCode: read_u8(buf, 0)?,
            dwSerial: read_u32_le(buf, 1)?,
            bySlotIndex: read_u8(buf, 5)?,
            byAmount: read_u8(buf, 6)?,
        })
    }

    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(Self::WIRE_SIZE);
        out.push(self.byStorageCode);
        out.extend_from_slice(&self.dwSerial.to_le_bytes());
        out.push(self.bySlotIndex);
        out.push(self.byAmount);
        RfFrame::new(MSG_TYPE_DTRADE, 13, out)
    }
}

/// S→C `[18, 15]` the other side put an item in the window (`23B`, `.exe.c:107542`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _d_trade_add_inform_zocl {
    pub bySlotIndex: u8,
    pub byTableCode: u8,
    pub wItemIndex: u16,
    pub dwDurPoint: u64,
    pub dwUdtInfo: u32,
    pub byAmount: u8,
    pub byEmptyInvenNum: u8,
    pub byCsMethod: u8,
    pub dwT: u32,
}

impl _d_trade_add_inform_zocl {
    pub const WIRE_SIZE: usize = 23;

    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(Self::WIRE_SIZE);
        out.push(self.bySlotIndex);
        out.push(self.byTableCode);
        out.extend_from_slice(&self.wItemIndex.to_le_bytes());
        out.extend_from_slice(&self.dwDurPoint.to_le_bytes());
        out.extend_from_slice(&self.dwUdtInfo.to_le_bytes());
        out.push(self.byAmount);
        out.push(self.byEmptyInvenNum);
        out.push(self.byCsMethod);
        out.extend_from_slice(&self.dwT.to_le_bytes());
        RfFrame::new(MSG_TYPE_DTRADE, 15, out)
    }
}

/// S→C `[18, 18]` the other side took an item back (`2B`, `.exe.c:107585`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _d_trade_del_inform_zocl {
    pub bySlotIndex: u8,
    pub byEmptyInvenNum: u8,
}

impl _d_trade_del_inform_zocl {
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(
            MSG_TYPE_DTRADE,
            18,
            vec![self.bySlotIndex, self.byEmptyInvenNum],
        )
    }
}

/// S→C `[18, 21]` the other side offers money (`5B`, `.exe.c:107628`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _d_trade_bet_inform_zocl {
    pub byMoneyUnit: u8,
    pub dwBetAmount: u32,
}

impl _d_trade_bet_inform_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(5);
        out.push(self.byMoneyUnit);
        out.extend_from_slice(&self.dwBetAmount.to_le_bytes());
        RfFrame::new(MSG_TYPE_DTRADE, 21, out)
    }
}

/// C→S `[18, 16]` `CNetworkEX::DTradeDelRequest` (`0x1401684D0`, `1B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _d_trade_del_request_clzo {
    pub bySlotIndex: u8,
}

impl _d_trade_del_request_clzo {
    pub fn decode(buf: &[u8]) -> Result<Self> {
        Ok(Self {
            bySlotIndex: read_u8(buf, 0)?,
        })
    }

    pub fn encode(&self) -> RfFrame {
        RfFrame::new(MSG_TYPE_DTRADE, 16, vec![self.bySlotIndex])
    }
}

/// C→S `[18, 19]` `CNetworkEX::DTradeBetRequest` (`0x1401685B0`, `5B`).
/// `byMoneyUnit`: `0` = Dalant, `1` = Gold.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _d_trade_bet_request_clzo {
    pub byMoneyUnit: u8,
    pub dwBetAmount: u32,
}

impl _d_trade_bet_request_clzo {
    pub const WIRE_SIZE: usize = 5;

    pub fn decode(buf: &[u8]) -> Result<Self> {
        Ok(Self {
            byMoneyUnit: read_u8(buf, 0)?,
            dwBetAmount: read_u32_le(buf, 1)?,
        })
    }

    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(Self::WIRE_SIZE);
        out.push(self.byMoneyUnit);
        out.extend_from_slice(&self.dwBetAmount.to_le_bytes());
        RfFrame::new(MSG_TYPE_DTRADE, 19, out)
    }
}

/// C→S `[18, 22]` `CNetworkEX::DTradeOKRequest` (`0x1401682C0`, `16B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _d_trade_ok_request_clzo {
    pub dwKey: [u32; 4],
}

impl _d_trade_ok_request_clzo {
    pub const WIRE_SIZE: usize = 16;

    pub fn decode(buf: &[u8]) -> Result<Self> {
        Ok(Self {
            dwKey: [
                read_u32_le(buf, 0)?,
                read_u32_le(buf, 4)?,
                read_u32_le(buf, 8)?,
                read_u32_le(buf, 12)?,
            ],
        })
    }

    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(Self::WIRE_SIZE);
        for k in self.dwKey {
            out.extend_from_slice(&k.to_le_bytes());
        }
        RfFrame::new(MSG_TYPE_DTRADE, 22, out)
    }
}

/// S→C one-byte trade answers and notices (`1B`): `[18, 5/8/11/14/17/20/23]` carry `byErrCode`,
/// `[18, 9/12/24]` a dummy byte, `[18, 26]` `byCloseCode`.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _d_trade_code_zocl {
    pub byCode: u8,
}

impl _d_trade_code_zocl {
    pub fn encode(&self, minor: u8) -> RfFrame {
        RfFrame::new(MSG_TYPE_DTRADE, minor, vec![self.byCode])
    }
}

/// S→C `[18, 25]` trade done (`11B`, `_d_trade_accomplish_inform_zocl`, `.exe.c:107693`).
/// `wStartSerial` is the serial of the first received item (`0xFFFF` when none); the client
/// numbers the others from it.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _d_trade_accomplish_inform_zocl {
    pub dwDalant: u32,
    pub dwGold: u32,
    pub wStartSerial: u16,
    pub bSucc: bool,
}

impl _d_trade_accomplish_inform_zocl {
    pub const WIRE_SIZE: usize = 11;

    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(Self::WIRE_SIZE);
        out.extend_from_slice(&self.dwDalant.to_le_bytes());
        out.extend_from_slice(&self.dwGold.to_le_bytes());
        out.extend_from_slice(&self.wStartSerial.to_le_bytes());
        out.push(u8::from(self.bSucc));
        RfFrame::new(MSG_TYPE_DTRADE, 25, out)
    }
}

// ============================================================================
// 2. Unmanned Trader / Auction House (`CUnmannedTraderController`, Major `30`)
// ============================================================================

/// C→S `[30, 3]` `CNetworkEX::ATradeRegItemRequest` (`0x1401686A0`, `.h:84557`, `16B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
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
        out.push(self.byStoreIndex);
        out.extend_from_slice(&self.wItemSerial.to_le_bytes());
        out.push(self.byAmount);
        out.push(self.byItemTableCode);
        out.extend_from_slice(&self.wItemIndex.to_le_bytes());
        out.extend_from_slice(&self.dwPrice.to_le_bytes());
        out.push(self.byTax);
        out.extend_from_slice(&self.bUseNpcLink.to_le_bytes());
        RfFrame::new(MSG_TYPE_UNMANNED_TRADER, 3, out)
    }
}

/// C→S `[30, 11]` `CNetworkEX::ATradeClearItemRequest` (`0x1401688E0`, `4B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _a_trade_clear_item_request_clzo {
    pub dwRegistSerial: u32,
}

impl _a_trade_clear_item_request_clzo {
    pub fn decode(buf: &[u8]) -> Result<Self> {
        Ok(Self {
            dwRegistSerial: read_u32_le(buf, 0)?,
        })
    }

    pub fn encode(&self) -> RfFrame {
        RfFrame::new(
            MSG_TYPE_UNMANNED_TRADER,
            11,
            self.dwRegistSerial.to_le_bytes().to_vec(),
        )
    }
}

/// C→S `[30, 30]` `CNetworkEX::ATradeBuyItemRequest` (`0x140168980`, `8B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _unmannedtrader_buy_item_request_clzo {
    pub dwRegistSerial: u32,
    pub dwExpectedPrice: u32,
}

impl _unmannedtrader_buy_item_request_clzo {
    pub const WIRE_SIZE: usize = 8;

    pub fn decode(buf: &[u8]) -> Result<Self> {
        Ok(Self {
            dwRegistSerial: read_u32_le(buf, 0)?,
            dwExpectedPrice: read_u32_le(buf, 4)?,
        })
    }

    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(Self::WIRE_SIZE);
        out.extend_from_slice(&self.dwRegistSerial.to_le_bytes());
        out.extend_from_slice(&self.dwExpectedPrice.to_le_bytes());
        RfFrame::new(MSG_TYPE_UNMANNED_TRADER, 30, out)
    }
}

/// C→S `[30, 32]` `CNetworkEX::ATradeRegedListRequest` (`0x140168A70`).
/// Native 4.15 `_unmannedtrader_search_list_request_clzo` is **14B**:
/// `byStoreIndex(0), byDivision(1), byClass(2), bySubClass(3), bySortType(4), dwVer(5..9), byPage(9), bUseNpcLink(10..14)`.
/// `decode` accepts both native 14B and legacy 4B compact payloads for seamless compatibility.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _unmannedtrader_search_list_request_clzo {
    pub byTableCode: u8,
    pub byPage: u8,
    pub bySortType: u8,
    pub byRaceFilter: u8,
}

impl _unmannedtrader_search_list_request_clzo {
    pub const NATIVE_WIRE_SIZE: usize = 14;
    pub const WIRE_SIZE: usize = 14;

    pub fn decode(buf: &[u8]) -> Result<Self> {
        if buf.len() >= Self::NATIVE_WIRE_SIZE {
            return Ok(Self {
                byTableCode: read_u8(buf, 1)?,
                byPage: read_u8(buf, 9)?,
                bySortType: read_u8(buf, 4)?,
                byRaceFilter: 0xFF,
            });
        }
        Ok(Self {
            byTableCode: read_u8(buf, 0)?,
            byPage: read_u8(buf, 1)?,
            bySortType: read_u8(buf, 2)?,
            byRaceFilter: read_u8(buf, 3)?,
        })
    }

    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(Self::NATIVE_WIRE_SIZE);
        out.push(0u8); // byStoreIndex
        out.push(self.byTableCode); // byDivision
        out.push(0xFFu8); // byClass
        out.push(0xFFu8); // bySubClass
        out.push(self.bySortType); // bySortType
        out.extend_from_slice(&0u32.to_le_bytes()); // dwVer
        out.push(self.byPage); // byPage
        out.extend_from_slice(&0i32.to_le_bytes()); // bUseNpcLink
        RfFrame::new(MSG_TYPE_UNMANNED_TRADER, 32, out)
    }
}

/// S→C `[30, 4/12/31]` auction register / cancel / buy result (`9B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _unmannedtrader_result_zocl {
    pub byRetCode: u8,
    pub dwRegistSerial: u32,
    pub dwTaxPaid: u32,
}

impl _unmannedtrader_result_zocl {
    pub const WIRE_SIZE: usize = 9;

    pub fn encode(&self, minor: u8) -> RfFrame {
        let mut out = Vec::with_capacity(Self::WIRE_SIZE);
        out.push(self.byRetCode);
        out.extend_from_slice(&self.dwRegistSerial.to_le_bytes());
        out.extend_from_slice(&self.dwTaxPaid.to_le_bytes());
        RfFrame::new(MSG_TYPE_UNMANNED_TRADER, minor, out)
    }
}

/// S→C `[30, 33]` search list entry (`16B` per entry).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _unmannedtrader_search_entry_zocl {
    pub dwRegistSerial: u32,
    pub byTableCode: u8,
    pub wItemIndex: u16,
    pub byAmount: u8,
    pub dwUpgradeLv: u32,
    pub dwPrice: u32,
}

/// S→C `[30, 33]` search list response (`2 + 16*N` B).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _unmannedtrader_search_list_result_zocl {
    pub byRetCode: u8,
    pub Entries: Vec<_unmannedtrader_search_entry_zocl>,
}

impl _unmannedtrader_search_list_result_zocl {
    pub fn encode(&self) -> RfFrame {
        let count = self.Entries.len().min(32);
        let mut out = Vec::with_capacity(2 + count * 16);
        out.push(self.byRetCode);
        out.push(count as u8);
        for e in self.Entries.iter().take(count) {
            out.extend_from_slice(&e.dwRegistSerial.to_le_bytes());
            out.push(e.byTableCode);
            out.extend_from_slice(&e.wItemIndex.to_le_bytes());
            out.push(e.byAmount);
            out.extend_from_slice(&e.dwUpgradeLv.to_le_bytes());
            out.extend_from_slice(&e.dwPrice.to_le_bytes());
        }
        RfFrame::new(MSG_TYPE_UNMANNED_TRADER, 33, out)
    }
}

// ============================================================================
// 3. Post / Mail (`CPostData` / `CPlayer::pc_Post*`, Major `58`)
// ============================================================================

/// Item part of a mail: `_INVENKEY`, `dwDur`, `dwLv` (`15B` on the wire).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _post_item_part {
    pub byTableCode: u8,
    pub wItemIndex: u16,
    pub dwDur: u64,
    pub dwLv: u32,
}

impl _post_item_part {
    /// Native: `_INVENKEY::SetRelease`, the mail carries no item.
    pub const NONE: Self = Self {
        byTableCode: 0xFF,
        wItemIndex: 0xFFFF,
        dwDur: 0,
        dwLv: 0x0FFF_FFFF,
    };

    fn put(&self, out: &mut Vec<u8>) {
        out.push(self.byTableCode);
        out.extend_from_slice(&self.wItemIndex.to_le_bytes());
        out.extend_from_slice(&self.dwDur.to_le_bytes());
        out.extend_from_slice(&self.dwLv.to_le_bytes());
    }
}

/// C→S `[58, 1]` `_post_request_clzo` (`247B`, `.exe.h:104091`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _post_request_clzo {
    pub wszRecvName: String,
    pub wszTitle: String,
    pub wszContent: String,
    pub byStorageCode: u8,
    /// `0xFFFF` when no item is attached.
    pub wItemSerial: u16,
    pub byNum: u8,
    pub dwGold: u32,
}

impl _post_request_clzo {
    pub const PAYLOAD_LEN: usize = 247;

    pub fn decode(buf: &[u8]) -> Result<Self> {
        Ok(Self {
            wszRecvName: read_cstr(buf, 0, 17)?,
            wszTitle: read_cstr(buf, 17, MAX_POST_TITLE_LEN)?,
            wszContent: read_cstr(buf, 38, MAX_POST_CONTENT_LEN)?,
            byStorageCode: read_u8(buf, 239)?,
            wItemSerial: read_u16_le(buf, 240)?,
            byNum: read_u8(buf, 242)?,
            dwGold: read_u32_le(buf, 243)?,
        })
    }

    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(Self::PAYLOAD_LEN);
        write_cstr(&mut out, &self.wszRecvName, 17);
        write_cstr(&mut out, &self.wszTitle, MAX_POST_TITLE_LEN);
        write_cstr(&mut out, &self.wszContent, MAX_POST_CONTENT_LEN);
        out.push(self.byStorageCode);
        out.extend_from_slice(&self.wItemSerial.to_le_bytes());
        out.push(self.byNum);
        out.extend_from_slice(&self.dwGold.to_le_bytes());
        RfFrame::new(MSG_TYPE_POST, 1, out)
    }
}

/// C→S `[58, 5/9/11/14]` (`4B`). For minors `5`, `9` and `11` the value is the mailbox
/// storage index (`0..=49`); only `14` carries a real serial.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _post_serial_request_clzo {
    pub dwPostSerial: u32,
}

impl _post_serial_request_clzo {
    pub fn decode(buf: &[u8]) -> Result<Self> {
        Ok(Self {
            dwPostSerial: read_u32_le(buf, 0)?,
        })
    }

    pub fn encode(&self, minor: u8) -> RfFrame {
        RfFrame::new(MSG_TYPE_POST, minor, self.dwPostSerial.to_le_bytes().to_vec())
    }
}

/// S→C `[58, 2]` send reply (`5B`): `byErrCode` then the sender's gold.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _post_send_reply_zocl {
    pub byErrCode: u8,
    pub dwGold: u32,
}

impl _post_send_reply_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(5);
        out.push(self.byErrCode);
        out.extend_from_slice(&self.dwGold.to_le_bytes());
        RfFrame::new(MSG_TYPE_POST, 2, out)
    }
}

/// S→C `[58, 4]` one mail row (`46B`). The server sends one packet for each mail.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _post_delivery_zocl {
    pub byIndex: u8,
    /// Mailbox storage index (`0..=49`), used by the client as the key of the mail.
    pub dwPostSerial: u32,
    pub wszSendName: String,
    pub wszTitle: String,
    pub bItem: bool,
    pub bGold: bool,
    pub byState: u8,
}

impl _post_delivery_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(46);
        out.push(self.byIndex);
        out.extend_from_slice(&self.dwPostSerial.to_le_bytes());
        write_cstr(&mut out, &self.wszSendName, 17);
        write_cstr(&mut out, &self.wszTitle, MAX_POST_TITLE_LEN);
        out.push(u8::from(self.bItem));
        out.push(u8::from(self.bGold));
        out.push(self.byState);
        RfFrame::new(MSG_TYPE_POST, 4, out)
    }
}

/// S→C `[58, 6]` mail content (`225B`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _post_content_zocl {
    pub byErrCode: u8,
    pub dwPostSerial: u32,
    pub wszContent: String,
    pub Item: _post_item_part,
    pub dwGold: u32,
}

impl _post_content_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(225);
        out.push(self.byErrCode);
        out.extend_from_slice(&self.dwPostSerial.to_le_bytes());
        write_cstr(&mut out, &self.wszContent, MAX_POST_CONTENT_LEN);
        self.Item.put(&mut out);
        out.extend_from_slice(&self.dwGold.to_le_bytes());
        RfFrame::new(MSG_TYPE_POST, 6, out)
    }
}

/// S→C `[58, 10]` claim result (`1B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _post_item_gold_zocl {
    pub byErrCode: u8,
}

impl _post_item_gold_zocl {
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(MSG_TYPE_POST, 10, vec![self.byErrCode])
    }
}

/// S→C `[58, 12]` delete result (`5B`). The index comes first, unlike `[58, 15]`.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _post_delete_zocl {
    pub dwPostSerial: u32,
    pub byErrCode: u8,
}

impl _post_delete_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(5);
        out.extend_from_slice(&self.dwPostSerial.to_le_bytes());
        out.push(self.byErrCode);
        RfFrame::new(MSG_TYPE_POST, 12, out)
    }
}

/// S→C `[58, 15]` return confirm result (`5B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _post_return_confirm_zocl {
    pub byErrCode: u8,
    pub dwPostSerial: u32,
}

impl _post_return_confirm_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut out = Vec::with_capacity(5);
        out.push(self.byErrCode);
        out.extend_from_slice(&self.dwPostSerial.to_le_bytes());
        RfFrame::new(MSG_TYPE_POST, 15, out)
    }
}

/// C→S `[30, 9]` / `[30, 34]` auction adjust-price / re-register request (`8B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _a_trade_price_request_clzo {
    pub dwRegistSerial: u32,
    pub dwNewPrice: u32,
}

impl _a_trade_price_request_clzo {
    pub fn decode(buf: &[u8]) -> Result<Self> {
        Ok(Self {
            dwRegistSerial: read_u32_le(buf, 0)?,
            dwNewPrice: read_u32_le(buf, 4)?,
        })
    }

    pub fn encode(&self, minor: u8) -> RfFrame {
        let mut out = Vec::with_capacity(8);
        out.extend_from_slice(&self.dwRegistSerial.to_le_bytes());
        out.extend_from_slice(&self.dwNewPrice.to_le_bytes());
        RfFrame::new(MSG_TYPE_UNMANNED_TRADER, minor, out)
    }
}

/// S→C `[30, 24]` auction tax rate query result (`2B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _a_trade_tax_rate_result_zocl {
    pub byRetCode: u8,
    pub byTaxRate: u8,
}

impl _a_trade_tax_rate_result_zocl {
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(MSG_TYPE_UNMANNED_TRADER, 24, vec![self.byRetCode, self.byTaxRate])
    }

    pub fn decode(buf: &[u8]) -> Result<Self> {
        Ok(Self {
            byRetCode: read_u8(buf, 0)?,
            byTaxRate: read_u8(buf, 1)?,
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn dtrade_and_unmanned_trader_codecs_roundtrip() {
        let add = _d_trade_add_request_clzo {
            byStorageCode: 0,
            dwSerial: 45,
            bySlotIndex: 2,
            byAmount: 10,
        };
        let a_frame = add.encode();
        assert_eq!([a_frame.type0, a_frame.type1], [18, 13]);
        assert_eq!(a_frame.payload.len(), 7);
        assert_eq!(_d_trade_add_request_clzo::decode(&a_frame.payload).unwrap(), add);

        let reg = _a_trade_reg_item_request_clzo {
            byStoreIndex: 1,
            wItemSerial: 77,
            byAmount: 5,
            byItemTableCode: 20,
            wItemIndex: 12,
            dwPrice: 250_000,
            byTax: 5,
            bUseNpcLink: 0,
        };
        let r_frame = reg.encode();
        assert_eq!([r_frame.type0, r_frame.type1], [30, 3]);
        assert_eq!(r_frame.payload.len(), _a_trade_reg_item_request_clzo::WIRE_SIZE);
        assert_eq!(
            _a_trade_reg_item_request_clzo::decode(&r_frame.payload).unwrap(),
            reg
        );
    }

    #[test]
    fn post_mail_wire_codecs_roundtrip() {
        let send = _post_request_clzo {
            wszRecvName: "NovusHero".to_string(),
            wszTitle: "Supply Drop".to_string(),
            wszContent: "Enjoy the talics and dalant.".to_string(),
            wItemSerial: 12,
            byNum: 3,
            byStorageCode: 0,
            dwGold: 100,
        };
        let frame = send.encode();
        assert_eq!([frame.type0, frame.type1], [58, 1]);
        assert_eq!(frame.payload.len(), _post_request_clzo::PAYLOAD_LEN);
        assert_eq!(_post_request_clzo::decode(&frame.payload).unwrap(), send);
    }
}
