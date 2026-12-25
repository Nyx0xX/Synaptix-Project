//! M4 Inventory, Equipment, Ground Loot (`CItemBox`), Item Upgrade (`+1..+7` + Talics),
//! NPC Store, Currency Exchange (`Dalant`/`Gold`), Bank Trunk Storage & Cash Shop wire codecs.
//!
//! Every opcode, struct layout, and dynamic size formula is verified 1:1 against
//! `ZoneServer_Regular_1_0_x64 (Default).exe` (`ImageBase = 0x140000000`, `.c` / `.h`).

#![allow(non_snake_case, non_camel_case_types)]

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

/// Native: `struct _itembox_create_zocl` (`[3, 20]` S->C, `25B` = `0x19`)
/// Authority: `CItemBox::SendMsg_Create` @ `0x14010F3D0` (`.c:158314-158352`, `.h:105804-105815`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _itembox_create_zocl {
    pub byItemTableCode: u8,
    pub wItemRecIndex: u16,
    pub byAmount: u8,
    pub wBoxIndex: u16,
    /// Native PDB typo preserved verbatim (`dwOwerSerial`).
    pub dwOwerSerial: u32,
    /// Native PDB typo preserved verbatim (`idDumber`).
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
        for &coord in &self.zPos {
            b.put_i16_le(coord);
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

/// Native: `struct _itembox_destroy_zocl` (`[3, 28]` S->C, `2B`)
/// Authority: `CItemBox::SendMsg_Destroy` @ `0x14010F5A0` (`.c:158353-158373`, `.h:105817-105822`).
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
/// Authority: `CPlayer::SendMsg_TakeNewResult` @ `0x140099EE0` (`.c:102286-102318`, `.h:41086-41096`).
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
/// Authority: `CPlayer::SendMsg_TakeAddResult` @ `0x14009A000` (`.c:102319-102346`, `.h:32278-32285`).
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

macro_rules! impl_single_pos_req {
    ($name:ident, $t0:expr, $t1:expr, $doc:expr) => {
        #[doc = $doc]
        #[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
        pub struct $name {
            pub Item: _STORAGE_POS_INDIV,
        }

        impl $name {
            pub const TYPE0: u8 = $t0;
            pub const TYPE1: u8 = $t1;
            pub const SIZE: usize = 4;

            pub fn encode(&self) -> RfFrame {
                let mut b = BytesMut::with_capacity(Self::SIZE);
                self.Item.write_into(&mut b);
                RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
            }

            pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
                check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
                Ok(Self {
                    Item: _STORAGE_POS_INDIV::from_bytes(p),
                })
            }
        }
    };
}

macro_rules! impl_u8_err_res {
    ($name:ident, $field:ident, $t0:expr, $t1:expr, $doc:expr) => {
        #[doc = $doc]
        #[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
        pub struct $name {
            pub $field: u8,
        }

        impl $name {
            pub const TYPE0: u8 = $t0;
            pub const TYPE1: u8 = $t1;
            pub const SIZE: usize = 1;

            pub fn encode(&self) -> RfFrame {
                RfFrame::new(Self::TYPE0, Self::TYPE1, vec![self.$field])
            }

            pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
                check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
                Ok(Self { $field: p[0] })
            }
        }
    };
}

impl_single_pos_req!(
    _throw_storage_request_clzo,
    7,
    5,
    "Native: `struct _throw_storage_request_clzo` (`[7, 5]` C->S, `4B`) @ `.h:104911-104916`"
);
impl_u8_err_res!(
    _throw_storage_result_zocl,
    byErrCode,
    7,
    6,
    "Native: `struct _throw_storage_result_zocl` (`[7, 6]` S->C, `1B`, `SendMsg_ThrowStorageResult` @ `0x14009A0C0`)"
);
impl_single_pos_req!(
    _equip_part_request_clzo,
    7,
    9,
    "Native: `struct _equip_part_request_clzo` (`[7, 9]` C->S, `4B`) @ `.h:104924-104929`"
);
impl_u8_err_res!(
    _equip_part_result_zocl,
    byErrCode,
    7,
    10,
    "Native: `struct _equip_part_result_zocl` (`[7, 10]` S->C, `1B`, `SendMsg_EquipPartResult` @ `0x14009B5D0`)"
);
impl_u8_err_res!(
    _embellish_result_zocl,
    byErrCode,
    7,
    12,
    "Native: `struct _embellish_result_zocl` (`[7, 12]` S->C, `1B`, `SendMsg_EmbellishResult` @ `0x14009B660`)"
);
impl_single_pos_req!(
    _off_part_request_clzo,
    7,
    13,
    "Native: `struct _off_part_request_clzo` (`[7, 13]` C->S, `4B`) @ `.h:104937-104942`"
);
impl_u8_err_res!(
    _off_part_result_zocl,
    byErrCode,
    7,
    14,
    "Native: `struct _off_part_result_zocl` (`[7, 14]` S->C, `1B`, `SendMsg_OffPartResult` @ `0x14009B6F0`)"
);
impl_u8_err_res!(
    _upgrade_item_result_zocl,
    byErrCode,
    7,
    18,
    "Native: `struct _upgrade_item_result_zocl` (`[7, 18]` S->C, `1B`, `SendMsg_ItemUpgrade` @ `0x14009BE00`)"
);
impl_u8_err_res!(
    _downgrade_item_result_zocl,
    byErrCode,
    7,
    20,
    "Native: `struct _downgrade_item_result_zocl` (`[7, 20]` S->C, `1B`, `SendMsg_ItemDowngrade` @ `0x14009BE90`)"
);
impl_u8_err_res!(
    _add_bag_result_zocl,
    byErrCode,
    7,
    22,
    "Native: `struct _add_bag_result_zocl` (`[7, 22]` S->C, `1B`, `SendMsg_AddBagResult` @ `0x14009FC20`)"
);
impl_u8_err_res!(
    _trunk_create_cost_is_free_result_zocl,
    byRet,
    34,
    25,
    "Native: `struct _trunk_create_cost_is_free_result_zocl` (`[34, 25]` S->C, `1B`) @ `.h:104456-104461`"
);

/// Native: `struct _use_potion_request_clzo` (`[7, 7]` C->S, `11B`) @ `.h:104917-104923`
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _use_potion_request_clzo {
    pub idDst: _CHRID,
    pub Item: _STORAGE_POS_INDIV,
}

impl _use_potion_request_clzo {
    pub const TYPE0: u8 = 7;
    pub const TYPE1: u8 = 7;
    pub const SIZE: usize = 11;

    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(Self::SIZE);
        self.idDst.write_into(&mut b);
        self.Item.write_into(&mut b);
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
        Ok(Self {
            idDst: _CHRID::from_bytes(&p[0..7]),
            Item: _STORAGE_POS_INDIV::from_bytes(&p[7..11]),
        })
    }
}

/// Native: `struct _use_potion_result_zocl` (`[7, 8]` S->C, `10B` = `0x0A`)
/// Authority: `CPlayer::SendMsg_UsePotionResult` @ `0x14009B310` (`.c:102866-102895`, `.h:106653-106663`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _use_potion_result_zocl {
    pub byErrCode: u8,
    pub wPotionSerial: u16,
    pub wHP: u16,
    pub wFP: u16,
    pub wSP: u16,
    pub byLeftNum: u8,
}

