//! Bank Trunk Storage (`[34, 1..19]`) & Cash Shop (`[57, 3..4]`) wire codecs + M4 round-trip tests.

#![allow(non_snake_case, non_camel_case_types)]

use bytes::{BufMut, BytesMut};

use crate::frame::RfFrame;
use crate::item_wire::_STORAGE_POS_INDIV;
use crate::{check_exact_len, check_min_len, ProtocolError};

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _trunk_est_request_clzo {
    pub wszPassword: [u8; 13],
    pub byHintIndex: u8,
    pub wszHintAnswer: [u8; 17],
}

impl _trunk_est_request_clzo {
    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(31);
        b.put_slice(&self.wszPassword);
        b.put_u8(self.byHintIndex);
        b.put_slice(&self.wszHintAnswer);
        RfFrame::new(34, 1, b.freeze())
    }
    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(34, 1, p, 31)?;
        let mut wszPassword = [0u8; 13];
        wszPassword.copy_from_slice(&p[0..13]);
        let mut wszHintAnswer = [0u8; 17];
        wszHintAnswer.copy_from_slice(&p[14..31]);
        Ok(Self {
            wszPassword,
            byHintIndex: p[13],
            wszHintAnswer,
        })
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _trunk_est_result_zocl {
    pub byRetCode: u8,
    pub dwLeftDalant: u32,
    pub szPW: [u8; 16],
}

impl _trunk_est_result_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(21);
        b.put_u8(self.byRetCode);
        b.put_u32_le(self.dwLeftDalant);
        b.put_slice(&self.szPW);
        RfFrame::new(34, 2, b.freeze())
    }
    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(34, 2, p, 21)?;
        let mut szPW = [0u8; 16];
        szPW.copy_from_slice(&p[5..21]);
        Ok(Self {
            byRetCode: p[0],
            dwLeftDalant: u32::from_le_bytes([p[1], p[2], p[3], p[4]]),
            szPW,
        })
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _trunk_download_request_clzo {
    pub wszPassword: [u8; 13],
}

impl _trunk_download_request_clzo {
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(34, 3, self.wszPassword.to_vec())
    }
    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(34, 3, p, 13)?;
        let mut wszPassword = [0u8; 13];
        wszPassword.copy_from_slice(p);
        Ok(Self { wszPassword })
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _trunk_download_result_zocl_list {
    pub wSerial: u16,
    pub byTableCode: u8,
    pub wItemIndex: u16,
    pub dwDurPoint: u64,
    pub byClientIndex: u8,
    pub dwUptInfo: u32,
    pub byRace: u8,
    pub byCsMethod: u8,
    pub dwT: u32,
}

impl _trunk_download_result_zocl_list {
    pub fn write_into(&self, dst: &mut BytesMut) {
        dst.put_u16_le(self.wSerial);
        dst.put_u8(self.byTableCode);
        dst.put_u16_le(self.wItemIndex);
        dst.put_u64_le(self.dwDurPoint);
        dst.put_u8(self.byClientIndex);
        dst.put_u32_le(self.dwUptInfo);
        dst.put_u8(self.byRace);
        dst.put_u8(self.byCsMethod);
        dst.put_u32_le(self.dwT);
    }
    pub fn from_bytes(b: &[u8]) -> Self {
        Self {
            wSerial: u16::from_le_bytes([b[0], b[1]]),
            byTableCode: b[2],
            wItemIndex: u16::from_le_bytes([b[3], b[4]]),
            dwDurPoint: u64::from_le_bytes([b[5], b[6], b[7], b[8], b[9], b[10], b[11], b[12]]),
            byClientIndex: b[13],
            dwUptInfo: u32::from_le_bytes([b[14], b[15], b[16], b[17]]),
            byRace: b[18],
            byCsMethod: b[19],
            dwT: u32::from_le_bytes([b[20], b[21], b[22], b[23]]),
        }
    }
}

