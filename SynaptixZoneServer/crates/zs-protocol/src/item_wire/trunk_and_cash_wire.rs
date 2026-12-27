//! Store Failure/Sell/List/Exchange (`[12, 3..11]`), Bank Trunk (`[34, 1..19]`),
//! and Cash Shop (`[57, 3..4]`) wire codecs.

#![allow(non_snake_case, non_camel_case_types)]

use bytes::{BufMut, BytesMut};

use crate::frame::RfFrame;
use crate::{check_exact_len, check_min_len, ProtocolError};

#[derive(Debug, Clone, Copy, PartialEq, Default)]
pub struct _buy_store_failure_zocl {
    pub dwDalant: u32,
    pub dwGold: u32,
    pub dPvpCash: f64,
    pub dwActPoint: [u32; 3],
    pub byErrCode: u8,
}

impl _buy_store_failure_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(29);
        b.put_u32_le(self.dwDalant);
        b.put_u32_le(self.dwGold);
        b.put_f64_le(self.dPvpCash);
        for &v in &self.dwActPoint {
            b.put_u32_le(v);
        }
        b.put_u8(self.byErrCode);
        RfFrame::new(12, 3, b.freeze())
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _sell_store_request_clzo_list {
    pub byStorageCode: u8,
    pub wSerial: u16,
    pub byAmount: u8,
}

#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _sell_store_request_clzo {
    pub dwStoreIndex: u32,
    pub bUseNPCLinkIntem: i32,
    pub Item: Vec<_sell_store_request_clzo_list>,
}

impl _sell_store_request_clzo {
    pub fn encode(&self) -> RfFrame {
        let n = self.Item.len().min(100);
        let mut b = BytesMut::with_capacity(9 + n * 4);
        b.put_u32_le(self.dwStoreIndex);
        b.put_u8(n as u8);
        b.put_i32_le(self.bUseNPCLinkIntem);
        for it in self.Item.iter().take(n) {
            b.put_u8(it.byStorageCode);
            b.put_u16_le(it.wSerial);
            b.put_u8(it.byAmount);
        }
        RfFrame::new(12, 4, b.freeze())
    }
    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(12, 4, p, 9)?;
        let n = usize::from(p[4]).min(100);
        check_min_len(12, 4, p, 9 + n * 4)?;
        let mut Item = Vec::with_capacity(n);
        for i in 0..n {
            let o = 9 + i * 4;
            Item.push(_sell_store_request_clzo_list {
                byStorageCode: p[o],
                wSerial: u16::from_le_bytes([p[o + 1], p[o + 2]]),
                byAmount: p[o + 3],
            });
        }
        Ok(Self {
            dwStoreIndex: u32::from_le_bytes([p[0], p[1], p[2], p[3]]),
            bUseNPCLinkIntem: i32::from_le_bytes([p[5], p[6], p[7], p[8]]),
            Item,
        })
    }
}

/// Trade guide of the last twelve days. Native: `_economy_history_inform_zocl` (`[12, 14]`, `72B`,
/// `.c:102801`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _economy_history_inform_zocl {
    pub wEconomyGuide: [[u16; 12]; 3],
}

impl _economy_history_inform_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(72);
        for guide in self.wEconomyGuide.iter().flatten() {
            b.put_u16_le(*guide);
        }
        RfFrame::new(12, 14, b.freeze())
    }
}

/// Tax and exchange rates. Native: `_economy_rate_inform_zocl` (`[12, 15]`, `21B`, `.c:102830`).
///
/// The client starts with a tax of 100% (`sub_402110`, float 5665 = 1.0) and shows a sell price of
/// `price * (1 - tax)` (`sub_463F20`), so without this packet the NPC Sell tab always shows 0.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct _economy_rate_inform_zocl {
    pub bStart: bool,
    pub fPayExgRate: f32,
    pub fTexRate: f32,
    pub wMgrValue: u16,
    pub wEconomyGuide: [u16; 3],
    pub fOreSellRate: f32,
}

impl _economy_rate_inform_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(21);
        b.put_u8(u8::from(self.bStart));
        b.put_f32_le(self.fPayExgRate);
        b.put_f32_le(self.fTexRate);
        b.put_u16_le(self.wMgrValue);
        for guide in self.wEconomyGuide {
            b.put_u16_le(guide);
        }
        b.put_f32_le(self.fOreSellRate);
        RfFrame::new(12, 15, b.freeze())
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _sell_store_result_zocl {
    pub bSucc: u8,
    pub dwLeftDalant: u32,
    pub dwLeftGold: u32,
    pub dwProfitDanlant: u32,
    pub dwProfitGold: u32,
    pub byDiscountRate: u8,
    pub byRetCode: u8,
}

impl _sell_store_result_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(19);
        b.put_u8(self.bSucc);
        b.put_u32_le(self.dwLeftDalant);
        b.put_u32_le(self.dwLeftGold);
        b.put_u32_le(self.dwProfitDanlant);
        b.put_u32_le(self.dwProfitGold);
        b.put_u8(self.byDiscountRate);
        b.put_u8(self.byRetCode);
        RfFrame::new(12, 5, b.freeze())
    }
    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(12, 5, p, 19)?;
        Ok(Self {
            bSucc: p[0],
            dwLeftDalant: u32::from_le_bytes([p[1], p[2], p[3], p[4]]),
            dwLeftGold: u32::from_le_bytes([p[5], p[6], p[7], p[8]]),
            dwProfitDanlant: u32::from_le_bytes([p[9], p[10], p[11], p[12]]),
            dwProfitGold: u32::from_le_bytes([p[13], p[14], p[15], p[16]]),
            byDiscountRate: p[17],
            byRetCode: p[18],
        })
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Default)]
pub struct _store_list_result_zocl_store_pos {
    pub dwStoreIndex: u32,
    pub fPos: [f32; 3],
}