impl _use_potion_result_zocl {
    pub const TYPE0: u8 = 7;
    pub const TYPE1: u8 = 8;
    pub const SIZE: usize = 10;

    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(Self::SIZE);
        b.put_u8(self.byErrCode);
        b.put_u16_le(self.wPotionSerial);
        b.put_u16_le(self.wHP);
        b.put_u16_le(self.wFP);
        b.put_u16_le(self.wSP);
        b.put_u8(self.byLeftNum);
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
        Ok(Self {
            byErrCode: p[0],
            wPotionSerial: u16::from_le_bytes([p[1], p[2]]),
            wHP: u16::from_le_bytes([p[3], p[4]]),
            wFP: u16::from_le_bytes([p[5], p[6]]),
            wSP: u16::from_le_bytes([p[7], p[8]]),
            byLeftNum: p[9],
        })
    }
}

/// Native: `struct _embellish_request_clzo` (`[7, 11]` C->S, `6B`) @ `.h:104930-104936`
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _embellish_request_clzo {
    pub Item: _STORAGE_POS_INDIV,
    pub wChangeSerial: u16,
}

impl _embellish_request_clzo {
    pub const TYPE0: u8 = 7;
    pub const TYPE1: u8 = 11;
    pub const SIZE: usize = 6;

    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(Self::SIZE);
        self.Item.write_into(&mut b);
        b.put_u16_le(self.wChangeSerial);
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
        Ok(Self {
            Item: _STORAGE_POS_INDIV::from_bytes(&p[0..4]),
            wChangeSerial: u16::from_le_bytes([p[4], p[5]]),
        })
    }
}

/// Native: `struct _upgrade_item_request_clzo` (`[7, 17]` C->S, `29B`) @ `.h:38637-38646`
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _upgrade_item_request_clzo {
    pub m_posUpgItem: _STORAGE_POS_INDIV,
    pub m_posTalik: _STORAGE_POS_INDIV,
    pub m_posToolItem: _STORAGE_POS_INDIV,
    pub byJewelNum: u8,
    pub m_posUpgJewel: [_STORAGE_POS_INDIV; 4],
}

impl _upgrade_item_request_clzo {
    pub const TYPE0: u8 = 7;
    pub const TYPE1: u8 = 17;
    pub const FULL_SIZE: usize = 29;

    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(Self::FULL_SIZE);
        self.m_posUpgItem.write_into(&mut b);
        self.m_posTalik.write_into(&mut b);
        self.m_posToolItem.write_into(&mut b);
        b.put_u8(self.byJewelNum);
        for j in &self.m_posUpgJewel {
            j.write_into(&mut b);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, 13)?;
        let byJewelNum = p[12].min(4);
        let needed = 13 + usize::from(byJewelNum) * 4;
        check_min_len(Self::TYPE0, Self::TYPE1, p, needed)?;
        let mut m_posUpgJewel = [_STORAGE_POS_INDIV::default(); 4];
        let avail = ((p.len() - 13) / 4).min(4);
        for (i, slot) in m_posUpgJewel.iter_mut().enumerate().take(avail) {
            let off = 13 + i * 4;
            *slot = _STORAGE_POS_INDIV::from_bytes(&p[off..off + 4]);
        }
        Ok(Self {
            m_posUpgItem: _STORAGE_POS_INDIV::from_bytes(&p[0..4]),
            m_posTalik: _STORAGE_POS_INDIV::from_bytes(&p[4..8]),
            m_posToolItem: _STORAGE_POS_INDIV::from_bytes(&p[8..12]),
            byJewelNum,
            m_posUpgJewel,
        })
    }
}

/// Native: `struct _downgrade_item_request_clzo` (`[7, 19]` C->S, `12B`) @ `.h:104943-104950`
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _downgrade_item_request_clzo {
    pub m_posUpgItem: _STORAGE_POS_INDIV,
    pub m_posTalik: _STORAGE_POS_INDIV,
    pub m_posToolItem: _STORAGE_POS_INDIV,
}

impl _downgrade_item_request_clzo {
    pub const TYPE0: u8 = 7;
    pub const TYPE1: u8 = 19;
    pub const SIZE: usize = 12;

    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(Self::SIZE);
        self.m_posUpgItem.write_into(&mut b);
        self.m_posTalik.write_into(&mut b);
        self.m_posToolItem.write_into(&mut b);
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
        Ok(Self {
            m_posUpgItem: _STORAGE_POS_INDIV::from_bytes(&p[0..4]),
            m_posTalik: _STORAGE_POS_INDIV::from_bytes(&p[4..8]),
            m_posToolItem: _STORAGE_POS_INDIV::from_bytes(&p[8..12]),
        })
    }
}

/// Native: `struct _add_bag_request_clzo` (`[7, 21]` C->S, `2B`) @ `.h:104951-104956`
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _add_bag_request_clzo {
    pub wBagItemSerial: u16,
}

impl _add_bag_request_clzo {
    pub const TYPE0: u8 = 7;
    pub const TYPE1: u8 = 21;
    pub const SIZE: usize = 2;

    pub fn encode(&self) -> RfFrame {
        RfFrame::new(
            Self::TYPE0,
            Self::TYPE1,
            self.wBagItemSerial.to_le_bytes().to_vec(),
        )
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
        Ok(Self {
            wBagItemSerial: u16::from_le_bytes([p[0], p[1]]),
        })
    }
}

/// Native: `struct _delete_storage_inform_zocl` (`[7, 23]` S->C, `3B`)
/// Authority: `CPlayer::SendMsg_DeleteStorageInform` @ `0x14009FCB0` (`.h:107002-107006`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _delete_storage_inform_zocl {
    pub byStorageCode: u8,
    pub wSerial: u16,
}

impl _delete_storage_inform_zocl {
    pub const TYPE0: u8 = 7;
    pub const TYPE1: u8 = 23;
    pub const SIZE: usize = 3;

    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(Self::SIZE);
        b.put_u8(self.byStorageCode);
        b.put_u16_le(self.wSerial);
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
        Ok(Self {
            byStorageCode: p[0],
            wSerial: u16::from_le_bytes([p[1], p[2]]),
        })
    }
}

/// Native: `struct _insert_item_inform_zocl` (`[17, 15]` S->C, `14B` = `0x0E`)
/// Authority: `CPlayer::SendMsg_InsertItemInform` @ `0x1400A3DD0` (`.h:107399-107407`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _insert_item_inform_zocl {
    pub byStorageCode: u8,
    pub byTableCode: u8,
    pub wItemIndex: u16,
    pub dwDurPoint: u32,
    pub wSerial: u16,
    pub dwLv: u32,
}

impl _insert_item_inform_zocl {
    pub const TYPE0: u8 = 17;
    pub const TYPE1: u8 = 15;
    pub const SIZE: usize = 14;

    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(Self::SIZE);
        b.put_u8(self.byStorageCode);
        b.put_u8(self.byTableCode);
        b.put_u16_le(self.wItemIndex);
        b.put_u32_le(self.dwDurPoint);
        b.put_u16_le(self.wSerial);
        b.put_u32_le(self.dwLv);
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
        Ok(Self {
            byStorageCode: p[0],
            byTableCode: p[1],
            wItemIndex: u16::from_le_bytes([p[2], p[3]]),
            dwDurPoint: u32::from_le_bytes([p[4], p[5], p[6], p[7]]),
            wSerial: u16::from_le_bytes([p[8], p[9]]),
            dwLv: u32::from_le_bytes([p[10], p[11], p[12], p[13]]),
        })
    }
}