#[derive(Debug, Clone, PartialEq, Default)]
pub struct _trunk_download_result_zocl {
    pub byRetCode: u8,
    pub dDalant: f64,
    pub dGold: f64,
    pub byPackNum: u8,
    pub byExtPackNum: u8,
    pub ExtList: Vec<_trunk_download_result_zocl_list>,
    pub List: Vec<_trunk_download_result_zocl_list>,
}

impl _trunk_download_result_zocl {
    pub fn encode(&self) -> RfFrame {
        let ext_n = self.ExtList.len().min(40);
        let list_n = self.List.len().min(100);
        let mut b = BytesMut::with_capacity(21 + (ext_n + list_n) * 24);
        b.put_u8(self.byRetCode);
        b.put_f64_le(self.dDalant);
        b.put_f64_le(self.dGold);
        b.put_u8(list_n as u8);
        b.put_u8(self.byPackNum);
        b.put_u8(ext_n as u8);
        b.put_u8(self.byExtPackNum);
        for e in self.ExtList.iter().take(ext_n) {
            e.write_into(&mut b);
        }
        for l in self.List.iter().take(list_n) {
            l.write_into(&mut b);
        }
        RfFrame::new(34, 4, b.freeze())
    }
    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(34, 4, p, 21)?;
        let list_n = usize::from(p[17]).min(100);
        let ext_n = usize::from(p[19]).min(40);
        check_exact_len(34, 4, p, 21 + (ext_n + list_n) * 24)?;
        let mut ExtList = Vec::with_capacity(ext_n);
        for i in 0..ext_n {
            let o = 21 + i * 24;
            ExtList.push(_trunk_download_result_zocl_list::from_bytes(&p[o..o + 24]));
        }
        let mut List = Vec::with_capacity(list_n);
        let base = 21 + ext_n * 24;
        for i in 0..list_n {
            let o = base + i * 24;
            List.push(_trunk_download_result_zocl_list::from_bytes(&p[o..o + 24]));
        }
        Ok(Self {
            byRetCode: p[0],
            dDalant: f64::from_le_bytes([p[1], p[2], p[3], p[4], p[5], p[6], p[7], p[8]]),
            dGold: f64::from_le_bytes([p[9], p[10], p[11], p[12], p[13], p[14], p[15], p[16]]),
            byPackNum: p[18],
            byExtPackNum: p[20],
            ExtList,
            List,
        })
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _trunk_extend_request_clzo {
    pub byDummy: u8,
}
impl _trunk_extend_request_clzo {
    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(34, 7, p, 1)?;
        Ok(Self { byDummy: p[0] })
    }
}

/// Native: `_trunk_extend_result_zocl` (`[34, 8]` S->C, `10B`, `.exe.h:107794`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _trunk_extend_result_zocl {
    pub byRetCode: u8,
    pub byPackNum: u8,
    pub dwLeftDalant: u32,
    pub dwConsumDanlant: u32,
}

