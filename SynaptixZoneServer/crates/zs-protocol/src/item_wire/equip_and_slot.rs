//! Equipment, Embellish, Potions, Upgrade/Downgrade, Bags & Stack/Slot wire codecs
//! (`[3, 34]`, `[7, 5..23]`, `[13, 6..16]`, `[17, 15]`, `[20, 3]`).

#![allow(non_snake_case, non_camel_case_types)]

use bytes::{BufMut, BytesMut};

use crate::frame::RfFrame;
use crate::item_wire::{_CHRID, _STORAGE_POS_INDIV};
use crate::{check_exact_len, check_min_len, ProtocolError};

macro_rules! impl_single_pos_req {
    ($name:ident, $t0:expr, $t1:expr) => {
        #[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
        pub struct $name {
            pub Item: _STORAGE_POS_INDIV,
        }
        impl $name {
            pub const TYPE0: u8 = $t0;
            pub const TYPE1: u8 = $t1;
            pub const SIZE: usize = 4;
            pub fn encode(&self) -> RfFrame {
                let mut b = BytesMut::with_capacity(4);
                self.Item.write_into(&mut b);
                RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
            }
            pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
                check_exact_len(Self::TYPE0, Self::TYPE1, p, 4)?;
                Ok(Self {
                    Item: _STORAGE_POS_INDIV::from_bytes(p),
                })
            }
        }
    };
}

macro_rules! impl_u8_res {
    ($name:ident, $field:ident, $t0:expr, $t1:expr) => {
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
                check_exact_len(Self::TYPE0, Self::TYPE1, p, 1)?;
                Ok(Self { $field: p[0] })
            }
        }
    };
}