/// Native: `struct _adjust_amount_inform_zocl` (`[20, 3]` S->C, `7B`)
/// Authority: `CPlayer::SendMsg_AdjustAmountInform` @ `0x14009FD50` (`.h:107009-107014`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _adjust_amount_inform_zocl {
    pub byStorageCode: u8,
    pub wSerial: u16,
    pub dwNewDur: u32,
}

impl _adjust_amount_inform_zocl {
    pub const TYPE0: u8 = 20;
    pub const TYPE1: u8 = 3;
    pub const SIZE: usize = 7;

    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(Self::SIZE);
        b.put_u8(self.byStorageCode);
        b.put_u16_le(self.wSerial);
        b.put_u32_le(self.dwNewDur);
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
        Ok(Self {
            byStorageCode: p[0],
            wSerial: u16::from_le_bytes([p[1], p[2]]),
            dwNewDur: u32::from_le_bytes([p[3], p[4], p[5], p[6]]),
        })
    }
}

/// Native: `struct _other_shape_change_zocl` (`[3, 34]` S->C, `12B` = `0x0C`)
/// Authority: `CPlayer::SendMsg_EquipPartChange` @ `0x140098B00` (`.c:101737-101774`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _other_shape_change_zocl {
    pub wIndex: u16,
    pub dwSerial: u32,
    pub wEquipVer: u16,
    pub byPartIndex: u8,
    pub wPartIndex: i16,
    pub byLv: u8,
}

impl _other_shape_change_zocl {
    pub const TYPE0: u8 = 3;
    pub const TYPE1: u8 = 34;
    pub const SIZE: usize = 12;

    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(Self::SIZE);
        b.put_u16_le(self.wIndex);
        b.put_u32_le(self.dwSerial);
        b.put_u16_le(self.wEquipVer);
        b.put_u8(self.byPartIndex);
        b.put_i16_le(self.wPartIndex);
        b.put_u8(self.byLv);
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
        Ok(Self {
            wIndex: u16::from_le_bytes([p[0], p[1]]),
            dwSerial: u32::from_le_bytes([p[2], p[3], p[4], p[5]]),
            wEquipVer: u16::from_le_bytes([p[6], p[7]]),
            byPartIndex: p[8],
            wPartIndex: i16::from_le_bytes([p[9], p[10]]),
            byLv: p[11],
        })
    }
}

/// Native: `struct _res_separation_request_clzo` (`[13, 6]` C->S, `3B`) @ `.h:104198-104202`
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _res_separation_request_clzo {
    pub wStartSerial: u16,
    pub byMoveAmount: u8,
}

impl _res_separation_request_clzo {
    pub const TYPE0: u8 = 13;
    pub const TYPE1: u8 = 6;
    pub const SIZE: usize = 3;

    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(Self::SIZE);
        b.put_u16_le(self.wStartSerial);
        b.put_u8(self.byMoveAmount);
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
        Ok(Self {
            wStartSerial: u16::from_le_bytes([p[0], p[1]]),
            byMoveAmount: p[2],
        })
    }
}

/// Native: `struct _res_separation_result_zocl` (`[13, 7]` S->C, `7B`)
/// Authority: `CPlayer::SendMsg_ResSeparation` @ `0x14009FA40` (`.h:106976-106983`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _res_separation_result_zocl {
    pub byErrCode: u8,
    pub wParentSerial: u16,
    pub byParentAmount: u8,
    pub wChildSerial: u16,
    pub byChildAmount: u8,
}

impl _res_separation_result_zocl {
    pub const TYPE0: u8 = 13;
    pub const TYPE1: u8 = 7;
    pub const SIZE: usize = 7;

    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(Self::SIZE);
        b.put_u8(self.byErrCode);
        b.put_u16_le(self.wParentSerial);
        b.put_u8(self.byParentAmount);
        b.put_u16_le(self.wChildSerial);
        b.put_u8(self.byChildAmount);
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
        Ok(Self {
            byErrCode: p[0],
            wParentSerial: u16::from_le_bytes([p[1], p[2]]),
            byParentAmount: p[3],
            wChildSerial: u16::from_le_bytes([p[4], p[5]]),
            byChildAmount: p[6],
        })
    }
}

/// Native: `struct _res_division_request_clzo` (`[13, 8]` C->S, `5B`) @ `.h:104205-104210`
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _res_division_request_clzo {
    pub wStartSerial: u16,
    pub wTarSerial: u16,
    pub byMoveAmount: u8,
}

impl _res_division_request_clzo {
    pub const TYPE0: u8 = 13;
    pub const TYPE1: u8 = 8;
    pub const SIZE: usize = 5;

    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(Self::SIZE);
        b.put_u16_le(self.wStartSerial);
        b.put_u16_le(self.wTarSerial);
        b.put_u8(self.byMoveAmount);
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
        Ok(Self {
            wStartSerial: u16::from_le_bytes([p[0], p[1]]),
            wTarSerial: u16::from_le_bytes([p[2], p[3]]),
            byMoveAmount: p[4],
        })
    }
}

/// Native: `struct _res_division_result_zocl` (`[13, 9]` S->C, `7B`)
/// Authority: `CPlayer::SendMsg_ResDivision` @ `0x14009FB20` (`.h:106986-106993`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _res_division_result_zocl {
    pub byErrCode: u8,
    pub wParentSerial: u16,
    pub byParentAmount: u8,
    pub wChildSerial: u16,
    pub byChildAmount: u8,
}

impl _res_division_result_zocl {
    pub const TYPE0: u8 = 13;
    pub const TYPE1: u8 = 9;
    pub const SIZE: usize = 7;

    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(Self::SIZE);
        b.put_u8(self.byErrCode);
        b.put_u16_le(self.wParentSerial);
        b.put_u8(self.byParentAmount);
        b.put_u16_le(self.wChildSerial);
        b.put_u8(self.byChildAmount);
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
        Ok(Self {
            byErrCode: p[0],
            wParentSerial: u16::from_le_bytes([p[1], p[2]]),
            byParentAmount: p[3],
            wChildSerial: u16::from_le_bytes([p[4], p[5]]),
            byChildAmount: p[6],
        })
    }
}

/// Native: `struct _alter_item_slot_request_clzo::__list` (`6B`) @ `.h:38157-38162`
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _alter_item_slot_request_clzo_list {
    pub byStorageIndex: u8,
    pub dwItemSerial: u32,
    pub byClientSlotIndex: u8,
}

/// Native: `struct _alter_item_slot_request_clzo` (`[13, 16]` C->S, `1 + 6 * byNum` B) @ `.h:38165-38169`
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _alter_item_slot_request_clzo {
    pub list: Vec<_alter_item_slot_request_clzo_list>,
}

impl _alter_item_slot_request_clzo {
    pub const TYPE0: u8 = 13;
    pub const TYPE1: u8 = 16;

