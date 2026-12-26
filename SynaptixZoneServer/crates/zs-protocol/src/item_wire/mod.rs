//! M4 Inventory, Equipment, Ground Loot (`CItemBox`), Item Upgrade (`+1..+7` + Talics),
//! NPC Store, Currency Exchange (`Dalant`/`Gold`), Bank Trunk Storage & Cash Shop wire codecs.
//!
//! Verified 1:1 against `ZoneServer_Regular_1_0_x64 (Default).exe` (`ImageBase = 0x140000000`).

#![allow(non_snake_case, non_camel_case_types)]

pub mod bank_wire;
pub mod economy_wire;
pub mod equip_and_slot;
pub mod trunk_and_cash_wire;

pub use bank_wire::*;
pub use economy_wire::*;
pub use equip_and_slot::*;
pub use trunk_and_cash_wire::*;

use bytes::{BufMut, BytesMut};

use crate::frame::RfFrame;
use crate::{check_exact_len, check_min_len, ProtocolError};

/// Native: `struct _STORAGE_POS_INDIV` (`sizeof == 4`) @ `.h:18516-18528`
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _STORAGE_POS_INDIV {
    pub byStorageCode: u8,
    pub wItemSerial: u16,
    pub byNum: u8,
}

impl _STORAGE_POS_INDIV {
    pub const SIZE: usize = 4;

    #[inline]
    pub fn write_into(&self, dst: &mut BytesMut) {
        dst.put_u8(self.byStorageCode);
        dst.put_u16_le(self.wItemSerial);
        dst.put_u8(self.byNum);
    }

    #[inline]
    pub fn from_bytes(b: &[u8]) -> Self {
        Self {
            byStorageCode: b[0],
            wItemSerial: u16::from_le_bytes([b[1], b[2]]),
            byNum: b[3],
        }
    }
}

/// Native: `struct _CHRID` (`sizeof == 7`) @ `.h:36920-36925`
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _CHRID {
    pub byID: u8,
    pub wIndex: u16,
    pub dwSerial: u32,
}

impl _CHRID {
    pub const SIZE: usize = 7;

    #[inline]
    pub fn write_into(&self, dst: &mut BytesMut) {
        dst.put_u8(self.byID);
        dst.put_u16_le(self.wIndex);
        dst.put_u32_le(self.dwSerial);
    }

    #[inline]
    pub fn from_bytes(b: &[u8]) -> Self {
        Self {
            byID: b[0],
            wIndex: u16::from_le_bytes([b[1], b[2]]),
            dwSerial: u32::from_le_bytes([b[3], b[4], b[5], b[6]]),
        }
    }
}

/// Native: `struct _use_fire_cracker_item_request_clzo` (`[7, 37]` C→S, `2B`, `.h:104984-104987`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _use_fire_cracker_item_request_clzo {
    pub wSerial: u16,
}

impl _use_fire_cracker_item_request_clzo {
    pub const TYPE0: u8 = 7;
    pub const TYPE1: u8 = 37;
    pub const SIZE: usize = 2;

    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(Self::SIZE);
        b.put_u16_le(self.wSerial);
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
        Ok(Self {
            wSerial: u16::from_le_bytes([p[0], p[1]]),
        })
    }
}

/// Native: `struct _use_fire_cracker_item_result_zocl` (`[7, 38]` S→C, `3B`, `.h:104977-104981`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _use_fire_cracker_item_result_zocl {
    pub cRet: i8,
    pub wSerial: u16,
}

impl _use_fire_cracker_item_result_zocl {
    pub const TYPE0: u8 = 7;
    pub const TYPE1: u8 = 38;
    pub const SIZE: usize = 3;

    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(Self::SIZE);
        b.put_i8(self.cRet);
        b.put_u16_le(self.wSerial);
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
        Ok(Self {
            cRet: p[0] as i8,
            wSerial: u16::from_le_bytes([p[1], p[2]]),
        })
    }
}

/// Native: `struct _set_item_check_request_clzo` (`[7, 45]` C→S, `7B`, `.exe.h:33206-33212`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _set_item_check_request_clzo {
    pub bSet: u8,
    pub dwSetIndex: u32,
    pub bySetItemNum: u8,
    pub bySetEffectNum: u8,
}

