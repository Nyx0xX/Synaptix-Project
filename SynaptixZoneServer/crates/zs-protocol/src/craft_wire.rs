//! Crafting packets of major 7: make item, simple combination, Hero NPC combination, box opening,
//! the item fanfare and the durability notice. All layouts are the packed structs of the AoP 4.15
//! server; the line numbers point into its header (`.h`) and source (`.c`).

#![allow(non_snake_case, non_camel_case_types)]

use crate::economy_social_wire::{read_u16_le, read_u32_le, read_u8, write_cstr};
use crate::frame::RfFrame;
use crate::item_wire::_STORAGE_POS_INDIV;
use crate::{ProtocolError, Result};

/// Most material entries of a make or combine request.
pub const MAX_CRAFT_MATERIALS: usize = 100;
/// Most entries of a Hero NPC result.
pub const MAX_COMBINE_RESULTS: usize = 24;
const NAME_LEN: usize = 17;

fn frame(minor: u8, body: Vec<u8>) -> RfFrame {
    RfFrame::new(7, minor, body)
}

macro_rules! put {
    ($out:ident, $($value:expr),+ $(,)?) => {
        $($out.extend_from_slice(&$value.to_le_bytes());)+
    };
}

fn need(minor: u8, p: &[u8], len: usize) -> Result<()> {
    if p.len() < len {
        return Err(ProtocolError::TruncatedPayload {
            type0: 7,
            type1: minor,
            expected: len,
            actual: p.len(),
        });
    }
    Ok(())
}

fn positions(minor: u8, p: &[u8], count: u8, at: usize) -> Result<Vec<_STORAGE_POS_INDIV>> {
    let count = usize::from(count);
    if count > MAX_CRAFT_MATERIALS {
        need(minor, p, usize::MAX)?;
    }
    need(minor, p, at + count * 4)?;
    Ok(p[at..at + count * 4].chunks_exact(4).map(_STORAGE_POS_INDIV::from_bytes).collect())
}

fn put_positions(out: &mut Vec<u8>, list: &[_STORAGE_POS_INDIV]) {
    for pos in list {
        out.push(pos.byStorageCode);
        put!(out, pos.wItemSerial);
        out.push(pos.byNum);
    }
}

/// C→S `[7, 15]` (`.h:36068`): tool, recipe row and up to 100 materials.
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _make_item_request_clzo {
    pub ipMakeTool: _STORAGE_POS_INDIV,
    pub wManualIndex: u16,
    pub ipMaterials: Vec<_STORAGE_POS_INDIV>,
}

impl _make_item_request_clzo {
    pub fn encode(&self) -> RfFrame {
        let mut b = Vec::new();
        put_positions(&mut b, &[self.ipMakeTool]);
        put!(b, self.wManualIndex);
        b.push(self.ipMaterials.len() as u8);
        put_positions(&mut b, &self.ipMaterials);
        frame(15, b)
    }

    pub fn decode(p: &[u8]) -> Result<Self> {
        need(15, p, 7)?;
        Ok(Self {
            ipMakeTool: _STORAGE_POS_INDIV::from_bytes(&p[..4]),
            wManualIndex: read_u16_le(p, 4)?,
            ipMaterials: positions(15, p, p[6], 7)?,
        })
    }
}

/// S→C `[7, 16]` (1 B).
pub fn make_item_result(byErrCode: u8) -> RfFrame {
    frame(16, vec![byErrCode])
}

/// C→S `[7, 28]` (`.h:32562`): recipe row, stack to add to (`0xFFFF` = none), materials.
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _combine_item_request_clzo {
    pub wManualIndex: u16,
    pub wOverlapItemSerial: u16,
    pub ipMaterials: Vec<_STORAGE_POS_INDIV>,
}

impl _combine_item_request_clzo {
    pub fn encode(&self) -> RfFrame {
        let mut b = Vec::new();
        put!(b, self.wManualIndex, self.wOverlapItemSerial);
        b.push(self.ipMaterials.len() as u8);
        put_positions(&mut b, &self.ipMaterials);
        frame(28, b)
    }

    pub fn decode(p: &[u8]) -> Result<Self> {
        need(28, p, 5)?;
        Ok(Self {
            wManualIndex: read_u16_le(p, 0)?,
            wOverlapItemSerial: read_u16_le(p, 2)?,
            ipMaterials: positions(28, p, p[4], 5)?,
        })
    }
}