impl _trunk_extend_result_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(10);
        b.put_u8(self.byRetCode);
        b.put_u8(self.byPackNum);
        b.put_u32_le(self.dwLeftDalant);
        b.put_u32_le(self.dwConsumDanlant);
        RfFrame::new(34, 8, b.freeze())
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _trunk_io_move_request_clzo {
    pub byStartStorageIndex: u8,
    pub byTarStorageIndex: u8,
    pub wItemSerial: u16,
    pub byClientSlotIndex: u8,
}
impl _trunk_io_move_request_clzo {
    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(5);
        b.put_u8(self.byStartStorageIndex);
        b.put_u8(self.byTarStorageIndex);
        b.put_u16_le(self.wItemSerial);
        b.put_u8(self.byClientSlotIndex);
        RfFrame::new(34, 14, b.freeze())
    }
    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(34, 14, p, 5)?;
        Ok(Self {
            byStartStorageIndex: p[0],
            byTarStorageIndex: p[1],
            wItemSerial: u16::from_le_bytes([p[2], p[3]]),
            byClientSlotIndex: p[4],
        })
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _trunk_io_swap_request_clzo {
    pub byStartStorageIndex: u8,
    pub byTarStorageIndex: u8,
    pub wStartItemSerial: u16,
    pub wTarItemSerial: u16,
}
impl _trunk_io_swap_request_clzo {
    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(34, 15, p, 6)?;
        Ok(Self {
            byStartStorageIndex: p[0],
            byTarStorageIndex: p[1],
            wStartItemSerial: u16::from_le_bytes([p[2], p[3]]),
            wTarItemSerial: u16::from_le_bytes([p[4], p[5]]),
        })
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _trunk_io_merge_request_clzo {
    pub byStartStorageIndex: u8,
    pub byTarStorageIndex: u8,
    pub wStartItemSerial: u16,
    pub wTarItemSerial: u16,
    pub wMoveAmount: u16,
}
impl _trunk_io_merge_request_clzo {
    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(34, 16, p, 8)?;
        Ok(Self {
            byStartStorageIndex: p[0],
            byTarStorageIndex: p[1],
            wStartItemSerial: u16::from_le_bytes([p[2], p[3]]),
            wTarItemSerial: u16::from_le_bytes([p[4], p[5]]),
            wMoveAmount: u16::from_le_bytes([p[6], p[7]]),
        })
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _trunk_io_result_zocl {
    pub byCase: u8,
    pub byRetCode: u8,
    pub dwLeftDalant: u32,
    pub dwConsumDanlant: u32,
}
impl _trunk_io_result_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(10);
        b.put_u8(self.byCase);
        b.put_u8(self.byRetCode);
        b.put_u32_le(self.dwLeftDalant);
        b.put_u32_le(self.dwConsumDanlant);
        RfFrame::new(34, 17, b.freeze())
    }
    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(34, 17, p, 10)?;
        Ok(Self {
            byCase: p[0],
            byRetCode: p[1],
            dwLeftDalant: u32::from_le_bytes([p[2], p[3], p[4], p[5]]),
            dwConsumDanlant: u32::from_le_bytes([p[6], p[7], p[8], p[9]]),
        })
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _trunk_io_money_request_clzo {
    pub byCase: u8,
    pub dwDalant: u32,
    pub dwGold: u32,
}
impl _trunk_io_money_request_clzo {
    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(9);
        b.put_u8(self.byCase);
        b.put_u32_le(self.dwDalant);
        b.put_u32_le(self.dwGold);
        RfFrame::new(34, 18, b.freeze())
    }
    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(34, 18, p, 9)?;
        Ok(Self {
            byCase: p[0],
            dwDalant: u32::from_le_bytes([p[1], p[2], p[3], p[4]]),
            dwGold: u32::from_le_bytes([p[5], p[6], p[7], p[8]]),
        })
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Default)]
pub struct _trunk_io_money_result_zocl {
    pub byRetCode: u8,
    pub dTrunkDalant: f64,
    pub dTrunkGold: f64,
    pub dwCharDalant: u32,
    pub dwCharGold: u32,
    pub dwFeeDalant: u32,
}
impl _trunk_io_money_result_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(29);
        b.put_u8(self.byRetCode);
        b.put_f64_le(self.dTrunkDalant);
        b.put_f64_le(self.dTrunkGold);
        b.put_u32_le(self.dwCharDalant);
        b.put_u32_le(self.dwCharGold);
        b.put_u32_le(self.dwFeeDalant);
        RfFrame::new(34, 19, b.freeze())
    }
    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(34, 19, p, 29)?;
        Ok(Self {
            byRetCode: p[0],
            dTrunkDalant: f64::from_le_bytes([p[1], p[2], p[3], p[4], p[5], p[6], p[7], p[8]]),
            dTrunkGold: f64::from_le_bytes([p[9], p[10], p[11], p[12], p[13], p[14], p[15], p[16]]),
            dwCharDalant: u32::from_le_bytes([p[17], p[18], p[19], p[20]]),
            dwCharGold: u32::from_le_bytes([p[21], p[22], p[23], p[24]]),
            dwFeeDalant: u32::from_le_bytes([p[25], p[26], p[27], p[28]]),
        })
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _request_csi_buy_clzo_item {
    pub nPrice: i32,
    pub byDiscount: u8,
    pub byTblCode: u8,
    pub wItemIdx: u16,
    pub wStoreIdx: u16,
    pub byOverlapNum: u8,
    pub nEvent: [i32; 8],
    pub byEventType: u8,
}