    pub fn encode(&self) -> RfFrame {
        let n = self.list.len().min(100);
        let mut b = BytesMut::with_capacity(1 + n * 6);
        b.put_u8(n as u8);
        for item in self.list.iter().take(n) {
            b.put_u8(item.byStorageIndex);
            b.put_u32_le(item.dwItemSerial);
            b.put_u8(item.byClientSlotIndex);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, 1)?;
        let n = usize::from(p[0]).min(100);
        check_min_len(Self::TYPE0, Self::TYPE1, p, 1 + n * 6)?;
        let mut list = Vec::with_capacity(n);
        for i in 0..n {
            let off = 1 + i * 6;
            list.push(_alter_item_slot_request_clzo_list {
                byStorageIndex: p[off],
                dwItemSerial: u32::from_le_bytes([p[off + 1], p[off + 2], p[off + 3], p[off + 4]]),
                byClientSlotIndex: p[off + 5],
            });
        }
        Ok(Self { list })
    }
}

/// Native: `struct _alter_money_inform_zocl` (`[11, 19]` S->C, `9B`)
/// Authority: `CPlayer::SendMsg_AlterMoneyInform` @ `0x1400A2A00` (`.h:107299-107304`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _alter_money_inform_zocl {
    pub byReason: u8,
    pub dwGold: u32,
    pub dwDalant: u32,
}

impl _alter_money_inform_zocl {
    pub const TYPE0: u8 = 11;
    pub const TYPE1: u8 = 19;
    pub const SIZE: usize = 9;

    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(Self::SIZE);
        b.put_u8(self.byReason);
        b.put_u32_le(self.dwGold);
        b.put_u32_le(self.dwDalant);
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
        Ok(Self {
            byReason: p[0],
            dwGold: u32::from_le_bytes([p[1], p[2], p[3], p[4]]),
            dwDalant: u32::from_le_bytes([p[5], p[6], p[7], p[8]]),
        })
    }
}

/// Native: `struct _buy_store_request_clzo::_list` (`6B`) @ `.h:35065-35070`
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _buy_store_request_clzo_list {
    pub byStorageCode: u8,
    pub dwGoodSerial: u32,
    pub byAmount: u8,
}

/// Native: `struct _buy_store_request_clzo` (`[12, 1]` C->S, `9 + 6 * byBuyNum` B) @ `.h:35073-35079`
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _buy_store_request_clzo {
    pub dwStoreIndex: u32,
    /// Native PDB typo preserved verbatim (`bUseNPCLinkIntem`).
    pub bUseNPCLinkIntem: i32,
    pub OfferList: Vec<_buy_store_request_clzo_list>,
}

impl _buy_store_request_clzo {
    pub const TYPE0: u8 = 12;
    pub const TYPE1: u8 = 1;

    pub fn encode(&self) -> RfFrame {
        let n = self.OfferList.len().min(100);
        let mut b = BytesMut::with_capacity(9 + n * 6);
        b.put_u32_le(self.dwStoreIndex);
        b.put_u8(n as u8);
        b.put_i32_le(self.bUseNPCLinkIntem);
        for item in self.OfferList.iter().take(n) {
            b.put_u8(item.byStorageCode);
            b.put_u32_le(item.dwGoodSerial);
            b.put_u8(item.byAmount);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, 9)?;
        let dwStoreIndex = u32::from_le_bytes([p[0], p[1], p[2], p[3]]);
        let n = usize::from(p[4]).min(100);
        let bUseNPCLinkIntem = i32::from_le_bytes([p[5], p[6], p[7], p[8]]);
        check_min_len(Self::TYPE0, Self::TYPE1, p, 9 + n * 6)?;
        let mut OfferList = Vec::with_capacity(n);
        for i in 0..n {
            let off = 9 + i * 6;
            OfferList.push(_buy_store_request_clzo_list {
                byStorageCode: p[off],
                dwGoodSerial: u32::from_le_bytes([p[off + 1], p[off + 2], p[off + 3], p[off + 4]]),
                byAmount: p[off + 5],
            });
        }
        Ok(Self {
            dwStoreIndex,
            bUseNPCLinkIntem,
            OfferList,
        })
    }
}

/// Native: `struct _buy_store_success_zocl::_list` (`7B`) @ `.h:36645-36650`
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _buy_store_success_zocl_list {
    pub wSerial: u16,
    pub byCsMethod: u8,
    pub dwT: u32,
}