impl _set_item_check_request_clzo {
    pub const TYPE0: u8 = 7;
    pub const TYPE1: u8 = 45;
    pub const SIZE: usize = 7;

    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(Self::SIZE);
        b.put_u8(self.bSet);
        b.put_u32_le(self.dwSetIndex);
        b.put_u8(self.bySetItemNum);
        b.put_u8(self.bySetEffectNum);
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
        Ok(Self {
            bSet: p[0],
            dwSetIndex: u32::from_le_bytes([p[1], p[2], p[3], p[4]]),
            bySetItemNum: p[5],
            bySetEffectNum: p[6],
        })
    }
}

/// Native: `struct _set_item_check_result_zocl` (`[7, 46]` S→C, `6B`, `.exe.h:38172-38177`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _set_item_check_result_zocl {
    pub byResult: u8,
    pub dwSetIndex: u32,
    pub bySetEffectNum: u8,
}

impl _set_item_check_result_zocl {
    pub const TYPE0: u8 = 7;
    pub const TYPE1: u8 = 46;
    pub const SIZE: usize = 6;

    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(Self::SIZE);
        b.put_u8(self.byResult);
        b.put_u32_le(self.dwSetIndex);
        b.put_u8(self.bySetEffectNum);
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
        Ok(Self {
            byResult: p[0],
            dwSetIndex: u32::from_le_bytes([p[1], p[2], p[3], p[4]]),
            bySetEffectNum: p[5],
        })
    }
}

/// Native: `struct _use_fire_cracker_item_inform_zocl` (`[7, 39]` S→C AOI, `6B`, `.h:104990-104994`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _use_fire_cracker_item_inform_zocl {
    pub dwUserObjSerial: u32,
    pub wItemIndex: u16,
}

impl _use_fire_cracker_item_inform_zocl {
    pub const TYPE0: u8 = 7;
    pub const TYPE1: u8 = 39;
    pub const SIZE: usize = 6;

    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(Self::SIZE);
        b.put_u32_le(self.dwUserObjSerial);
        b.put_u16_le(self.wItemIndex);
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
        Ok(Self {
            dwUserObjSerial: u32::from_le_bytes([p[0], p[1], p[2], p[3]]),
            wItemIndex: u16::from_le_bytes([p[4], p[5]]),
        })
    }
}

/// Native: `struct _itembox_create_zocl` (`[3, 20]` S->C, `25B` = `0x19`)
/// Authority: `CItemBox::SendMsg_Create` @ `0x14010F3D0` (`.h:105804-105815`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _itembox_create_zocl {
    pub byItemTableCode: u8,
    pub wItemRecIndex: u16,
    pub byAmount: u8,
    pub wBoxIndex: u16,
    pub dwOwerSerial: u32,
    pub idDumber: _CHRID,
    pub byState: u8,
    pub zPos: [i16; 3],
    pub byThrowerRace: u8,
}

impl _itembox_create_zocl {
    pub const TYPE0: u8 = 3;
    pub const TYPE1: u8 = 20;
    pub const SIZE: usize = 25;

    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(Self::SIZE);
        b.put_u8(self.byItemTableCode);
        b.put_u16_le(self.wItemRecIndex);
        b.put_u8(self.byAmount);
        b.put_u16_le(self.wBoxIndex);
        b.put_u32_le(self.dwOwerSerial);
        self.idDumber.write_into(&mut b);
        b.put_u8(self.byState);
        for &c in &self.zPos {
            b.put_i16_le(c);
        }
        b.put_u8(self.byThrowerRace);
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
        Ok(Self {
            byItemTableCode: p[0],
            wItemRecIndex: u16::from_le_bytes([p[1], p[2]]),
            byAmount: p[3],
            wBoxIndex: u16::from_le_bytes([p[4], p[5]]),
            dwOwerSerial: u32::from_le_bytes([p[6], p[7], p[8], p[9]]),
            idDumber: _CHRID::from_bytes(&p[10..17]),
            byState: p[17],
            zPos: [
                i16::from_le_bytes([p[18], p[19]]),
                i16::from_le_bytes([p[20], p[21]]),
                i16::from_le_bytes([p[22], p[23]]),
            ],
            byThrowerRace: p[24],
        })
    }
}

/// Native: `struct _itembox_destroy_zocl` (`[3, 28]` S->C, `2B`, `SendMsg_Destroy` @ `0x14010F5A0`)
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _itembox_destroy_zocl {
    pub wIndex: u16,
}

impl _itembox_destroy_zocl {
    pub const TYPE0: u8 = 3;
    pub const TYPE1: u8 = 28;
    pub const SIZE: usize = 2;