#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _request_csi_buy_clzo {
    pub bySetKind: u8,
    pub byCouponNum: u8,
    pub CouponItem: [_STORAGE_POS_INDIV; 3],
    pub item: Vec<_request_csi_buy_clzo_item>,
}
impl _request_csi_buy_clzo {
    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(57, 3, p, 15)?;
        let n = usize::from(p[0]).min(20);
        check_min_len(57, 3, p, 15 + n * 44)?;
        let CouponItem = [
            _STORAGE_POS_INDIV::from_bytes(&p[3..7]),
            _STORAGE_POS_INDIV::from_bytes(&p[7..11]),
            _STORAGE_POS_INDIV::from_bytes(&p[11..15]),
        ];
        let mut item = Vec::with_capacity(n);
        for i in 0..n {
            let b = &p[15 + i * 44..15 + (i + 1) * 44];
            let mut nEvent = [0i32; 8];
            for (k, ev) in nEvent.iter_mut().enumerate() {
                let eo = 11 + k * 4;
                *ev = i32::from_le_bytes([b[eo], b[eo + 1], b[eo + 2], b[eo + 3]]);
            }
            item.push(_request_csi_buy_clzo_item {
                nPrice: i32::from_le_bytes([b[0], b[1], b[2], b[3]]),
                byDiscount: b[4],
                byTblCode: b[5],
                wItemIdx: u16::from_le_bytes([b[6], b[7]]),
                wStoreIdx: u16::from_le_bytes([b[8], b[9]]),
                byOverlapNum: b[10],
                nEvent,
                byEventType: b[43],
            });
        }
        Ok(Self {
            bySetKind: p[1],
            byCouponNum: p[2],
            CouponItem,
            item,
        })
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _result_csi_buy_zocl_item {
    pub byTblCode: u8,
    pub wItemIdx: u16,
    pub dwDur: u32,
    pub dwUp: u32,
    pub dwItemSerial: u32,
    pub byCsMethod: u8,
    pub dwT: u32,
}

#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _result_csi_buy_zocl {
    pub nCashAmount: i32,
    pub bAdjustDiscount: bool,
    pub item: Vec<_result_csi_buy_zocl_item>,
}
impl _result_csi_buy_zocl {
    pub fn encode(&self) -> RfFrame {
        let n = self.item.len().min(40);
        let mut b = BytesMut::with_capacity(6 + n * 20);
        b.put_i32_le(self.nCashAmount);
        b.put_u8(n as u8);
        b.put_u8(u8::from(self.bAdjustDiscount));
        for it in self.item.iter().take(n) {
            b.put_u8(it.byTblCode);
            b.put_u16_le(it.wItemIdx);
            b.put_u32_le(it.dwDur);
            b.put_u32_le(it.dwUp);
            b.put_u32_le(it.dwItemSerial);
            b.put_u8(it.byCsMethod);
            b.put_u32_le(it.dwT);
        }
        RfFrame::new(57, 4, b.freeze())
    }
}

/// Native: `_result_csi_error_zocl` (S->C, `1B`), `ICsSendInterface::SendMsg_Error` (`.c:331828`).
/// The type bytes are the string "9", so the second one is 0.
pub fn cash_shop_error(byRetCode: u8) -> RfFrame {
    RfFrame::new(57, 0, vec![byRetCode])
}

/// Native: `struct _request_csi_goods_list_clzo` (`[57, 1]` C->S, empty C++ struct = `1B` on wire).
/// Dispatched in `ClientLineAnalysis` (`case 56` => `type0 = 57`, `v79 == 1`)
/// to `CashItemRemoteStore::GoodsList` (`.c:322617-322636`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _request_csi_goods_list_clzo;

