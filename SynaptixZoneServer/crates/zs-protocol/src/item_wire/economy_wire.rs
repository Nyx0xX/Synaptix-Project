//! Stack Split/Merge (`[13, 6..16]`), Money Inform (`[11, 19]`), NPC Store (`[12, 1..9]`),
//! and Dalant/Gold Exchange (`[12, 10..11]`) wire codecs.

#![allow(non_snake_case, non_camel_case_types)]

use bytes::{BufMut, BytesMut};

use crate::frame::RfFrame;
use crate::{check_exact_len, check_min_len, ProtocolError};

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _res_separation_request_clzo {
    pub wStartSerial: u16,
    pub byMoveAmount: u8,
}

impl _res_separation_request_clzo {
    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(3);
        b.put_u16_le(self.wStartSerial);
        b.put_u8(self.byMoveAmount);
        RfFrame::new(13, 6, b.freeze())
    }
    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(13, 6, p, 3)?;
        Ok(Self {
            wStartSerial: u16::from_le_bytes([p[0], p[1]]),
            byMoveAmount: p[2],
        })
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _res_separation_result_zocl {
    pub byErrCode: u8,
    pub wParentSerial: u16,
    pub byParentAmount: u8,
    pub wChildSerial: u16,
    pub byChildAmount: u8,
}

impl _res_separation_result_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(7);
        b.put_u8(self.byErrCode);
        b.put_u16_le(self.wParentSerial);
        b.put_u8(self.byParentAmount);
        b.put_u16_le(self.wChildSerial);
        b.put_u8(self.byChildAmount);
        RfFrame::new(13, 7, b.freeze())
    }
    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(13, 7, p, 7)?;
        Ok(Self {
            byErrCode: p[0],
            wParentSerial: u16::from_le_bytes([p[1], p[2]]),
            byParentAmount: p[3],
            wChildSerial: u16::from_le_bytes([p[4], p[5]]),
            byChildAmount: p[6],
        })
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _res_division_request_clzo {
    pub wStartSerial: u16,
    pub wTarSerial: u16,
    pub byMoveAmount: u8,
}

impl _res_division_request_clzo {
    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(5);
        b.put_u16_le(self.wStartSerial);
        b.put_u16_le(self.wTarSerial);
        b.put_u8(self.byMoveAmount);
        RfFrame::new(13, 8, b.freeze())
    }
    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(13, 8, p, 5)?;
        Ok(Self {
            wStartSerial: u16::from_le_bytes([p[0], p[1]]),
            wTarSerial: u16::from_le_bytes([p[2], p[3]]),
            byMoveAmount: p[4],
        })
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _res_division_result_zocl {
    pub byErrCode: u8,
    pub wParentSerial: u16,
    pub byParentAmount: u8,
    pub wChildSerial: u16,
    pub byChildAmount: u8,
}

impl _res_division_result_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(7);
        b.put_u8(self.byErrCode);
        b.put_u16_le(self.wParentSerial);
        b.put_u8(self.byParentAmount);
        b.put_u16_le(self.wChildSerial);
        b.put_u8(self.byChildAmount);
        RfFrame::new(13, 9, b.freeze())
    }
    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(13, 9, p, 7)?;
        Ok(Self {
            byErrCode: p[0],
            wParentSerial: u16::from_le_bytes([p[1], p[2]]),
            byParentAmount: p[3],
            wChildSerial: u16::from_le_bytes([p[4], p[5]]),
            byChildAmount: p[6],
        })
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _alter_item_slot_request_clzo_list {
    pub byStorageIndex: u8,
    pub dwItemSerial: u32,
    pub byClientSlotIndex: u8,
}

#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _alter_item_slot_request_clzo {
    pub list: Vec<_alter_item_slot_request_clzo_list>,
}