    pub fn encode(&self) -> RfFrame {
        RfFrame::new(Self::TYPE0, Self::TYPE1, self.wIndex.to_le_bytes().to_vec())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
        Ok(Self {
            wIndex: u16::from_le_bytes([p[0], p[1]]),
        })
    }
}

/// Native: `struct _itembox_take_request_clzo` (`[7, 2]` C->S, `4B`) @ `.h:104904-104910`
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _itembox_take_request_clzo {
    pub wItemBoxIndex: u16,
    pub wAddSerial: u16,
}

impl _itembox_take_request_clzo {
    pub const TYPE0: u8 = 7;
    pub const TYPE1: u8 = 2;
    pub const SIZE: usize = 4;

    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(Self::SIZE);
        b.put_u16_le(self.wItemBoxIndex);
        b.put_u16_le(self.wAddSerial);
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
        Ok(Self {
            wItemBoxIndex: u16::from_le_bytes([p[0], p[1]]),
            wAddSerial: u16::from_le_bytes([p[2], p[3]]),
        })
    }
}

/// Native: `struct _itembox_take_new_result_zocl` (`[7, 3]` S->C, `1B` err / `23B` ok)
/// Authority: `CPlayer::SendMsg_TakeNewResult` @ `0x140099EE0` (`.h:41086-41096`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _itembox_take_new_result_zocl {
    pub sErrorCode: i8,
    pub byItemTableCode: u8,
    pub wItemIndex: u16,
    pub dwCurDurPoint: u64,
    pub dwUptInfo: u32,
    pub wItemSerial: u16,
    pub byCsMethod: u8,
    pub dwT: u32,
}

impl _itembox_take_new_result_zocl {
    pub const TYPE0: u8 = 7;
    pub const TYPE1: u8 = 3;
    pub const FULL_SIZE: usize = 23;

    pub fn encode(&self) -> RfFrame {
        if self.sErrorCode != 0 {
            return RfFrame::new(Self::TYPE0, Self::TYPE1, vec![self.sErrorCode as u8]);
        }
        let mut b = BytesMut::with_capacity(Self::FULL_SIZE);
        b.put_i8(0);
        b.put_u8(self.byItemTableCode);
        b.put_u16_le(self.wItemIndex);
        b.put_u64_le(self.dwCurDurPoint);
        b.put_u32_le(self.dwUptInfo);
        b.put_u16_le(self.wItemSerial);
        b.put_u8(self.byCsMethod);
        b.put_u32_le(self.dwT);
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, 1)?;
        let err = p[0] as i8;
        if err != 0 && p.len() == 1 {
            return Ok(Self {
                sErrorCode: err,
                ..Default::default()
            });
        }
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::FULL_SIZE)?;
        Ok(Self {
            sErrorCode: err,
            byItemTableCode: p[1],
            wItemIndex: u16::from_le_bytes([p[2], p[3]]),
            dwCurDurPoint: u64::from_le_bytes([p[4], p[5], p[6], p[7], p[8], p[9], p[10], p[11]]),
            dwUptInfo: u32::from_le_bytes([p[12], p[13], p[14], p[15]]),
            wItemSerial: u16::from_le_bytes([p[16], p[17]]),
            byCsMethod: p[18],
            dwT: u32::from_le_bytes([p[19], p[20], p[21], p[22]]),
        })
    }
}

/// Native: `struct _itembox_take_add_result_zocl` (`[7, 4]` S->C, `1B` err / `4B` ok)
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _itembox_take_add_result_zocl {
    pub sErrorCode: i8,
    pub wItemSerial: u16,
    pub byAmount: u8,
}

impl _itembox_take_add_result_zocl {
    pub const TYPE0: u8 = 7;
    pub const TYPE1: u8 = 4;
    pub const FULL_SIZE: usize = 4;

    pub fn encode(&self) -> RfFrame {
        if self.sErrorCode != 0 {
            return RfFrame::new(Self::TYPE0, Self::TYPE1, vec![self.sErrorCode as u8]);
        }
        let mut b = BytesMut::with_capacity(Self::FULL_SIZE);
        b.put_i8(0);
        b.put_u16_le(self.wItemSerial);
        b.put_u8(self.byAmount);
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, 1)?;
        let err = p[0] as i8;
        if err != 0 && p.len() == 1 {
            return Ok(Self {
                sErrorCode: err,
                ..Default::default()
            });
        }
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::FULL_SIZE)?;
        Ok(Self {
            sErrorCode: err,
            wItemSerial: u16::from_le_bytes([p[1], p[2]]),
            byAmount: p[3],
        })
    }
}