/// Native: `struct _buy_store_success_zocl` (`[12, 2]` S->C, `50 + 7 * byBuyNum` B)
/// Authority: `CPlayer::SendMsg_BuyItemStoreResult` @ `0x14009A960` (`.h:36653-36666`).
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _buy_store_success_zocl {
    pub dwLeftDalant: u32,
    pub dwLeftGold: u32,
    /// Native PDB typo preserved verbatim (`dwConsumDanlant`).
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
    pub const TYPE0: u8 = 12;
    pub const TYPE1: u8 = 2;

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
        for item in self.OfferList.iter().take(n) {
            b.put_u16_le(item.wSerial);
            b.put_u8(item.byCsMethod);
            b.put_u32_le(item.dwT);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, 50)?;
        let n = usize::from(p[49]).min(100);
        check_exact_len(Self::TYPE0, Self::TYPE1, p, 50 + n * 7)?;
        let mut OfferList = Vec::with_capacity(n);
        for i in 0..n {
            let off = 50 + i * 7;
            OfferList.push(_buy_store_success_zocl_list {
                wSerial: u16::from_le_bytes([p[off], p[off + 1]]),
                byCsMethod: p[off + 2],
                dwT: u32::from_le_bytes([p[off + 3], p[off + 4], p[off + 5], p[off + 6]]),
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

/// Native: `_buy_store_failure_zocl` (`[12, 3]` S->C, `29B` = `0x1D`)
/// Authority: `CPlayer::SendMsg_BuyItemStoreResult` @ `0x14009A960` (`.c:102658-102674`).
#[derive(Debug, Clone, Copy, PartialEq, Default)]
pub struct _buy_store_failure_zocl {
    pub dwDalant: u32,
    pub dwGold: u32,
    pub dPvpCash: f64,
    pub dwActPoint: [u32; 3],
    pub byErrCode: u8,
}

impl _buy_store_failure_zocl {
    pub const TYPE0: u8 = 12;
    pub const TYPE1: u8 = 3;
    pub const SIZE: usize = 29;

    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(Self::SIZE);
        b.put_u32_le(self.dwDalant);
        b.put_u32_le(self.dwGold);
        b.put_f64_le(self.dPvpCash);
        for &v in &self.dwActPoint {
            b.put_u32_le(v);
        }
        b.put_u8(self.byErrCode);
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
        Ok(Self {
            dwDalant: u32::from_le_bytes([p[0], p[1], p[2], p[3]]),
            dwGold: u32::from_le_bytes([p[4], p[5], p[6], p[7]]),
            dPvpCash: f64::from_le_bytes([p[8], p[9], p[10], p[11], p[12], p[13], p[14], p[15]]),
            dwActPoint: [
                u32::from_le_bytes([p[16], p[17], p[18], p[19]]),
                u32::from_le_bytes([p[20], p[21], p[22], p[23]]),
                u32::from_le_bytes([p[24], p[25], p[26], p[27]]),
            ],
            byErrCode: p[28],
        })
    }
}

/// Native: `struct _sell_store_request_clzo::_list` (`4B`) @ `.h:36051-36056`
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _sell_store_request_clzo_list {
    pub byStorageCode: u8,
    pub wSerial: u16,
    pub byAmount: u8,
}

/// Native: `struct _sell_store_request_clzo` (`[12, 4]` C->S, `9 + 4 * bySellNum` B) @ `.h:36059-36065`
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _sell_store_request_clzo {
    pub dwStoreIndex: u32,
    pub bUseNPCLinkIntem: i32,
    pub Item: Vec<_sell_store_request_clzo_list>,
}

impl _sell_store_request_clzo {
    pub const TYPE0: u8 = 12;
    pub const TYPE1: u8 = 4;

    pub fn encode(&self) -> RfFrame {
        let n = self.Item.len().min(100);
        let mut b = BytesMut::with_capacity(9 + n * 4);
        b.put_u32_le(self.dwStoreIndex);
        b.put_u8(n as u8);
        b.put_i32_le(self.bUseNPCLinkIntem);
        for item in self.Item.iter().take(n) {
            b.put_u8(item.byStorageCode);
            b.put_u16_le(item.wSerial);
            b.put_u8(item.byAmount);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, 9)?;
        let dwStoreIndex = u32::from_le_bytes([p[0], p[1], p[2], p[3]]);
        let n = usize::from(p[4]).min(100);
        let bUseNPCLinkIntem = i32::from_le_bytes([p[5], p[6], p[7], p[8]]);
        check_min_len(Self::TYPE0, Self::TYPE1, p, 9 + n * 4)?;
        let mut Item = Vec::with_capacity(n);
        for i in 0..n {
            let off = 9 + i * 4;
            Item.push(_sell_store_request_clzo_list {
                byStorageCode: p[off],
                wSerial: u16::from_le_bytes([p[off + 1], p[off + 2]]),
                byAmount: p[off + 3],
            });
        }
        Ok(Self {
            dwStoreIndex,
            bUseNPCLinkIntem,
            Item,
        })
    }
}

/// Native: `struct _sell_store_result_zocl` (`[12, 5]` S->C, `19B` = `0x13`)
/// Authority: `CPlayer::SendMsg_SellItemStoreResult` @ `0x14009AD30` (`.h:106617-106626`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _sell_store_result_zocl {
    pub bSucc: u8,
    pub dwLeftDalant: u32,
    pub dwLeftGold: u32,
    /// Native PDB typo preserved verbatim (`dwProfitDanlant`).
    pub dwProfitDanlant: u32,
    pub dwProfitGold: u32,
    pub byDiscountRate: u8,
    pub byRetCode: u8,
}

impl _sell_store_result_zocl {
    pub const TYPE0: u8 = 12;
    pub const TYPE1: u8 = 5;
    pub const SIZE: usize = 19;

    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(Self::SIZE);
        b.put_u8(self.bSucc);
        b.put_u32_le(self.dwLeftDalant);
        b.put_u32_le(self.dwLeftGold);
        b.put_u32_le(self.dwProfitDanlant);
        b.put_u32_le(self.dwProfitGold);
        b.put_u8(self.byDiscountRate);
        b.put_u8(self.byRetCode);
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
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

/// Native: `struct _store_list_result_zocl::_store_pos` (`16B`) @ `.h:33540-33544`
#[derive(Debug, Clone, Copy, PartialEq, Default)]
pub struct _store_list_result_zocl_store_pos {
    pub dwStoreIndex: u32,
    pub fPos: [f32; 3],
}

/// Native: `struct _store_list_result_zocl` (`[12, 9]` S->C, `1 + 16 * byStoreNum` B) @ `.h:33547-33551`
#[derive(Debug, Clone, PartialEq, Default)]
pub struct _store_list_result_zocl {
    pub StorePos: Vec<_store_list_result_zocl_store_pos>,
}

impl _store_list_result_zocl {
    pub const TYPE0: u8 = 12;
    pub const TYPE1: u8 = 9;

    pub fn encode(&self) -> RfFrame {
        let n = self.StorePos.len().min(100);
        let mut b = BytesMut::with_capacity(1 + n * 16);
        b.put_u8(n as u8);
        for sp in self.StorePos.iter().take(n) {
            b.put_u32_le(sp.dwStoreIndex);
            for &coord in &sp.fPos {
                b.put_f32_le(coord);
            }
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, 1)?;
        let n = usize::from(p[0]).min(100);
        check_exact_len(Self::TYPE0, Self::TYPE1, p, 1 + n * 16)?;
        let mut StorePos = Vec::with_capacity(n);
        for i in 0..n {
            let off = 1 + i * 16;
            StorePos.push(_store_list_result_zocl_store_pos {
                dwStoreIndex: u32::from_le_bytes([p[off], p[off + 1], p[off + 2], p[off + 3]]),
                fPos: [
                    f32::from_le_bytes([p[off + 4], p[off + 5], p[off + 6], p[off + 7]]),
                    f32::from_le_bytes([p[off + 8], p[off + 9], p[off + 10], p[off + 11]]),
                    f32::from_le_bytes([p[off + 12], p[off + 13], p[off + 14], p[off + 15]]),
                ],
            });
        }
        Ok(Self { StorePos })
    }
}

/// Native: `struct _exchange_dalant_for_gold_request_clzo` (`[12, 10]` C->S, `4B`) @ `.h:104462-104467`
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _exchange_dalant_for_gold_request_clzo {
    pub dwDalant: u32,
}

impl _exchange_dalant_for_gold_request_clzo {
    pub const TYPE0: u8 = 12;
    pub const TYPE1: u8 = 10;
    pub const SIZE: usize = 4;

    pub fn encode(&self) -> RfFrame {
        RfFrame::new(Self::TYPE0, Self::TYPE1, self.dwDalant.to_le_bytes().to_vec())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
        Ok(Self {
            dwDalant: u32::from_le_bytes([p[0], p[1], p[2], p[3]]),
        })
    }
}

/// Native: `struct _exchange_gold_for_dalant_request_clzo` (`[12, 11]` C->S, `4B`) @ `.h:104468-104473`
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _exchange_gold_for_dalant_request_clzo {
    pub dwGold: u32,
}

impl _exchange_gold_for_dalant_request_clzo {
    pub const TYPE0: u8 = 12;
    pub const TYPE1: u8 = 11;
    pub const SIZE: usize = 4;

    pub fn encode(&self) -> RfFrame {
        RfFrame::new(Self::TYPE0, Self::TYPE1, self.dwGold.to_le_bytes().to_vec())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
        Ok(Self {
            dwGold: u32::from_le_bytes([p[0], p[1], p[2], p[3]]),
        })
    }
}

/// Native: `struct _trunk_est_request_clzo` (`[34, 1]` C->S, `31B`) @ `.h:104359-104366`
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _trunk_est_request_clzo {
    pub wszPassword: [u8; 13],
    pub byHintIndex: u8,
    pub wszHintAnswer: [u8; 17],
}

impl Default for _trunk_est_request_clzo {
    fn default() -> Self {
        Self {
            wszPassword: [0; 13],
            byHintIndex: 0,
            wszHintAnswer: [0; 17],
        }
    }
}

impl _trunk_est_request_clzo {
    pub const TYPE0: u8 = 34;
    pub const TYPE1: u8 = 1;
    pub const SIZE: usize = 31;

    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(Self::SIZE);
        b.put_slice(&self.wszPassword);
        b.put_u8(self.byHintIndex);
        b.put_slice(&self.wszHintAnswer);
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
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

/// Native: `struct _trunk_est_result_zocl` (`[34, 2]` S->C, `21B` = `0x15`)
/// Authority: `CPlayer::SendMsg_TrunkEstResult` @ `0x1400A6D20` (`.h:40793-40798`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _trunk_est_result_zocl {
    pub byRetCode: u8,
    pub dwLeftDalant: u32,
    pub szPW: [u8; 16],
}

impl _trunk_est_result_zocl {
    pub const TYPE0: u8 = 34;
    pub const TYPE1: u8 = 2;
    pub const SIZE: usize = 21;

    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(Self::SIZE);
        b.put_u8(self.byRetCode);
        b.put_u32_le(self.dwLeftDalant);
        b.put_slice(&self.szPW);
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
        let mut szPW = [0u8; 16];
        szPW.copy_from_slice(&p[5..21]);
        Ok(Self {
            byRetCode: p[0],
            dwLeftDalant: u32::from_le_bytes([p[1], p[2], p[3], p[4]]),
            szPW,
        })
    }
}

/// Native: `struct _trunk_download_request_clzo` (`[34, 3]` C->S, `13B`) @ `.h:104353-104358`
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _trunk_download_request_clzo {
    pub wszPassword: [u8; 13],
}

impl _trunk_download_request_clzo {
    pub const TYPE0: u8 = 34;
    pub const TYPE1: u8 = 3;
    pub const SIZE: usize = 13;

    pub fn encode(&self) -> RfFrame {
        RfFrame::new(Self::TYPE0, Self::TYPE1, self.wszPassword.to_vec())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
        let mut wszPassword = [0u8; 13];
        wszPassword.copy_from_slice(p);
        Ok(Self { wszPassword })
    }
}

/// Native: `struct _trunk_download_result_zocl::_list` (`24B`) @ `.h:41646-41657`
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
    pub const SIZE: usize = 24;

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

/// Native: `struct _trunk_download_result_zocl` (`[34, 4]` S->C, `21 + 24 * (byExtListNum + byListNum)` B)
/// Authority: `CPlayer::SendMsg_TrunkDownloadResult` @ `0x1400A6850` (`.h:41660-41671`).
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
    pub const TYPE0: u8 = 34;
    pub const TYPE1: u8 = 4;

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
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, 21)?;
        let list_n = usize::from(p[17]).min(100);
        let byPackNum = p[18];
        let ext_n = usize::from(p[19]).min(40);
        let byExtPackNum = p[20];
        check_exact_len(Self::TYPE0, Self::TYPE1, p, 21 + (ext_n + list_n) * 24)?;
        let mut ExtList = Vec::with_capacity(ext_n);
        for i in 0..ext_n {
            let off = 21 + i * 24;
            ExtList.push(_trunk_download_result_zocl_list::from_bytes(&p[off..off + 24]));
        }
        let mut List = Vec::with_capacity(list_n);
        let base = 21 + ext_n * 24;
        for i in 0..list_n {
            let off = base + i * 24;
            List.push(_trunk_download_result_zocl_list::from_bytes(&p[off..off + 24]));
        }
        Ok(Self {
            byRetCode: p[0],
            dDalant: f64::from_le_bytes([p[1], p[2], p[3], p[4], p[5], p[6], p[7], p[8]]),
            dGold: f64::from_le_bytes([p[9], p[10], p[11], p[12], p[13], p[14], p[15], p[16]]),
            byPackNum,
            byExtPackNum,
            ExtList,
            List,
        })
    }
}