impl _alter_item_slot_request_clzo {
    pub fn encode(&self) -> RfFrame {
        let n = self.list.len().min(100);
        let mut b = BytesMut::with_capacity(1 + n * 6);
        b.put_u8(n as u8);
        for it in self.list.iter().take(n) {
            b.put_u8(it.byStorageIndex);
            b.put_u32_le(it.dwItemSerial);
            b.put_u8(it.byClientSlotIndex);
        }
        RfFrame::new(13, 16, b.freeze())
    }
    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(13, 16, p, 1)?;
        let n = usize::from(p[0]).min(100);
        check_min_len(13, 16, p, 1 + n * 6)?;
        let mut list = Vec::with_capacity(n);
        for i in 0..n {
            let o = 1 + i * 6;
            list.push(_alter_item_slot_request_clzo_list {
                byStorageIndex: p[o],
                dwItemSerial: u32::from_le_bytes([p[o + 1], p[o + 2], p[o + 3], p[o + 4]]),
                byClientSlotIndex: p[o + 5],
            });
        }
        Ok(Self { list })
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _alter_money_inform_zocl {
    pub byReason: u8,
    pub dwGold: u32,
    pub dwDalant: u32,
}

impl _alter_money_inform_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(9);
        b.put_u8(self.byReason);
        b.put_u32_le(self.dwGold);
        b.put_u32_le(self.dwDalant);
        RfFrame::new(11, 19, b.freeze())
    }
    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(11, 19, p, 9)?;
        Ok(Self {
            byReason: p[0],
            dwGold: u32::from_le_bytes([p[1], p[2], p[3], p[4]]),
            dwDalant: u32::from_le_bytes([p[5], p[6], p[7], p[8]]),
        })
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _buy_store_request_clzo_list {
    pub byStorageCode: u8,
    pub dwGoodSerial: u32,
    pub byAmount: u8,
}

#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _buy_store_request_clzo {
    pub dwStoreIndex: u32,
    pub bUseNPCLinkIntem: i32,
    pub OfferList: Vec<_buy_store_request_clzo_list>,
}

impl _buy_store_request_clzo {
    pub fn encode(&self) -> RfFrame {
        let n = self.OfferList.len().min(100);
        let mut b = BytesMut::with_capacity(9 + n * 6);
        b.put_u32_le(self.dwStoreIndex);
        b.put_u8(n as u8);
        b.put_i32_le(self.bUseNPCLinkIntem);
        for it in self.OfferList.iter().take(n) {
            b.put_u8(it.byStorageCode);
            b.put_u32_le(it.dwGoodSerial);
            b.put_u8(it.byAmount);
        }
        RfFrame::new(12, 1, b.freeze())
    }
    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(12, 1, p, 9)?;
        let n = usize::from(p[4]).min(100);
        check_min_len(12, 1, p, 9 + n * 6)?;
        let mut OfferList = Vec::with_capacity(n);
        for i in 0..n {
            let o = 9 + i * 6;
            OfferList.push(_buy_store_request_clzo_list {
                byStorageCode: p[o],
                dwGoodSerial: u32::from_le_bytes([p[o + 1], p[o + 2], p[o + 3], p[o + 4]]),
                byAmount: p[o + 5],
            });
        }
        Ok(Self {
            dwStoreIndex: u32::from_le_bytes([p[0], p[1], p[2], p[3]]),
            bUseNPCLinkIntem: i32::from_le_bytes([p[5], p[6], p[7], p[8]]),
            OfferList,
        })
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _buy_store_success_zocl_list {
    pub wSerial: u16,
    pub byCsMethod: u8,
    pub dwT: u32,
}

#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _buy_store_success_zocl {
    pub dwLeftDalant: u32,
    pub dwLeftGold: u32,
    pub dwConsumDanlant: u32,
    pub dwConsumGold: u32,
    pub dwLeftPoint: u32,
    pub dwConsumPoint: u32,
    pub dwLeftActPoint: [u32; 3],
    pub dwConsumActPoint: [u32; 3],
    pub byDiscountRate: u8,
    pub OfferList: Vec<_buy_store_success_zocl_list>,
}