impl _request_csi_goods_list_clzo {
    pub const TYPE0: u8 = 57;
    pub const TYPE1: u8 = 1;

    pub fn encode(&self) -> RfFrame {
        RfFrame::new(Self::TYPE0, Self::TYPE1, vec![0u8])
    }

    pub fn decode(_p: &[u8]) -> Result<Self, ProtocolError> {
        Ok(Self)
    }
}

/// Native: `struct _result_csi_goods_list_zocl` (`[57, 2]` S->C, `13B`) @ `.h:37574-37583`.
/// Sent by `CashItemRemoteStore::GoodsListBuyByGold` / `ICsSendInterface::SendMsg_GoodsList`
/// (`.c:327409-327413`, `.c:331850-331880`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _result_csi_goods_list_zocl {
    pub nCashAmount: i32,
    pub bAdjustDiscountRate: bool,
    pub bOneNOne: bool,
    pub bSetDiscount: bool,
    pub bySetDiscount: [u8; 4],
    pub bLimSale: bool,
    pub byLimDiscount: u8,
}

impl _result_csi_goods_list_zocl {
    pub const TYPE0: u8 = 57;
    pub const TYPE1: u8 = 2;
    pub const SIZE: usize = 13;

    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(Self::SIZE);
        b.put_i32_le(self.nCashAmount);
        b.put_u8(u8::from(self.bAdjustDiscountRate));
        b.put_u8(u8::from(self.bOneNOne));
        b.put_u8(u8::from(self.bSetDiscount));
        b.put_slice(&self.bySetDiscount);
        b.put_u8(u8::from(self.bLimSale));
        b.put_u8(self.byLimDiscount);
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
        Ok(Self {
            nCashAmount: i32::from_le_bytes([p[0], p[1], p[2], p[3]]),
            bAdjustDiscountRate: p[4] != 0,
            bOneNOne: p[5] != 0,
            bSetDiscount: p[6] != 0,
            bySetDiscount: [p[7], p[8], p[9], p[10]],
            bLimSale: p[11] != 0,
            byLimDiscount: p[12],
        })
    }
}

/// Native: `_trunk_change_passwd_request_clzo` (`[34, 5]` C->S, `44B`, `.exe.h:104368`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _trunk_change_passwd_request_clzo {
    pub wszPrevPasswd: [u8; 13],
    pub wszChngPasswd: [u8; 13],
    pub byHintIndex: u8,
    pub wszHintAnswer: [u8; 17],
}

impl _trunk_change_passwd_request_clzo {
    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(44);
        b.put_slice(&self.wszPrevPasswd);
        b.put_slice(&self.wszChngPasswd);
        b.put_u8(self.byHintIndex);
        b.put_slice(&self.wszHintAnswer);
        RfFrame::new(34, 5, b.freeze())
    }
    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(34, 5, p, 44)?;
        let mut req = Self {
            byHintIndex: p[26],
            ..Default::default()
        };
        req.wszPrevPasswd.copy_from_slice(&p[..13]);
        req.wszChngPasswd.copy_from_slice(&p[13..26]);
        req.wszHintAnswer.copy_from_slice(&p[27..44]);
        Ok(req)
    }
}

/// Native: `_trunk_change_passwd_result_zocl` (`[34, 6]` S->C, `1B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _trunk_change_passwd_result_zocl {
    pub byRetCode: u8,
}

impl _trunk_change_passwd_result_zocl {
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(34, 6, vec![self.byRetCode])
    }
}

/// Native: `_trunk_alter_item_slot_request_clzo` (`[34, 9]` C->S, `6B`, `.exe.h:104411`): one
/// item for each packet.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _trunk_alter_item_slot_request_clzo {
    pub dwItemSerial: u32,
    pub byClientSlotIndex: u8,
    pub byStorageIndex: u8,
}