impl_single_pos_req!(_throw_storage_request_clzo, 7, 5);
impl_u8_res!(_throw_storage_result_zocl, byErrCode, 7, 6);
impl_single_pos_req!(_equip_part_request_clzo, 7, 9);
impl_u8_res!(_equip_part_result_zocl, byErrCode, 7, 10);
impl_u8_res!(_embellish_result_zocl, byErrCode, 7, 12);
impl_single_pos_req!(_off_part_request_clzo, 7, 13);
impl_u8_res!(_off_part_result_zocl, byErrCode, 7, 14);
impl_u8_res!(_upgrade_item_result_zocl, byErrCode, 7, 18);
impl_u8_res!(_downgrade_item_result_zocl, byErrCode, 7, 20);
impl_u8_res!(_add_bag_result_zocl, byErrCode, 7, 22);
impl_u8_res!(_trunk_create_cost_is_free_result_zocl, byRet, 34, 25);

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
        let mut b = BytesMut::with_capacity(11);
        self.idDst.write_into(&mut b);
        self.Item.write_into(&mut b);
        RfFrame::new(7, 7, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(7, 7, p, 11)?;
        Ok(Self {
            idDst: _CHRID::from_bytes(&p[0..7]),
            Item: _STORAGE_POS_INDIV::from_bytes(&p[7..11]),
        })
    }
}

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
        let mut b = BytesMut::with_capacity(10);
        b.put_u8(self.byErrCode);
        b.put_u16_le(self.wPotionSerial);
        b.put_u16_le(self.wHP);
        b.put_u16_le(self.wFP);
        b.put_u16_le(self.wSP);
        b.put_u8(self.byLeftNum);
        RfFrame::new(7, 8, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(7, 8, p, 10)?;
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

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _embellish_request_clzo {
    pub Item: _STORAGE_POS_INDIV,
    pub wChangeSerial: u16,
}

impl _embellish_request_clzo {
    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(6);
        self.Item.write_into(&mut b);
        b.put_u16_le(self.wChangeSerial);
        RfFrame::new(7, 11, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(7, 11, p, 6)?;
        Ok(Self {
            Item: _STORAGE_POS_INDIV::from_bytes(&p[0..4]),
            wChangeSerial: u16::from_le_bytes([p[4], p[5]]),
        })
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _upgrade_item_request_clzo {
    pub m_posUpgItem: _STORAGE_POS_INDIV,
    pub m_posTalik: _STORAGE_POS_INDIV,
    pub m_posToolItem: _STORAGE_POS_INDIV,
    pub byJewelNum: u8,
    pub m_posUpgJewel: [_STORAGE_POS_INDIV; 4],
}

impl _upgrade_item_request_clzo {
    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(29);
        self.m_posUpgItem.write_into(&mut b);
        self.m_posTalik.write_into(&mut b);
        self.m_posToolItem.write_into(&mut b);
        b.put_u8(self.byJewelNum);
        for j in &self.m_posUpgJewel {
            j.write_into(&mut b);
        }
        RfFrame::new(7, 17, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(7, 17, p, 13)?;
        let byJewelNum = p[12].min(4);
        check_min_len(7, 17, p, 13 + usize::from(byJewelNum) * 4)?;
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

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _downgrade_item_request_clzo {
    pub m_posUpgItem: _STORAGE_POS_INDIV,
    pub m_posTalik: _STORAGE_POS_INDIV,
    pub m_posToolItem: _STORAGE_POS_INDIV,
}

impl _downgrade_item_request_clzo {
    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(12);
        self.m_posUpgItem.write_into(&mut b);
        self.m_posTalik.write_into(&mut b);
        self.m_posToolItem.write_into(&mut b);
        RfFrame::new(7, 19, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(7, 19, p, 12)?;
        Ok(Self {
            m_posUpgItem: _STORAGE_POS_INDIV::from_bytes(&p[0..4]),
            m_posTalik: _STORAGE_POS_INDIV::from_bytes(&p[4..8]),
            m_posToolItem: _STORAGE_POS_INDIV::from_bytes(&p[8..12]),
        })
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _add_bag_request_clzo {
    pub wBagItemSerial: u16,
}

impl _add_bag_request_clzo {
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(7, 21, self.wBagItemSerial.to_le_bytes().to_vec())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(7, 21, p, 2)?;
        Ok(Self {
            wBagItemSerial: u16::from_le_bytes([p[0], p[1]]),
        })
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _delete_storage_inform_zocl {
    pub byStorageCode: u8,
    pub wSerial: u16,
}

impl _delete_storage_inform_zocl {
    pub const SIZE: usize = 3;

    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(3);
        b.put_u8(self.byStorageCode);
        b.put_u16_le(self.wSerial);
        RfFrame::new(7, 23, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(7, 23, p, 3)?;
        Ok(Self {
            byStorageCode: p[0],
            wSerial: u16::from_le_bytes([p[1], p[2]]),
        })
    }
}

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
    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(14);
        b.put_u8(self.byStorageCode);
        b.put_u8(self.byTableCode);
        b.put_u16_le(self.wItemIndex);
        b.put_u32_le(self.dwDurPoint);
        b.put_u16_le(self.wSerial);
        b.put_u32_le(self.dwLv);
        RfFrame::new(17, 15, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(17, 15, p, 14)?;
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

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _adjust_amount_inform_zocl {
    pub byStorageCode: u8,
    pub wSerial: u16,
    pub dwNewDur: u32,
}

impl _adjust_amount_inform_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(7);
        b.put_u8(self.byStorageCode);
        b.put_u16_le(self.wSerial);
        b.put_u32_le(self.dwNewDur);
        RfFrame::new(20, 3, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(20, 3, p, 7)?;
        Ok(Self {
            byStorageCode: p[0],
            wSerial: u16::from_le_bytes([p[1], p[2]]),
            dwNewDur: u32::from_le_bytes([p[3], p[4], p[5], p[6]]),
        })
    }
}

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
    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(12);
        b.put_u16_le(self.wIndex);
        b.put_u32_le(self.dwSerial);
        b.put_u16_le(self.wEquipVer);
        b.put_u8(self.byPartIndex);
        b.put_i16_le(self.wPartIndex);
        b.put_u8(self.byLv);
        RfFrame::new(3, 34, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(3, 34, p, 12)?;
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

/// Native: `struct _make_item_request_clzo` (`[7, 15]` C->S, `9 + 4*N` B).
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _make_item_request_clzo {
    pub ipMakeTool: _STORAGE_POS_INDIV,
    pub wManualIndex: u16,
    pub byMaterialNum: u8,
    pub ipMaterials: Vec<_STORAGE_POS_INDIV>,
}

impl _make_item_request_clzo {
    pub const TYPE0: u8 = 7;
    pub const TYPE1: u8 = 15;

    pub fn encode(&self) -> RfFrame {
        let n = self.ipMaterials.len().min(5);
        let mut b = BytesMut::with_capacity(7 + n * 4);
        self.ipMakeTool.write_into(&mut b);
        b.put_u16_le(self.wManualIndex);
        b.put_u8(n as u8);
        for m in self.ipMaterials.iter().take(n) {
            m.write_into(&mut b);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, 7)?;
        let n = usize::from(p[6]).min(5);
        check_min_len(Self::TYPE0, Self::TYPE1, p, 7 + n * 4)?;
        let mut ipMaterials = Vec::with_capacity(n);
        for i in 0..n {
            let off = 7 + i * 4;
            ipMaterials.push(_STORAGE_POS_INDIV::from_bytes(&p[off..off + 4]));
        }
        Ok(Self {
            ipMakeTool: _STORAGE_POS_INDIV::from_bytes(&p[0..4]),
            wManualIndex: u16::from_le_bytes([p[4], p[5]]),
            byMaterialNum: n as u8,
            ipMaterials,
        })
    }
}

impl_u8_res!(_make_item_result_zocl, byErrCode, 7, 16);

/// Native: `struct _combine_item_request_clzo` (`[7, 28]` C->S, `1 + 4*N` B).
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _combine_item_request_clzo {
    pub byMaterialNum: u8,
    pub ipMaterials: Vec<_STORAGE_POS_INDIV>,
}

impl _combine_item_request_clzo {
    pub const TYPE0: u8 = 7;
    pub const TYPE1: u8 = 28;

    pub fn encode(&self) -> RfFrame {
        let n = self.ipMaterials.len().min(5);
        let mut b = BytesMut::with_capacity(1 + n * 4);
        b.put_u8(n as u8);
        for m in self.ipMaterials.iter().take(n) {
            m.write_into(&mut b);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, 1)?;
        let n = usize::from(p[0]).min(5);
        check_min_len(Self::TYPE0, Self::TYPE1, p, 1 + n * 4)?;
        let mut ipMaterials = Vec::with_capacity(n);
        for i in 0..n {
            let off = 1 + i * 4;
            ipMaterials.push(_STORAGE_POS_INDIV::from_bytes(&p[off..off + 4]));
        }
        Ok(Self {
            byMaterialNum: n as u8,
            ipMaterials,
        })
    }
}

/// Native: `struct _combine_item_result_zocl` (`[7, 29]` S->C, `5B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _combine_item_result_zocl {
    pub byErrCode: u8,
    pub byDlgType: u8,
    pub dwDalant: u32,
}

impl _combine_item_result_zocl {
    pub const TYPE0: u8 = 7;
    pub const TYPE1: u8 = 29;

    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(6);
        b.put_u8(self.byErrCode);
        b.put_u8(self.byDlgType);
        b.put_u32_le(self.dwDalant);
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, 6)?;
        Ok(Self {
            byErrCode: p[0],
            byDlgType: p[1],
            dwDalant: u32::from_le_bytes([p[2], p[3], p[4], p[5]]),
        })
    }
}

/// Native: `struct _combine_ex_item_request_clzo` (`[7, 32]` C->S, `1 + 4*N` B).
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _combine_ex_item_request_clzo {
    pub byMaterialNum: u8,
    pub ipMaterials: Vec<_STORAGE_POS_INDIV>,
}

impl _combine_ex_item_request_clzo {
    pub const TYPE0: u8 = 7;
    pub const TYPE1: u8 = 32;

    pub fn encode(&self) -> RfFrame {
        let n = self.ipMaterials.len().min(5);
        let mut b = BytesMut::with_capacity(1 + n * 4);
        b.put_u8(n as u8);
        for m in self.ipMaterials.iter().take(n) {
            m.write_into(&mut b);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, 1)?;
        let n = usize::from(p[0]).min(5);
        check_min_len(Self::TYPE0, Self::TYPE1, p, 1 + n * 4)?;
        let mut ipMaterials = Vec::with_capacity(n);
        for i in 0..n {
            let off = 1 + i * 4;
            ipMaterials.push(_STORAGE_POS_INDIV::from_bytes(&p[off..off + 4]));
        }
        Ok(Self {
            byMaterialNum: n as u8,
            ipMaterials,
        })
    }
}

impl_u8_res!(_combine_ex_item_result_zocl, byErrCode, 7, 33);

/// Native: `struct _combine_ex_item_accept_request_clzo` (`[7, 35]` C->S, `2B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _combine_ex_item_accept_request_clzo {
    pub bySelectIndex: u8,
    pub byAccept: u8,
}

impl _combine_ex_item_accept_request_clzo {
    pub const TYPE0: u8 = 7;
    pub const TYPE1: u8 = 35;

    pub fn encode(&self) -> RfFrame {
        RfFrame::new(Self::TYPE0, Self::TYPE1, vec![self.bySelectIndex, self.byAccept])
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, 2)?;
        Ok(Self {
            bySelectIndex: p[0],
            byAccept: p[1],
        })
    }
}

impl_u8_res!(_combine_ex_item_accept_result_zocl, byErrCode, 7, 36);