impl _buy_store_success_zocl {
    pub fn encode(&self) -> RfFrame {
        let n = self.OfferList.len().min(100);
        let mut b = BytesMut::with_capacity(50 + n * 7);
        b.put_u32_le(self.dwLeftDalant);
        b.put_u32_le(self.dwLeftGold);
        b.put_u32_le(self.dwConsumDanlant);
        b.put_u32_le(self.dwConsumGold);
        b.put_u32_le(self.dwLeftPoint);
        b.put_u32_le(self.dwConsumPoint);
        for &v in &self.dwLeftActPoint {
            b.put_u32_le(v);
        }
        for &v in &self.dwConsumActPoint {
            b.put_u32_le(v);
        }
        b.put_u8(self.byDiscountRate);
        b.put_u8(n as u8);
        for it in self.OfferList.iter().take(n) {
            b.put_u16_le(it.wSerial);
            b.put_u8(it.byCsMethod);
            b.put_u32_le(it.dwT);
        }
        RfFrame::new(12, 2, b.freeze())
    }
    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(12, 2, p, 50)?;
        let n = usize::from(p[49]).min(100);
        check_exact_len(12, 2, p, 50 + n * 7)?;
        let mut OfferList = Vec::with_capacity(n);
        for i in 0..n {
            let o = 50 + i * 7;
            OfferList.push(_buy_store_success_zocl_list {
                wSerial: u16::from_le_bytes([p[o], p[o + 1]]),
                byCsMethod: p[o + 2],
                dwT: u32::from_le_bytes([p[o + 3], p[o + 4], p[o + 5], p[o + 6]]),
            });
        }
        Ok(Self {
            dwLeftDalant: u32::from_le_bytes([p[0], p[1], p[2], p[3]]),
            dwLeftGold: u32::from_le_bytes([p[4], p[5], p[6], p[7]]),
            dwConsumDanlant: u32::from_le_bytes([p[8], p[9], p[10], p[11]]),
            dwConsumGold: u32::from_le_bytes([p[12], p[13], p[14], p[15]]),
            dwLeftPoint: u32::from_le_bytes([p[16], p[17], p[18], p[19]]),
            dwConsumPoint: u32::from_le_bytes([p[20], p[21], p[22], p[23]]),
            dwLeftActPoint: [
                u32::from_le_bytes([p[24], p[25], p[26], p[27]]),
                u32::from_le_bytes([p[28], p[29], p[30], p[31]]),
                u32::from_le_bytes([p[32], p[33], p[34], p[35]]),
            ],
            dwConsumActPoint: [
                u32::from_le_bytes([p[36], p[37], p[38], p[39]]),
                u32::from_le_bytes([p[40], p[41], p[42], p[43]]),
                u32::from_le_bytes([p[44], p[45], p[46], p[47]]),
            ],
            byDiscountRate: p[48],
            OfferList,
        })
    }
}

/// Native: `_potion_socket_separation_request_clzo` (`[13, 12]` C->S, `3B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _potion_socket_separation_request_clzo {
    pub wStartSerial: u16,
    pub byMoveAmount: u8,
}

impl _potion_socket_separation_request_clzo {
    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(3);
        b.put_u16_le(self.wStartSerial);
        b.put_u8(self.byMoveAmount);
        RfFrame::new(13, 12, b.freeze())
    }
    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(13, 12, p, 3)?;
        Ok(Self {
            wStartSerial: u16::from_le_bytes([p[0], p[1]]),
            byMoveAmount: p[2],
        })
    }
}

/// Native: `_potion_socket_division_request_clzo` (`[13, 14]` C->S, `5B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _potion_socket_division_request_clzo {
    pub wStartSerial: u16,
    pub wTarSerial: u16,
    pub byMoveAmount: u8,
}

impl _potion_socket_division_request_clzo {
    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(5);
        b.put_u16_le(self.wStartSerial);
        b.put_u16_le(self.wTarSerial);
        b.put_u8(self.byMoveAmount);
        RfFrame::new(13, 14, b.freeze())
    }
    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(13, 14, p, 5)?;
        Ok(Self {
            wStartSerial: u16::from_le_bytes([p[0], p[1]]),
            wTarSerial: u16::from_le_bytes([p[2], p[3]]),
            byMoveAmount: p[4],
        })
    }
}

/// Native: `_reward_add_item_zocl` (`[11, 9]`, `23B`, `CPlayer::SendMsg_RewardAddItem`
/// `.exe.c:106179`): a new bag item given by the server. `byReason` `5` = mail.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _reward_add_item_zocl {
    pub byTableCode: u8,
    pub wItemIndex: u16,
    pub dwDur: u64,
    pub dwLv: u32,
    pub wItemSerial: u16,
    pub byReason: u8,
    pub byCsMethod: u8,
    pub dwT: u32,
}

impl _reward_add_item_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(23);
        b.put_u8(self.byTableCode);
        b.put_u16_le(self.wItemIndex);
        b.put_u64_le(self.dwDur);
        b.put_u32_le(self.dwLv);
        b.put_u16_le(self.wItemSerial);
        b.put_u8(self.byReason);
        b.put_u8(self.byCsMethod);
        b.put_u32_le(self.dwT);
        RfFrame::new(11, 9, b.freeze())
    }
}