/// Native: `struct _trunk_extend_request_clzo` (`[34, 7]` C->S, `1B`) @ `.h:104376-104381`
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _trunk_extend_request_clzo {
    pub byDummy: u8,
}

impl _trunk_extend_request_clzo {
    pub const TYPE0: u8 = 34;
    pub const TYPE1: u8 = 7;
    pub const SIZE: usize = 1;

    pub fn encode(&self) -> RfFrame {
        RfFrame::new(Self::TYPE0, Self::TYPE1, vec![self.byDummy])
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, 1)?;
        Ok(Self { byDummy: p[0] })
    }
}

/// Native: `struct _Exttrunk_extend_result_zocl` (`[34, 8]` S->C, `3B`) @ `.h:107802-107809`
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _Exttrunk_extend_result_zocl {
    pub byRetCode: u8,
    pub byPackNum: u8,
    pub byExtendNum: u8,
}

impl _Exttrunk_extend_result_zocl {
    pub const TYPE0: u8 = 34;
    pub const TYPE1: u8 = 8;
    pub const SIZE: usize = 3;

    pub fn encode(&self) -> RfFrame {
        RfFrame::new(
            Self::TYPE0,
            Self::TYPE1,
            vec![self.byRetCode, self.byPackNum, self.byExtendNum],
        )
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
        Ok(Self {
            byRetCode: p[0],
            byPackNum: p[1],
            byExtendNum: p[2],
        })
    }
}

/// Native: `struct _trunk_io_move_request_clzo` (`[34, 14]` C->S, `5B`) @ `.h:104383-104389`
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _trunk_io_move_request_clzo {
    pub byStartStorageIndex: u8,
    pub byTarStorageIndex: u8,
    pub wItemSerial: u16,
    pub byClientSlotIndex: u8,
}

impl _trunk_io_move_request_clzo {
    pub const TYPE0: u8 = 34;
    pub const TYPE1: u8 = 14;
    pub const SIZE: usize = 5;

    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(Self::SIZE);
        b.put_u8(self.byStartStorageIndex);
        b.put_u8(self.byTarStorageIndex);
        b.put_u16_le(self.wItemSerial);
        b.put_u8(self.byClientSlotIndex);
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
        Ok(Self {
            byStartStorageIndex: p[0],
            byTarStorageIndex: p[1],
            wItemSerial: u16::from_le_bytes([p[2], p[3]]),
            byClientSlotIndex: p[4],
        })
    }
}

/// Native: `struct _trunk_io_swap_request_clzo` (`[34, 15]` C->S, `6B`) @ `.h:104391-104399`
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _trunk_io_swap_request_clzo {
    pub byStartStorageIndex: u8,
    pub byTarStorageIndex: u8,
    pub wStartItemSerial: u16,
    pub wTarItemSerial: u16,
}

impl _trunk_io_swap_request_clzo {
    pub const TYPE0: u8 = 34;
    pub const TYPE1: u8 = 15;
    pub const SIZE: usize = 6;

    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(Self::SIZE);
        b.put_u8(self.byStartStorageIndex);
        b.put_u8(self.byTarStorageIndex);
        b.put_u16_le(self.wStartItemSerial);
        b.put_u16_le(self.wTarItemSerial);
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
        Ok(Self {
            byStartStorageIndex: p[0],
            byTarStorageIndex: p[1],
            wStartItemSerial: u16::from_le_bytes([p[2], p[3]]),
            wTarItemSerial: u16::from_le_bytes([p[4], p[5]]),
        })
    }
}