/// The new item of a combination or a box. `byCsMethod` and `dwT` are only sent in the packets
/// for time-limited items.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct CraftedItem {
    pub byTableCode: u8,
    pub wItemIndex: u16,
    pub dwDur: u32,
    pub wSerial: u16,
    pub dwLv: u32,
    pub byCsMethod: u8,
    pub dwT: u32,
}

impl CraftedItem {
    /// `_combine_item_result_zocl::__item`, 13 B.
    fn put(&self, out: &mut Vec<u8>) {
        out.push(self.byTableCode);
        put!(out, self.wItemIndex, self.dwDur, self.wSerial, self.dwLv);
    }

    /// `_combine_lend_item_result_zocl::_lend_item`, 20 B. The serial is a u32 here.
    fn put_lend(&self, out: &mut Vec<u8>) {
        out.push(self.byTableCode);
        put!(out, self.wItemIndex, self.dwDur, self.dwLv, u32::from(self.wSerial));
        out.push(self.byCsMethod);
        put!(out, self.dwT);
    }
}

/// S→C `[7, 29]` (`.h:40128`, 22 B).
pub fn combine_item_result(err: u8, fee: u32, left_dalant: u32, item: &CraftedItem) -> RfFrame {
    let mut b = vec![err];
    put!(b, fee, left_dalant);
    item.put(&mut b);
    frame(29, b)
}

/// S→C `[7, 61]` (`.h:38551`, 29 B): the same for a time-limited item.
pub fn combine_lend_item_result(err: u8, fee: u32, left_dalant: u32, item: &CraftedItem) -> RfFrame {
    let mut b = vec![err];
    put!(b, fee, left_dalant);
    item.put_lend(&mut b);
    frame(61, b)
}

/// C→S `[7, 30]` (`.h:104958`, 4 B): open a box.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _exchange_item_request_clzo {
    pub wManualIndex: u16,
    pub wItemSerial: u16,
}

impl _exchange_item_request_clzo {
    pub fn encode(&self) -> RfFrame {
        let mut b = Vec::new();
        put!(b, self.wManualIndex, self.wItemSerial);
        frame(30, b)
    }

    pub fn decode(p: &[u8]) -> Result<Self> {
        need(30, p, 4)?;
        Ok(Self { wManualIndex: read_u16_le(p, 0)?, wItemSerial: read_u16_le(p, 2)? })
    }
}

/// S→C `[7, 31]` (`.h:106707`, 14 B).
pub fn exchange_item_result(err: u8, item: &CraftedItem) -> RfFrame {
    let mut b = vec![err];
    item.put(&mut b);
    frame(31, b)
}

/// S→C `[7, 62]` (`.h:34909`, 21 B): the same for a time-limited item.
pub fn exchange_lend_item_result(err: u8, item: &CraftedItem) -> RfFrame {
    let mut b = vec![err];
    item.put_lend(&mut b);
    frame(62, b)
}

/// C→S `[7, 32]` (`.h:37955`, 37 B): Hero NPC combination. The slot list always has 5 entries.
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _combine_ex_item_request_clzo {
    pub wManualIndex: u32,
    pub byCombineSlotNum: u8,
    pub iCombineSlot: [_STORAGE_POS_INDIV; 5],
    pub bUseNpcLink: i32,
    /// Must grow with every request; older ones are dropped (`.c:194752`).
    pub clientTimeSerial: i64,
}

impl _combine_ex_item_request_clzo {
    pub const SIZE: usize = 37;

    pub fn encode(&self) -> RfFrame {
        let mut b = Vec::with_capacity(Self::SIZE);
        put!(b, self.wManualIndex);
        b.push(self.byCombineSlotNum);
        put_positions(&mut b, &self.iCombineSlot);
        put!(b, self.bUseNpcLink, self.clientTimeSerial);
        frame(32, b)
    }

    pub fn decode(p: &[u8]) -> Result<Self> {
        need(32, p, Self::SIZE)?;
        let mut serial = [0u8; 8];
        serial.copy_from_slice(&p[29..37]);
        Ok(Self {
            wManualIndex: read_u32_le(p, 0)?,
            byCombineSlotNum: p[4],
            iCombineSlot: std::array::from_fn(|i| {
                _STORAGE_POS_INDIV::from_bytes(&p[5 + i * 4..9 + i * 4])
            }),
            bUseNpcLink: read_u32_le(p, 25)? as i32,
            clientTimeSerial: i64::from_le_bytes(serial),
        })
    }
}