impl _trunk_alter_item_slot_request_clzo {
    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(6);
        b.put_u32_le(self.dwItemSerial);
        b.put_u8(self.byClientSlotIndex);
        b.put_u8(self.byStorageIndex);
        RfFrame::new(34, 9, b.freeze())
    }
    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(34, 9, p, 6)?;
        Ok(Self {
            dwItemSerial: u32::from_le_bytes([p[0], p[1], p[2], p[3]]),
            byClientSlotIndex: p[4],
            byStorageIndex: p[5],
        })
    }
}

/// Native: `_trunk_res_division_request_clzo` (`[34, 10]`) and
/// `_trunk_potionsocket_division_request_clzo` (`[34, 12]`), C->S, `7B`.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _trunk_division_request_clzo {
    pub wStartSerial: u16,
    pub wTarSerial: u16,
    pub wMoveAmount: u16,
    pub byStorageIndex: u8,
}

impl _trunk_division_request_clzo {
    pub fn encode(&self, minor: u8) -> RfFrame {
        let mut b = BytesMut::with_capacity(7);
        b.put_u16_le(self.wStartSerial);
        b.put_u16_le(self.wTarSerial);
        b.put_u16_le(self.wMoveAmount);
        b.put_u8(self.byStorageIndex);
        RfFrame::new(34, minor, b.freeze())
    }
    pub fn decode(minor: u8, p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(34, minor, p, 7)?;
        Ok(Self {
            wStartSerial: u16::from_le_bytes([p[0], p[1]]),
            wTarSerial: u16::from_le_bytes([p[2], p[3]]),
            wMoveAmount: u16::from_le_bytes([p[4], p[5]]),
            byStorageIndex: p[6],
        })
    }
}

/// Native: `_trunk_res_division_result_zocl` (`[34, 11]`) and
/// `_trunk_potionsocket_division_result_zocl` (`[34, 13]`), S->C, `9B`.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _trunk_division_result_zocl {
    pub byErrCode: u8,
    pub wParentSerial: u16,
    pub wParentAmount: u16,
    pub wChildSerial: u16,
    pub wChildAmount: u16,
}

impl _trunk_division_result_zocl {
    pub fn encode(&self, minor: u8) -> RfFrame {
        let mut b = BytesMut::with_capacity(9);
        b.put_u8(self.byErrCode);
        b.put_u16_le(self.wParentSerial);
        b.put_u16_le(self.wParentAmount);
        b.put_u16_le(self.wChildSerial);
        b.put_u16_le(self.wChildAmount);
        RfFrame::new(34, minor, b.freeze())
    }
}

/// Native: `_trunk_pw_hint_index_result_zocl` (`[34, 21]` S->C, `2B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _trunk_pw_hint_index_result_zocl {
    pub byRetCode: u8,
    pub byHintIndex: u8,
}

impl _trunk_pw_hint_index_result_zocl {
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(34, 21, vec![self.byRetCode, self.byHintIndex])
    }
    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(34, 21, p, 2)?;
        Ok(Self {
            byRetCode: p[0],
            byHintIndex: p[1],
        })
    }
}

/// Native: `_trunk_hint_answer_request_clzo` (`[34, 22]` C->S, `17B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _trunk_hint_answer_request_clzo {
    pub wszHintAnswer: [u8; 17],
}

impl _trunk_hint_answer_request_clzo {
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(34, 22, self.wszHintAnswer.to_vec())
    }
    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(34, 22, p, 17)?;
        let mut wszHintAnswer = [0u8; 17];
        wszHintAnswer.copy_from_slice(p);
        Ok(Self { wszHintAnswer })
    }
}

/// Native: `_trunk_hint_answer_result_zocl` (`[34, 23]` S->C, `14B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _trunk_hint_answer_result_zocl {
    pub byRetCode: u8,
    pub wszPassword: [u8; 13],
}

impl _trunk_hint_answer_result_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(14);
        b.put_u8(self.byRetCode);
        b.put_slice(&self.wszPassword);
        RfFrame::new(34, 23, b.freeze())
    }
    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(34, 23, p, 14)?;
        let mut wszPassword = [0u8; 13];
        wszPassword.copy_from_slice(&p[1..14]);
        Ok(Self {
            byRetCode: p[0],
            wszPassword,
        })
    }
}