/// Native: `struct _trunk_io_merge_request_clzo` (`[34, 16]` C->S, `8B`) @ `.h:104400-104409`
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _trunk_io_merge_request_clzo {
    pub byStartStorageIndex: u8,
    pub byTarStorageIndex: u8,
    pub wStartItemSerial: u16,
    pub wTarItemSerial: u16,
    pub wMoveAmount: u16,
}

impl _trunk_io_merge_request_clzo {
    pub const TYPE0: u8 = 34;
    pub const TYPE1: u8 = 16;
    pub const SIZE: usize = 8;

    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(Self::SIZE);
        b.put_u8(self.byStartStorageIndex);
        b.put_u8(self.byTarStorageIndex);
        b.put_u16_le(self.wStartItemSerial);
        b.put_u16_le(self.wTarItemSerial);
        b.put_u16_le(self.wMoveAmount);
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
        Ok(Self {
            byStartStorageIndex: p[0],
            byTarStorageIndex: p[1],
            wStartItemSerial: u16::from_le_bytes([p[2], p[3]]),
            wTarItemSerial: u16::from_le_bytes([p[4], p[5]]),
            wMoveAmount: u16::from_le_bytes([p[6], p[7]]),
        })
    }
}

/// Native: `struct _trunk_io_result_zocl` (`[34, 17]` S->C, `10B` = `0x0A`)
/// Authority: `CPlayer::SendMsg_TrunkIoResult` @ `0x1400A7200` (`.h:107831-107837`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _trunk_io_result_zocl {
    pub byCase: u8,
    pub byRetCode: u8,
    pub dwLeftDalant: u32,
    pub dwConsumDanlant: u32,
}

impl _trunk_io_result_zocl {
    pub const TYPE0: u8 = 34;
    pub const TYPE1: u8 = 17;
    pub const SIZE: usize = 10;

    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(Self::SIZE);
        b.put_u8(self.byCase);
        b.put_u8(self.byRetCode);
        b.put_u32_le(self.dwLeftDalant);
        b.put_u32_le(self.dwConsumDanlant);
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
        Ok(Self {
            byCase: p[0],
            byRetCode: p[1],
            dwLeftDalant: u32::from_le_bytes([p[2], p[3], p[4], p[5]]),
            dwConsumDanlant: u32::from_le_bytes([p[6], p[7], p[8], p[9]]),
        })
    }
}

/// Native: `struct _trunk_io_money_request_clzo` (`[34, 18]` C->S, `9B`) @ `.h:104437-104442`
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _trunk_io_money_request_clzo {
    pub byCase: u8,
    pub dwDalant: u32,
    pub dwGold: u32,
}

impl _trunk_io_money_request_clzo {
    pub const TYPE0: u8 = 34;
    pub const TYPE1: u8 = 18;
    pub const SIZE: usize = 9;

    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(Self::SIZE);
        b.put_u8(self.byCase);
        b.put_u32_le(self.dwDalant);
        b.put_u32_le(self.dwGold);
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
        Ok(Self {
            byCase: p[0],
            dwDalant: u32::from_le_bytes([p[1], p[2], p[3], p[4]]),
            dwGold: u32::from_le_bytes([p[5], p[6], p[7], p[8]]),
        })
    }
}

/// Native: `struct _trunk_io_money_result_zocl` (`[34, 19]` S->C, `29B` = `0x1D`)
/// Authority: `CPlayer::SendMsg_TrunkIoMoneyResult` @ `0x1400A72C0` (`.h:107840-107848`).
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
    pub const TYPE0: u8 = 34;
    pub const TYPE1: u8 = 19;
    pub const SIZE: usize = 29;

    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(Self::SIZE);
        b.put_u8(self.byRetCode);
        b.put_f64_le(self.dTrunkDalant);
        b.put_f64_le(self.dTrunkGold);
        b.put_u32_le(self.dwCharDalant);
        b.put_u32_le(self.dwCharGold);
        b.put_u32_le(self.dwFeeDalant);
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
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

/// Native: `struct _request_csi_buy_clzo::__item` (`44B`) @ `.h:35386-35396`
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

impl _request_csi_buy_clzo_item {
    pub const SIZE: usize = 44;

    pub fn write_into(&self, dst: &mut BytesMut) {
        dst.put_i32_le(self.nPrice);
        dst.put_u8(self.byDiscount);
        dst.put_u8(self.byTblCode);
        dst.put_u16_le(self.wItemIdx);
        dst.put_u16_le(self.wStoreIdx);
        dst.put_u8(self.byOverlapNum);
        for &ev in &self.nEvent {
            dst.put_i32_le(ev);
        }
        dst.put_u8(self.byEventType);
    }

    pub fn from_bytes(b: &[u8]) -> Self {
        let mut nEvent = [0i32; 8];
        for (i, slot) in nEvent.iter_mut().enumerate() {
            let off = 11 + i * 4;
            *slot = i32::from_le_bytes([b[off], b[off + 1], b[off + 2], b[off + 3]]);
        }
        Self {
            nPrice: i32::from_le_bytes([b[0], b[1], b[2], b[3]]),
            byDiscount: b[4],
            byTblCode: b[5],
            wItemIdx: u16::from_le_bytes([b[6], b[7]]),
            wStoreIdx: u16::from_le_bytes([b[8], b[9]]),
            byOverlapNum: b[10],
            nEvent,
            byEventType: b[43],
        }
    }
}

/// Native: `struct _request_csi_buy_clzo` (`[57, 3]` C->S, `15 + 44 * nNum` B) @ `.h:35399-35406`
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _request_csi_buy_clzo {
    pub bySetKind: u8,
    pub byCouponNum: u8,
    pub CouponItem: [_STORAGE_POS_INDIV; 3],
    pub item: Vec<_request_csi_buy_clzo_item>,
}

impl _request_csi_buy_clzo {
    pub const TYPE0: u8 = 57;
    pub const TYPE1: u8 = 3;

    pub fn encode(&self) -> RfFrame {
        let n = self.item.len().min(20);
        let mut b = BytesMut::with_capacity(15 + n * 44);
        b.put_u8(n as u8);
        b.put_u8(self.bySetKind);
        b.put_u8(self.byCouponNum);
        for c in &self.CouponItem {
            c.write_into(&mut b);
        }
        for it in self.item.iter().take(n) {
            it.write_into(&mut b);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, 15)?;
        let n = usize::from(p[0]).min(20);
        check_min_len(Self::TYPE0, Self::TYPE1, p, 15 + n * 44)?;
        let CouponItem = [
            _STORAGE_POS_INDIV::from_bytes(&p[3..7]),
            _STORAGE_POS_INDIV::from_bytes(&p[7..11]),
            _STORAGE_POS_INDIV::from_bytes(&p[11..15]),
        ];
        let mut item = Vec::with_capacity(n);
        for i in 0..n {
            let off = 15 + i * 44;
            item.push(_request_csi_buy_clzo_item::from_bytes(&p[off..off + 44]));
        }
        Ok(Self {
            bySetKind: p[1],
            byCouponNum: p[2],
            CouponItem,
            item,
        })
    }
}