/// One offered or lost item of a Hero NPC result (12 B, `_COMBINEKEY` first).
#[derive(Debug, Clone, Copy, PartialEq, Eq, serde::Serialize, serde::Deserialize)]
pub struct CombineExItem {
    pub byRewardIndex: u8,
    pub byTableCode: u8,
    pub wItemIndex: u16,
    pub dwDur: u32,
    pub dwUpt: u32,
}

/// The empty entry: `_COMBINEKEY::SetRelease` sets every bit of the key.
impl Default for CombineExItem {
    fn default() -> Self {
        Self { byRewardIndex: 0xFF, byTableCode: 0xFF, wItemIndex: 0xFFFF, dwDur: 0, dwUpt: 0 }
    }
}

/// S→C `[7, 33]` (`.h:37510`, 308 B, always sent in full).
///
/// `byDlgType`: 0 = the player picks `bySelectItemCount` of the items, 1 = the player gets all of
/// them, 2 = the combination failed and these materials are gone, `0xFF` = refused.
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _combine_ex_item_result_zocl {
    pub byErrCode: u8,
    pub byDlgType: u8,
    pub dwDalant: u32,
    pub dwCheckKey: u32,
    pub bySelectItemCount: u8,
    pub RewardItemList: Vec<CombineExItem>,
    pub dwResultEffectType: u32,
    pub dwResultEffectMsgCode: u32,
}

impl _combine_ex_item_result_zocl {
    pub const SIZE: usize = 308;

    pub fn encode(&self) -> RfFrame {
        let mut b = Vec::with_capacity(Self::SIZE);
        b.extend([self.byErrCode, self.byDlgType]);
        put!(b, self.dwDalant, self.dwCheckKey);
        let count = self.RewardItemList.len().min(MAX_COMBINE_RESULTS);
        b.extend([self.bySelectItemCount, count as u8]);
        for i in 0..MAX_COMBINE_RESULTS {
            let item = self.RewardItemList.get(i).copied().unwrap_or_default();
            b.extend([item.byRewardIndex, item.byTableCode]);
            put!(b, item.wItemIndex, item.dwDur, item.dwUpt);
        }
        put!(b, self.dwResultEffectType, self.dwResultEffectMsgCode);
        frame(33, b)
    }

    pub fn decode(p: &[u8]) -> Result<Self> {
        need(33, p, Self::SIZE)?;
        let count = usize::from(p[11]).min(MAX_COMBINE_RESULTS);
        Ok(Self {
            byErrCode: p[0],
            byDlgType: p[1],
            dwDalant: read_u32_le(p, 2)?,
            dwCheckKey: read_u32_le(p, 6)?,
            bySelectItemCount: p[10],
            RewardItemList: (0..count)
                .map(|i| {
                    let at = 12 + i * 12;
                    Ok(CombineExItem {
                        byRewardIndex: read_u8(p, at)?,
                        byTableCode: read_u8(p, at + 1)?,
                        wItemIndex: read_u16_le(p, at + 2)?,
                        dwDur: read_u32_le(p, at + 4)?,
                        dwUpt: read_u32_le(p, at + 8)?,
                    })
                })
                .collect::<Result<_>>()?,
            dwResultEffectType: read_u32_le(p, 300)?,
            dwResultEffectMsgCode: read_u32_le(p, 304)?,
        })
    }
}

/// C→S `[7, 35]` (`.h:38481`): take the items of a Hero NPC result.
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _combine_ex_item_accept_request_clzo {
    pub byDlgType: u8,
    pub dwCheckKey: u32,
    pub bySelectIndexList: Vec<u8>,
}

impl _combine_ex_item_accept_request_clzo {
    pub fn encode(&self) -> RfFrame {
        let mut b = vec![self.byDlgType];
        put!(b, self.dwCheckKey);
        let count = self.bySelectIndexList.len().min(MAX_COMBINE_RESULTS);
        b.push(count as u8);
        b.extend((0..MAX_COMBINE_RESULTS).map(|i| *self.bySelectIndexList.get(i).unwrap_or(&0xFF)));
        frame(35, b)
    }