#[derive(Debug, Clone, PartialEq, Default)]
pub struct _store_list_result_zocl {
    pub StorePos: Vec<_store_list_result_zocl_store_pos>,
}

impl _store_list_result_zocl {
    pub fn encode(&self) -> RfFrame {
        let n = self.StorePos.len().min(100);
        let mut b = BytesMut::with_capacity(1 + n * 16);
        b.put_u8(n as u8);
        for sp in self.StorePos.iter().take(n) {
            b.put_u32_le(sp.dwStoreIndex);
            for &c in &sp.fPos {
                b.put_f32_le(c);
            }
        }
        RfFrame::new(12, 9, b.freeze())
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _exchange_dalant_for_gold_request_clzo {
    pub dwDalant: u32,
}
impl _exchange_dalant_for_gold_request_clzo {
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(12, 10, self.dwDalant.to_le_bytes().to_vec())
    }
    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(12, 10, p, 4)?;
        Ok(Self {
            dwDalant: u32::from_le_bytes([p[0], p[1], p[2], p[3]]),
        })
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _exchange_gold_for_dalant_request_clzo {
    pub dwGold: u32,
}
impl _exchange_gold_for_dalant_request_clzo {
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(12, 11, self.dwGold.to_le_bytes().to_vec())
    }
    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(12, 11, p, 4)?;
        Ok(Self {
            dwGold: u32::from_le_bytes([p[0], p[1], p[2], p[3]]),
        })
    }
}

/// Native: `struct _limit_item_num_request_clzo` (`[12, 17]` C->S, `4B`) @ `.h:104481-104484`.
/// Dispatched in `ClientLineAnalysis` (`case 11` => `type0 = 12`, `--v46` `case 16` => `type1 = 17`)
/// to `CNetworkEX::LimitItemNumRequest` (`0x140167AC0`, `.c:198293-198313`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _limit_item_num_request_clzo {
    pub dwStoreIndex: u32,
}

impl _limit_item_num_request_clzo {
    pub const TYPE0: u8 = 12;
    pub const TYPE1: u8 = 17;
    pub const SIZE: usize = 4;

    pub fn encode(&self) -> RfFrame {
        RfFrame::new(Self::TYPE0, Self::TYPE1, self.dwStoreIndex.to_le_bytes().to_vec())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
        Ok(Self {
            dwStoreIndex: u32::from_le_bytes([p[0], p[1], p[2], p[3]]),
        })
    }
}

/// Native: `struct _limit_item_num_info_zocl::_limit_item_info` (`6B`) @ `.h:37414-37418`.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _limit_item_num_info_zocl_item {
    pub dwLimitItemIndex: u32,
    pub wLimitNum: u16,
}

/// Native: `struct _limit_item_num_info_zocl` (`[12, 18]` S->C, `5 + 6 * byLimitItemNum` B) @ `.h:37421-37426`.
/// Sent by `CPlayer::SendMsg_StoreLimitItemAmountInfo` (`0x14009AD20`, `.c:102744-102775`);
/// `::size()` (`0x1400A92D0`, `.c:111755-111760`) = `101 - 6 * (16 - byLimitItemNum)`.
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _limit_item_num_info_zocl {
    pub dwStoreIndex: u32,
    pub LimitItemInfo: Vec<_limit_item_num_info_zocl_item>,
}

impl _limit_item_num_info_zocl {
    pub const TYPE0: u8 = 12;
    pub const TYPE1: u8 = 18;
    pub const MAX_ITEMS: usize = 16;

    pub fn encode(&self) -> RfFrame {
        let n = self.LimitItemInfo.len().min(Self::MAX_ITEMS);
        let mut b = BytesMut::with_capacity(5 + n * 6);
        b.put_u32_le(self.dwStoreIndex);
        b.put_u8(n as u8);
        for it in self.LimitItemInfo.iter().take(n) {
            b.put_u32_le(it.dwLimitItemIndex);
            b.put_u16_le(it.wLimitNum);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, 5)?;
        let n = usize::from(p[4]).min(Self::MAX_ITEMS);
        check_min_len(Self::TYPE0, Self::TYPE1, p, 5 + n * 6)?;
        let mut LimitItemInfo = Vec::with_capacity(n);
        for i in 0..n {
            let o = 5 + i * 6;
            LimitItemInfo.push(_limit_item_num_info_zocl_item {
                dwLimitItemIndex: u32::from_le_bytes([p[o], p[o + 1], p[o + 2], p[o + 3]]),
                wLimitNum: u16::from_le_bytes([p[o + 4], p[o + 5]]),
            });
        }
        Ok(Self {
            dwStoreIndex: u32::from_le_bytes([p[0], p[1], p[2], p[3]]),
            LimitItemInfo,
        })
    }
}