/// Native: `struct _result_csi_buy_zocl::__item` (`20B`) @ `.h:35409-35418`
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

impl _result_csi_buy_zocl_item {
    pub const SIZE: usize = 20;

    pub fn write_into(&self, dst: &mut BytesMut) {
        dst.put_u8(self.byTblCode);
        dst.put_u16_le(self.wItemIdx);
        dst.put_u32_le(self.dwDur);
        dst.put_u32_le(self.dwUp);
        dst.put_u32_le(self.dwItemSerial);
        dst.put_u8(self.byCsMethod);
        dst.put_u32_le(self.dwT);
    }

    pub fn from_bytes(b: &[u8]) -> Self {
        Self {
            byTblCode: b[0],
            wItemIdx: u16::from_le_bytes([b[1], b[2]]),
            dwDur: u32::from_le_bytes([b[3], b[4], b[5], b[6]]),
            dwUp: u32::from_le_bytes([b[7], b[8], b[9], b[10]]),
            dwItemSerial: u32::from_le_bytes([b[11], b[12], b[13], b[14]]),
            byCsMethod: b[15],
            dwT: u32::from_le_bytes([b[16], b[17], b[18], b[19]]),
        }
    }
}

/// Native: `struct _result_csi_buy_zocl` (`[57, 4]` S->C, `6 + 20 * nNum` B) @ `.h:35421-35427`
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _result_csi_buy_zocl {
    pub nCashAmount: i32,
    pub bAdjustDiscount: bool,
    pub item: Vec<_result_csi_buy_zocl_item>,
}

impl _result_csi_buy_zocl {
    pub const TYPE0: u8 = 57;
    pub const TYPE1: u8 = 4;

    pub fn encode(&self) -> RfFrame {
        let n = self.item.len().min(40);
        let mut b = BytesMut::with_capacity(6 + n * 20);
        b.put_i32_le(self.nCashAmount);
        b.put_u8(n as u8);
        b.put_u8(u8::from(self.bAdjustDiscount));
        for it in self.item.iter().take(n) {
            it.write_into(&mut b);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, 6)?;
        let n = usize::from(p[4]).min(40);
        check_exact_len(Self::TYPE0, Self::TYPE1, p, 6 + n * 20)?;
        let mut item = Vec::with_capacity(n);
        for i in 0..n {
            let off = 6 + i * 20;
            item.push(_result_csi_buy_zocl_item::from_bytes(&p[off..off + 20]));
        }
        Ok(Self {
            nCashAmount: i32::from_le_bytes([p[0], p[1], p[2], p[3]]),
            bAdjustDiscount: p[5] != 0,
            item,
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn itembox_create_and_take_new_roundtrip_exact_sizes() {
        let create = _itembox_create_zocl {
            byItemTableCode: 6,
            wItemRecIndex: 123,
            byAmount: 1,
            wBoxIndex: 42,
            dwOwerSerial: 9001,
            idDumber: _CHRID {
                byID: 0,
                wIndex: 3,
                dwSerial: 9001,
            },
            byState: 0,
            zPos: [120, 45, -310],
            byThrowerRace: 1,
        };
        let f = create.encode();
        assert_eq!(f.payload.len(), 25);
        assert_eq!(_itembox_create_zocl::decode(&f.payload).ok(), Some(create));

        let take_ok = _itembox_take_new_result_zocl {
            sErrorCode: 0,
            byItemTableCode: 6,
            wItemIndex: 123,
            dwCurDurPoint: 5000,
            dwUptInfo: 0x7FFF_FFFF,
            wItemSerial: 17,
            byCsMethod: 0,
            dwT: 0,
        };
        let tf = take_ok.encode();
        assert_eq!(tf.payload.len(), 23);
        assert_eq!(
            _itembox_take_new_result_zocl::decode(&tf.payload).ok(),
            Some(take_ok)
        );
    }

    #[test]
    fn store_trunk_upgrade_and_cashshop_wire_roundtrips() {
        let upg = _upgrade_item_request_clzo {
            m_posUpgItem: _STORAGE_POS_INDIV {
                byStorageCode: 0,
                wItemSerial: 10,
                byNum: 1,
            },
            m_posTalik: _STORAGE_POS_INDIV {
                byStorageCode: 0,
                wItemSerial: 11,
                byNum: 1,
            },
            m_posToolItem: _STORAGE_POS_INDIV {
                byStorageCode: 0,
                wItemSerial: 12,
                byNum: 1,
            },
            byJewelNum: 2,
            m_posUpgJewel: [
                _STORAGE_POS_INDIV {
                    byStorageCode: 0,
                    wItemSerial: 13,
                    byNum: 1,
                },
                _STORAGE_POS_INDIV {
                    byStorageCode: 0,
                    wItemSerial: 14,
                    byNum: 1,
                },
                _STORAGE_POS_INDIV::default(),
                _STORAGE_POS_INDIV::default(),
            ],
        };
        let uf = upg.encode();
        assert_eq!(uf.payload.len(), 29);
        assert_eq!(_upgrade_item_request_clzo::decode(&uf.payload).ok(), Some(upg));

        let buy_ok = _buy_store_success_zocl {
            dwLeftDalant: 950_000,
            dwLeftGold: 120,
            dwConsumDanlant: 50_000,
            dwConsumGold: 0,
            dwLeftPoint: 0,
            dwConsumPoint: 0,
            dwLeftActPoint: [0; 3],
            dwConsumActPoint: [0; 3],
            byDiscountRate: 0,
            OfferList: vec![_buy_store_success_zocl_list {
                wSerial: 88,
                byCsMethod: 0,
                dwT: 0,
            }],
        };
        let bf = buy_ok.encode();
        assert_eq!(bf.payload.len(), 57);
        assert_eq!(_buy_store_success_zocl::decode(&bf.payload).ok(), Some(buy_ok));

        let trunk_dl = _trunk_download_result_zocl {
            byRetCode: 0,
            dDalant: 250_000.0,
            dGold: 500.0,
            byPackNum: 1,
            byExtPackNum: 0,
            ExtList: vec![],
            List: vec![_trunk_download_result_zocl_list {
                wSerial: 5,
                byTableCode: 18,
                wItemIndex: 1,
                dwDurPoint: 20,
                byClientIndex: 0,
                dwUptInfo: 0x0FFF_FFFF,
                byRace: 0,
                byCsMethod: 0,
                dwT: 0,
            }],
        };
        let trf = trunk_dl.encode();
        assert_eq!(trf.payload.len(), 45);
        assert_eq!(
            _trunk_download_result_zocl::decode(&trf.payload).ok(),
            Some(trunk_dl)
        );

        let csi_res = _result_csi_buy_zocl {
            nCashAmount: 4250,
            bAdjustDiscount: true,
            item: vec![_result_csi_buy_zocl_item {
                byTblCode: 13,
                wItemIdx: 7,
                dwDur: 99,
                dwUp: 0x0FFF_FFFF,
                dwItemSerial: 301,
                byCsMethod: 0,
                dwT: 0,
            }],
        };
        let cf = csi_res.encode();
        assert_eq!(cf.payload.len(), 26);
        assert_eq!(_result_csi_buy_zocl::decode(&cf.payload).ok(), Some(csi_res));
    }
}