    /// `bySelectNum` must be below 24 (`.c:194817`).
    pub fn decode(p: &[u8]) -> Result<Self> {
        need(35, p, 6)?;
        let count = usize::from(p[5]);
        need(35, p, if count < MAX_COMBINE_RESULTS { 6 + count } else { usize::MAX })?;
        Ok(Self {
            byDlgType: p[0],
            dwCheckKey: read_u32_le(p, 1)?,
            bySelectIndexList: p[6..6 + count].to_vec(),
        })
    }
}

/// S→C `[7, 36]` (1 B).
pub fn combine_ex_accept_result(byErrCode: u8) -> RfFrame {
    frame(36, vec![byErrCode])
}

/// S→C `[7, 25]` (11 B, `.c:106360`): what is left of a stack or an item's durability.
pub fn alter_item_dur_inform(storage: u8, serial: u16, dur: u64) -> RfFrame {
    let mut b = vec![storage];
    put!(b, serial, dur);
    frame(25, b)
}

/// S→C `[7, 58]` (`.h:41869`, 31 B): "somebody got a great item".
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _item_fanfare_zocl {
    /// 0 upgrade, 1 combination, 2 box, 3 picked up, 4 and 5 quest reward, 6 made.
    pub byTakeType: u8,
    /// Low 2 bits: 0 = the rest is the number of filled sockets, 1 = the item grade.
    pub bySubType: u8,
    pub byTableCode: u8,
    pub wItemIndex: u16,
    pub wMonsterIndex: u16,
    pub wMapIndex: u16,
    pub dwCharacterSerial: u32,
    pub strCharacterName: String,
    pub bAllSend: bool,
}

impl _item_fanfare_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut b = vec![self.byTakeType, self.bySubType, self.byTableCode];
        put!(b, self.wItemIndex, self.wMonsterIndex, self.wMapIndex, self.dwCharacterSerial);
        write_cstr(&mut b, &self.strCharacterName, NAME_LEN);
        b.push(u8::from(self.bAllSend));
        frame(58, b)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn native_sizes() {
        let item = CraftedItem::default();
        assert_eq!(combine_item_result(0, 1, 2, &item).payload.len(), 22);
        assert_eq!(combine_lend_item_result(0, 1, 2, &item).payload.len(), 29);
        assert_eq!(exchange_item_result(0, &item).payload.len(), 14);
        assert_eq!(exchange_lend_item_result(0, &item).payload.len(), 21);
        assert_eq!(_item_fanfare_zocl::default().encode().payload.len(), 31);
        assert_eq!(alter_item_dur_inform(0, 1, 2).payload.len(), 11);
        let result = _combine_ex_item_result_zocl {
            RewardItemList: vec![CombineExItem { byRewardIndex: 3, ..Default::default() }],
            dwResultEffectMsgCode: 7,
            ..Default::default()
        };
        let frame = result.encode();
        assert_eq!(frame.payload.len(), 308);
        assert_eq!(_combine_ex_item_result_zocl::decode(&frame.payload).unwrap(), result);
    }

    #[test]
    fn requests_round_trip() {
        let pos = |s| _STORAGE_POS_INDIV { byStorageCode: 0, wItemSerial: s, byNum: 2 };
        let make = _make_item_request_clzo {
            ipMakeTool: pos(9),
            wManualIndex: 300,
            ipMaterials: vec![pos(1), pos(2)],
        };
        assert_eq!(_make_item_request_clzo::decode(&make.encode().payload).unwrap(), make);
        let ex = _combine_ex_item_request_clzo {
            wManualIndex: 70_000,
            byCombineSlotNum: 2,
            iCombineSlot: [pos(1), pos(2), pos(3), pos(4), pos(5)],
            bUseNpcLink: 1,
            clientTimeSerial: 1 << 40,
        };
        assert_eq!(ex.encode().payload.len(), 37);
        assert_eq!(_combine_ex_item_request_clzo::decode(&ex.encode().payload).unwrap(), ex);
        let accept = _combine_ex_item_accept_request_clzo {
            byDlgType: 0,
            dwCheckKey: 5,
            bySelectIndexList: vec![1, 4],
        };
        let body = accept.encode().payload;
        assert_eq!(_combine_ex_item_accept_request_clzo::decode(&body).unwrap(), accept);
        assert!(_combine_item_request_clzo::decode(&[0, 0, 0, 0, 101]).is_err());
    }
}
