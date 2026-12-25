//! Field Download Burst (`[3, x]`), AOI visibility/shape (`[3, 22]`, `[3, 30..36]`),
//! world environment (`[8, 5]`), and initial actor spawn (`[4, 9]` `_player_fixpositon_zocl`) wire structs.
//!
//! Every opcode, struct layout, and dynamic `::size()` formula is verified 1:1 against
//! `ZoneServer_Regular_1_0_x64 (Default).exe` (`.c` / `.h` / `.asm`) and `SynaptixClient` (`packets.rs`).

#![allow(non_snake_case, non_camel_case_types)]

use bytes::{BufMut, BytesMut};

use crate::frame::RfFrame;
use crate::{check_exact_len, check_min_len, read_fixed_cstr, write_fixed_cstr, ProtocolError};

/// Converts `[f32; 3]` world coordinates to native `FloatToShort` (`[i16; 3]`).
#[inline]
pub fn float_to_short3(pos: [f32; 3]) -> [i16; 3] {
    [
        pos[0].clamp(f32::from(i16::MIN), f32::from(i16::MAX)) as i16,
        pos[1].clamp(f32::from(i16::MIN), f32::from(i16::MAX)) as i16,
        pos[2].clamp(f32::from(i16::MIN), f32::from(i16::MAX)) as i16,
    ]
}

/// Native: `struct _inven_download_result_zocl::_list` (`sizeof == 21`) @ `.h:37794-37804`
/// Logged in `docs/SYMBOL_CONCORDANCE.md` (`_inven_download_result_zocl_list`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _inven_download_result_zocl_list {
    pub byTableCode: u8,
    pub wItemIndex: u16,
    pub dwDurPoint: u64,
    pub sClientIndex: i8,
    pub dwUptInfo: u32,
    pub byCsMethod: u8,
    pub dwT: u32,
}

impl _inven_download_result_zocl_list {
    pub const SIZE: usize = 21;

    pub fn write_into(&self, dst: &mut BytesMut) {
        dst.put_u8(self.byTableCode);
        dst.put_u16_le(self.wItemIndex);
        dst.put_u64_le(self.dwDurPoint);
        dst.put_i8(self.sClientIndex);
        dst.put_u32_le(self.dwUptInfo);
        dst.put_u8(self.byCsMethod);
        dst.put_u32_le(self.dwT);
    }

    pub fn from_bytes(b: &[u8]) -> Self {
        Self {
            byTableCode: b[0],
            wItemIndex: u16::from_le_bytes([b[1], b[2]]),
            dwDurPoint: u64::from_le_bytes([b[3], b[4], b[5], b[6], b[7], b[8], b[9], b[10]]),
            sClientIndex: b[11] as i8,
            dwUptInfo: u32::from_le_bytes([b[12], b[13], b[14], b[15]]),
            byCsMethod: b[16],
            dwT: u32::from_le_bytes([b[17], b[18], b[19], b[20]]),
        }
    }
}

/// Native: `struct _inven_download_result_zocl` (`[3, 6]` S→C, `3 + 21 * bySlotNum` B) @ `.h:37805-37813`
/// `::size()` @ `0x1400AD650` (`2103 - 21 * (100 - bySlotNum)`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _inven_download_result_zocl {
    pub byRetCode: u8,
    pub byBagNum: u8,
    pub ItemSlotInfo: Vec<_inven_download_result_zocl_list>,
}

impl Default for _inven_download_result_zocl {
    fn default() -> Self {
        Self {
            byRetCode: 0,
            byBagNum: 1,
            ItemSlotInfo: Vec::new(),
        }
    }
}

impl _inven_download_result_zocl {
    pub const TYPE0: u8 = 3;
    pub const TYPE1: u8 = 6;

    pub fn encode(&self) -> RfFrame {
        if self.byRetCode != 0 {
            return RfFrame::new(Self::TYPE0, Self::TYPE1, vec![self.byRetCode]);
        }
        let count = self.ItemSlotInfo.len().min(100);
        let mut buf = BytesMut::with_capacity(3 + count * _inven_download_result_zocl_list::SIZE);
        buf.put_u8(0);
        buf.put_u8(self.byBagNum);
        buf.put_u8(count as u8);
        for item in self.ItemSlotInfo.iter().take(count) {
            item.write_into(&mut buf);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, 1)?;
        if p[0] != 0 {
            return Ok(Self {
                byRetCode: p[0],
                byBagNum: 0,
                ItemSlotInfo: Vec::new(),
            });
        }
        check_min_len(Self::TYPE0, Self::TYPE1, p, 3)?;
        let byBagNum = p[1];
        let count = usize::from(p[2]).min(100);
        check_exact_len(Self::TYPE0, Self::TYPE1, p, 3 + count * 21)?;
        let mut ItemSlotInfo = Vec::with_capacity(count);
        for i in 0..count {
            let off = 3 + i * 21;
            ItemSlotInfo.push(_inven_download_result_zocl_list::from_bytes(
                &p[off..off + 21],
            ));
        }
        Ok(Self {
            byRetCode: 0,
            byBagNum,
            ItemSlotInfo,
        })
    }
}

/// Native: `struct _STAT_DB_BASE` (`sizeof == 320`, `80 * u32`) @ `.h:18328-18339`
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _STAT_DB_BASE {
    pub m_dwDamWpCnt: [u32; 2],
    pub m_dwDefenceCnt: u32,
    pub m_dwShieldCnt: u32,
    pub m_dwSkillCum: [u32; 48],
    pub m_dwForceCum: [u32; 24],
    pub m_dwMakeCum: [u32; 3],
    pub m_dwSpecialCum: u32,
}

impl Default for _STAT_DB_BASE {
    fn default() -> Self {
        Self {
            m_dwDamWpCnt: [0; 2],
            m_dwDefenceCnt: 0,
            m_dwShieldCnt: 0,
            m_dwSkillCum: [0; 48],
            m_dwForceCum: [0; 24],
            m_dwMakeCum: [0; 3],
            m_dwSpecialCum: 0,
        }
    }
}

impl _STAT_DB_BASE {
    pub const SIZE: usize = 320;

    pub fn to_words(&self) -> [u32; 80] {
        let mut out = [0u32; 80];
        out[0] = self.m_dwDamWpCnt[0];
        out[1] = self.m_dwDamWpCnt[1];
        out[2] = self.m_dwDefenceCnt;
        out[3] = self.m_dwShieldCnt;
        out[4..52].copy_from_slice(&self.m_dwSkillCum);
        out[52..76].copy_from_slice(&self.m_dwForceCum);
        out[76..79].copy_from_slice(&self.m_dwMakeCum);
        out[79] = self.m_dwSpecialCum;
        out
    }

    pub fn from_words(w: &[u32; 80]) -> Self {
        let mut skill = [0u32; 48];
        skill.copy_from_slice(&w[4..52]);
        let mut force = [0u32; 24];
        force.copy_from_slice(&w[52..76]);
        let mut make = [0u32; 3];
        make.copy_from_slice(&w[76..79]);
        Self {
            m_dwDamWpCnt: [w[0], w[1]],
            m_dwDefenceCnt: w[2],
            m_dwShieldCnt: w[3],
            m_dwSkillCum: skill,
            m_dwForceCum: force,
            m_dwMakeCum: make,
            m_dwSpecialCum: w[79],
        }
    }

    pub fn write_into(&self, dst: &mut BytesMut) {
        for word in self.to_words() {
            dst.put_u32_le(word);
        }
    }

    pub fn from_bytes(b: &[u8]) -> Self {
        let mut words = [0u32; 80];
        for (i, slot) in words.iter_mut().enumerate() {
            let off = i * 4;
            *slot = u32::from_le_bytes([b[off], b[off + 1], b[off + 2], b[off + 3]]);
        }
        Self::from_words(&words)
    }
}

/// Native: `struct _cum_download_result_zocl` (`[3, 8]` S→C, `322 + 2 * byLeftCuttingResNum` B) @ `.h:35056-35062`
/// `::size()` @ `0x1400AD750` (`362 - 2 * (20 - byLeftCuttingResNum)`).
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _cum_download_result_zocl {
    pub byRetCode: u8,
    pub Stat: _STAT_DB_BASE,
    pub wleftResList: Vec<u16>,
}

impl _cum_download_result_zocl {
    pub const TYPE0: u8 = 3;
    pub const TYPE1: u8 = 8;

    pub fn encode(&self) -> RfFrame {
        if self.byRetCode != 0 {
            return RfFrame::new(Self::TYPE0, Self::TYPE1, vec![self.byRetCode]);
        }
        let count = self.wleftResList.len().min(20);
        let mut buf = BytesMut::with_capacity(322 + count * 2);
        buf.put_u8(0);
        self.Stat.write_into(&mut buf);
        buf.put_u8(count as u8);
        for &res in self.wleftResList.iter().take(count) {
            buf.put_u16_le(res);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, 1)?;
        if p[0] != 0 {
            return Ok(Self {
                byRetCode: p[0],
                ..Default::default()
            });
        }
        check_min_len(Self::TYPE0, Self::TYPE1, p, 322)?;
        let Stat = _STAT_DB_BASE::from_bytes(&p[1..321]);
        let count = usize::from(p[321]).min(20);
        check_exact_len(Self::TYPE0, Self::TYPE1, p, 322 + count * 2)?;
        let mut wleftResList = Vec::with_capacity(count);
        for i in 0..count {
            let off = 322 + i * 2;
            wleftResList.push(u16::from_le_bytes([p[off], p[off + 1]]));
        }
        Ok(Self {
            byRetCode: 0,
            Stat,
            wleftResList,
        })
    }
}

/// Native: `struct _force_download_result_zocl::_list` (`sizeof == 11`) @ `.h:34934-34941`
/// Logged in `docs/SYMBOL_CONCORDANCE.md` (`_force_download_result_zocl_list`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _force_download_result_zocl_list {
    pub wItemIndex: u16,
    pub dwCum: u32,
    pub byCsMethod: u8,
    pub dwT: u32,
}

impl _force_download_result_zocl_list {
    pub const SIZE: usize = 11;

    pub fn write_into(&self, dst: &mut BytesMut) {
        dst.put_u16_le(self.wItemIndex);
        dst.put_u32_le(self.dwCum);
        dst.put_u8(self.byCsMethod);
        dst.put_u32_le(self.dwT);
    }
}

/// Native: `struct _force_download_result_zocl` (`[3, 10]` S→C, `2 + 11 * bySlotNum` B) @ `.h:34942-34949`
/// `::size()` @ `0x1400AD7D0` (`970 - 11 * (88 - bySlotNum)`).
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _force_download_result_zocl {
    pub byRetCode: u8,
    pub ItemSlotInfo: Vec<_force_download_result_zocl_list>,
}

impl _force_download_result_zocl {
    pub const TYPE0: u8 = 3;
    pub const TYPE1: u8 = 10;

    pub fn encode(&self) -> RfFrame {
        if self.byRetCode != 0 {
            return RfFrame::new(Self::TYPE0, Self::TYPE1, vec![self.byRetCode]);
        }
        let count = self.ItemSlotInfo.len().min(88);
        let mut buf = BytesMut::with_capacity(2 + count * _force_download_result_zocl_list::SIZE);
        buf.put_u8(0);
        buf.put_u8(count as u8);
        for item in self.ItemSlotInfo.iter().take(count) {
            item.write_into(&mut buf);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _quest_download_result_zocl::__list` (`sizeof == 14`) @ `.h:42144-42150`
/// Logged in `docs/SYMBOL_CONCORDANCE.md` (`_quest_download_result_zocl_list`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _quest_download_result_zocl_list {
    pub byDBSlotIndex: u8,
    pub raw_cont: [u8; 13],
}

/// Native: `struct _quest_download_result_zocl` (`[3, 12]` S→C, `2 + 14 * bySlotNum` B) @ `.h:42151-42158`
/// `::size()` @ `0x1400AD890` (`422 - 14 * (30 - bySlotNum)`).
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _quest_download_result_zocl {
    pub byRetCode: u8,
    pub SlotInfo: Vec<_quest_download_result_zocl_list>,
}

impl _quest_download_result_zocl {
    pub const TYPE0: u8 = 3;
    pub const TYPE1: u8 = 12;

    pub fn encode(&self) -> RfFrame {
        if self.byRetCode != 0 {
            return RfFrame::new(Self::TYPE0, Self::TYPE1, vec![self.byRetCode]);
        }
        let count = self.SlotInfo.len().min(30);
        let mut buf = BytesMut::with_capacity(2 + count * 14);
        buf.put_u8(0);
        buf.put_u8(count as u8);
        for s in self.SlotInfo.iter().take(count) {
            buf.put_u8(s.byDBSlotIndex);
            buf.put_slice(&s.raw_cont);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _quest_history_download_result_zocl::__list` (`sizeof == 9`) @ `.h:32885-32891`
/// Logged in `docs/SYMBOL_CONCORDANCE.md` (`_quest_history_download_result_zocl_list`).
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _quest_history_download_result_zocl_list {
    pub byIndex: u8,
    pub szQuestCode: String,
}

/// Native: `struct _quest_history_download_result_zocl` (`[3, 57]` S→C, `1 + 9 * bySlotNum` B) @ `.h:32892-32898`
/// `::size()` @ `0x1400AD950` (`631 - 9 * (70 - bySlotNum)`).
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _quest_history_download_result_zocl {
    pub SlotInfo: Vec<_quest_history_download_result_zocl_list>,
}

impl _quest_history_download_result_zocl {
    pub const TYPE0: u8 = 3;
    pub const TYPE1: u8 = 57;

    pub fn encode(&self) -> RfFrame {
        let count = self.SlotInfo.len().min(70);
        let mut buf = BytesMut::with_capacity(1 + count * 9);
        buf.put_u8(count as u8);
        for h in self.SlotInfo.iter().take(count) {
            buf.put_u8(h.byIndex);
            buf.put_slice(&write_fixed_cstr::<8>(&h.szQuestCode));
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _unit_download_result_zocl::_list` (`sizeof == 63`) @ `.h:38723-38728`
/// Logged in `docs/SYMBOL_CONCORDANCE.md` (`_unit_download_result_zocl_list`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _unit_download_result_zocl_list {
    pub bySlotIndex: u8,
    pub UnitData: [u8; 62],
}

/// Native: `struct _unit_download_result_zocl` (`[3, 14]` S→C, `1 + 63 * byUnitNum` B, Bellato MAUs) @ `.h:38729-38735`
/// `::size()` @ `0x1400AD9F0` (`253 - 63 * (4 - byUnitNum)`).
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _unit_download_result_zocl {
    pub UnitList: Vec<_unit_download_result_zocl_list>,
}

impl _unit_download_result_zocl {
    pub const TYPE0: u8 = 3;
    pub const TYPE1: u8 = 14;

    pub fn encode(&self) -> RfFrame {
        let count = self.UnitList.len().min(4);
        let mut buf = BytesMut::with_capacity(1 + count * 63);
        buf.put_u8(count as u8);
        for u in self.UnitList.iter().take(count) {
            buf.put_u8(u.bySlotIndex);
            buf.put_slice(&u.UnitData);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _animus_download_result_zocl::_list` (`sizeof == 18`) @ `.h:42026-42034`
/// Logged in `docs/SYMBOL_CONCORDANCE.md` (`_animus_download_result_zocl_list`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _animus_download_result_zocl_list {
    pub sItemIndex: i8,
    pub dwExp: u64,
    pub dwParam: u32,
    pub byCsMethod: u8,
    pub dwT: u32,
}

/// Native: `struct _animus_download_result_zocl` (`[3, 15]` S→C, `1 + 18 * byAnimusNum` B, Cora/Accretia) @ `.h:42035-42040`
/// `::size()` @ `0x1400ADA90` (`73 - 18 * (4 - byAnimusNum)`).
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _animus_download_result_zocl {
    pub AnimusList: Vec<_animus_download_result_zocl_list>,
}

impl _animus_download_result_zocl {
    pub const TYPE0: u8 = 3;
    pub const TYPE1: u8 = 15;

    pub fn encode(&self) -> RfFrame {
        let count = self.AnimusList.len().min(4);
        let mut buf = BytesMut::with_capacity(1 + count * 18);
        buf.put_u8(count as u8);
        for a in self.AnimusList.iter().take(count) {
            buf.put_i8(a.sItemIndex);
            buf.put_u64_le(a.dwExp);
            buf.put_u32_le(a.dwParam);
            buf.put_u8(a.byCsMethod);
            buf.put_u32_le(a.dwT);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _linkboard_download_result_zocl` (`[3, 45]` S→C, `157B` = `0x9D` exact) @ `.h:106752-106763`
/// Sent by `CPlayer::SendMsg_LinkBoardDownloadResult` @ `0x14009DAC0` in response to `[3, 46]`.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _linkboard_download_result_zocl {
    pub wLinkBoard: [u16; 50],
    pub byLinkLock: u8,
    pub dwSkill: [u32; 2],
    pub dwForce: [u32; 2],
    pub dwCharacter: [u32; 2],
    pub dwAnimus: [u32; 2],
    pub dwInven: u32,
    pub dwInvenWindow: [u32; 5],
}

impl Default for _linkboard_download_result_zocl {
    fn default() -> Self {
        Self {
            wLinkBoard: [u16::MAX; 50],
            byLinkLock: 0,
            dwSkill: [0; 2],
            dwForce: [0; 2],
            dwCharacter: [0; 2],
            dwAnimus: [0; 2],
            dwInven: 0,
            dwInvenWindow: [0; 5],
        }
    }
}

impl _linkboard_download_result_zocl {
    pub const TYPE0: u8 = 3;
    pub const TYPE1: u8 = 45;
    pub const PAYLOAD_LEN: usize = 157;

    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        for w in self.wLinkBoard {
            buf.put_u16_le(w);
        }
        buf.put_u8(self.byLinkLock);
        for v in self.dwSkill {
            buf.put_u32_le(v);
        }
        for v in self.dwForce {
            buf.put_u32_le(v);
        }
        for v in self.dwCharacter {
            buf.put_u32_le(v);
        }
        for v in self.dwAnimus {
            buf.put_u32_le(v);
        }
        buf.put_u32_le(self.dwInven);
        for v in self.dwInvenWindow {
            buf.put_u32_le(v);
        }
        debug_assert_eq!(buf.len(), Self::PAYLOAD_LEN);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _player_macro_result_zocl` (`[3, 50]` S→C, `954B` = `0x3BA` exact) @ `.h:108064-108071`
/// Sent by `CPlayer::SendMsg_MacroRequest` @ `0x1400A8900` in response to `[3, 49]`.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _player_macro_result_zocl {
    pub potion: [u32; 3],
    pub potionvalue: [u32; 3],
    pub behavior: [u32; 30],
    pub chatting: [String; 10],
}

impl Default for _player_macro_result_zocl {
    fn default() -> Self {
        Self {
            potion: [0; 3],
            potionvalue: [0; 3],
            behavior: [0; 30],
            chatting: std::array::from_fn(|_| String::new()),
        }
    }
}

impl _player_macro_result_zocl {
    pub const TYPE0: u8 = 3;
    pub const TYPE1: u8 = 50;
    pub const PAYLOAD_LEN: usize = 954;

    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        for v in self.potion {
            buf.put_u32_le(v);
        }
        for v in self.potionvalue {
            buf.put_u32_le(v);
        }
        for v in self.behavior {
            buf.put_u32_le(v);
        }
        for msg in &self.chatting {
            buf.put_slice(&write_fixed_cstr::<81>(msg));
        }
        debug_assert_eq!(buf.len(), Self::PAYLOAD_LEN);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _personal_automine_download_zocl::__list` (`sizeof == 5`) @ `.h:41408-41415`
/// Logged in `docs/SYMBOL_CONCORDANCE.md` (`_personal_automine_download_zocl_list`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _personal_automine_download_zocl_list {
    pub byClientSlotIndex: u8,
    pub byTblCode: u8,
    pub wItemTblIndex: u16,
    pub byDur: u8,
}

/// Native: `struct _personal_automine_download_zocl` (`[3, 55]` S→C, `2 + 5 * byCnt` B) @ `.h:41416-41423`
/// `::size()` @ `0x1400AD6B0` (`202 - 5 * (40 - byCnt)`).
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _personal_automine_download_zocl {
    pub byHaveBag: u8,
    pub list: Vec<_personal_automine_download_zocl_list>,
}

impl _personal_automine_download_zocl {
    pub const TYPE0: u8 = 3;
    pub const TYPE1: u8 = 55;

    pub fn encode(&self) -> RfFrame {
        let count = self.list.len().min(40);
        let mut buf = BytesMut::with_capacity(2 + count * 5);
        buf.put_u8(self.byHaveBag);
        buf.put_u8(count as u8);
        for item in self.list.iter().take(count) {
            buf.put_u8(item.byClientSlotIndex);
            buf.put_u8(item.byTblCode);
            buf.put_u16_le(item.wItemTblIndex);
            buf.put_u8(item.byDur);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _player_destroy_zocl` (`[3, 22]` S→C, `7B`) @ `.h:106399-106405`
/// Broadcast via `CPlayer::SendMsg_Destroy` @ `0x140099110`.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _player_destroy_zocl {
    pub wIndex: u16,
    pub dwSerial: u32,
    pub byState: u8,
}

impl _player_destroy_zocl {
    pub const TYPE0: u8 = 3;
    pub const TYPE1: u8 = 22;
    pub const PAYLOAD_LEN: usize = 7;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u16_le(self.wIndex);
        buf.put_u32_le(self.dwSerial);
        buf.put_u8(self.byState);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _other_shape_request_clzo` (`[3, 30]` C→S, `4B`) @ `.h:105063-105070`
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _other_shape_request_clzo {
    pub wIndex: u16,
    pub byReqType: u8,
    pub byCashChangeStateFlag: u8,
}

impl _other_shape_request_clzo {
    pub const TYPE0: u8 = 3;
    pub const TYPE1: u8 = 30;
    pub const PAYLOAD_LEN: usize = 4;
    pub const SHAPE_ALL: u8 = 0;
    pub const SHAPE_PART: u8 = 1;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, 3)?;
        Ok(Self {
            wIndex: u16::from_le_bytes([p[0], p[1]]),
            byReqType: p[2],
            byCashChangeStateFlag: p.get(3).copied().unwrap_or(0),
        })
    }

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u16_le(self.wIndex);
        buf.put_u8(self.byReqType);
        buf.put_u8(self.byCashChangeStateFlag);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _other_shape_all_zocl::_model` (`sizeof == 3`) @ `.h:18733-18738`
/// Logged in `docs/SYMBOL_CONCORDANCE.md` (`_other_shape_all_zocl_model`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _other_shape_all_zocl_model {
    pub wPartIndex: u16,
    pub byLv: u8,
}

impl Default for _other_shape_all_zocl_model {
    fn default() -> Self {
        Self {
            wPartIndex: u16::MAX,
            byLv: 0,
        }
    }
}

/// Native: `struct _other_shape_all_zocl` (`[3, 31]` S→C, `68B`) @ `.h:18740-18760`
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _other_shape_all_zocl {
    pub wIndex: u16,
    pub dwSerial: u32,
    pub wEquipVer: u16,
    pub byCashChangeStateFlag: u8,
    pub byRecIndex: u8,
    pub byFaceIndex: u8,
    pub byHairIndex: u8,
    pub ModelPerPart: [_other_shape_all_zocl_model; 8],
    pub byUserGrade: u8,
    pub dwGuildSerial: u32,
    pub wszName: String,
    pub byColor: u8,
    pub byHonorGuildRank: u8,
    pub bySpecialPart: u8,
    pub byFrameIndex: u8,
    pub byUnitPartIndex: [u8; 6],
}

impl Default for _other_shape_all_zocl {
    fn default() -> Self {
        Self {
            wIndex: 0,
            dwSerial: 0,
            wEquipVer: 1,
            byCashChangeStateFlag: 0,
            byRecIndex: 0,
            byFaceIndex: 0,
            byHairIndex: 0,
            ModelPerPart: [_other_shape_all_zocl_model::default(); 8],
            byUserGrade: 0,
            dwGuildSerial: u32::MAX,
            wszName: String::new(),
            byColor: 0xFF,
            byHonorGuildRank: 0xFF,
            bySpecialPart: 0xFF,
            byFrameIndex: 0xFF,
            byUnitPartIndex: [0xFF; 6],
        }
    }
}

impl _other_shape_all_zocl {
    pub const TYPE0: u8 = 3;
    pub const TYPE1: u8 = 31;
    pub const PAYLOAD_LEN: usize = 68;

    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u16_le(self.wIndex);
        buf.put_u32_le(self.dwSerial);
        buf.put_u16_le(self.wEquipVer);
        buf.put_u8(self.byCashChangeStateFlag);
        buf.put_u8(self.byRecIndex);
        buf.put_u8(self.byFaceIndex);
        buf.put_u8(self.byHairIndex);
        for m in self.ModelPerPart {
            buf.put_u16_le(m.wPartIndex);
            buf.put_u8(m.byLv);
        }
        buf.put_u8(self.byUserGrade);
        buf.put_u32_le(self.dwGuildSerial);
        buf.put_slice(&write_fixed_cstr::<17>(&self.wszName));
        buf.put_u8(self.byColor);
        buf.put_u8(self.byHonorGuildRank);
        buf.put_u8(self.bySpecialPart);
        buf.put_u8(self.byFrameIndex);
        buf.put_slice(&self.byUnitPartIndex);
        debug_assert_eq!(buf.len(), Self::PAYLOAD_LEN);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        let mut ModelPerPart = [_other_shape_all_zocl_model::default(); 8];
        for (i, slot) in ModelPerPart.iter_mut().enumerate() {
            let off = 12 + i * 3;
            slot.wPartIndex = u16::from_le_bytes([p[off], p[off + 1]]);
            slot.byLv = p[off + 2];
        }
        let mut byUnitPartIndex = [0xFFu8; 6];
        byUnitPartIndex.copy_from_slice(&p[62..68]);
        Ok(Self {
            wIndex: u16::from_le_bytes([p[0], p[1]]),
            dwSerial: u32::from_le_bytes([p[2], p[3], p[4], p[5]]),
            wEquipVer: u16::from_le_bytes([p[6], p[7]]),
            byCashChangeStateFlag: p[8],
            byRecIndex: p[9],
            byFaceIndex: p[10],
            byHairIndex: p[11],
            ModelPerPart,
            byUserGrade: p[36],
            dwGuildSerial: u32::from_le_bytes([p[37], p[38], p[39], p[40]]),
            wszName: read_fixed_cstr(&p[41..58]),
            byColor: p[58],
            byHonorGuildRank: p[59],
            bySpecialPart: p[60],
            byFrameIndex: p[61],
            byUnitPartIndex,
        })
    }
}

/// Native: `struct _other_shape_part_zocl` (`[3, 32]` S→C, `42B`) @ `.h:18771-18784`
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _other_shape_part_zocl {
    pub wIndex: u16,
    pub dwSerial: u32,
    pub wEquipVer: u16,
    pub byCashChangeStateFlag: u8,
    pub ModelPerPart: [_other_shape_all_zocl_model; 8],
    pub byHonorGuildRank: u8,
    pub bySpecialPart: u8,
    pub byFrameIndex: u8,
    pub byUnitPartIndex: [u8; 6],
}

impl _other_shape_part_zocl {
    pub const TYPE0: u8 = 3;
    pub const TYPE1: u8 = 32;
    pub const PAYLOAD_LEN: usize = 42;

    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u16_le(self.wIndex);
        buf.put_u32_le(self.dwSerial);
        buf.put_u16_le(self.wEquipVer);
        buf.put_u8(self.byCashChangeStateFlag);
        for m in self.ModelPerPart {
            buf.put_u16_le(m.wPartIndex);
            buf.put_u8(m.byLv);
        }
        buf.put_u8(self.byHonorGuildRank);
        buf.put_u8(self.bySpecialPart);
        buf.put_u8(self.byFrameIndex);
        buf.put_slice(&self.byUnitPartIndex);
        debug_assert_eq!(buf.len(), Self::PAYLOAD_LEN);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _other_shape_failure_zocl` (`[3, 33]` S→C, `3B`) @ `.h:106392-106397`
/// Sent by `CPlayer::SendMsg_OtherShapeError` @ `0x140099070`.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _other_shape_failure_zocl {
    pub wOtherIndex: u16,
    pub byErrCode: u8,
}

impl _other_shape_failure_zocl {
    pub const TYPE0: u8 = 3;
    pub const TYPE1: u8 = 33;
    pub const PAYLOAD_LEN: usize = 3;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u16_le(self.wOtherIndex);
        buf.put_u8(self.byErrCode);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _other_new_view_zocl` (`[3, 36]` S→C, `35B` = `0x23`) @ `.h:106340-106353`
/// Sent via `CPlayer::SendMsg_NewViewOther` @ `0x140097870`.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _other_new_view_zocl {
    pub wIndex: u16,
    pub dwSerial: u32,
    pub wEquipVer: u16,
    pub zPos: [i16; 3],
    pub byRaceCode: u8,
    pub byViewType: u8,
    pub dwStateFlag: u64,
    pub dwStateFlagEx: u64,
    pub wLastEffectCode: u16,
    pub byColor: u8,
}

impl _other_new_view_zocl {
    pub const TYPE0: u8 = 3;
    pub const TYPE1: u8 = 36;
    pub const PAYLOAD_LEN: usize = 35;

    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u16_le(self.wIndex);
        buf.put_u32_le(self.dwSerial);
        buf.put_u16_le(self.wEquipVer);
        for z in self.zPos {
            buf.put_i16_le(z);
        }
        buf.put_u8(self.byRaceCode);
        buf.put_u8(self.byViewType);
        buf.put_u64_le(self.dwStateFlag);
        buf.put_u64_le(self.dwStateFlagEx);
        buf.put_u16_le(self.wLastEffectCode);
        buf.put_u8(self.byColor);
        debug_assert_eq!(buf.len(), Self::PAYLOAD_LEN);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _exit_world_result_zocl` (`[3, 42]` S→C, `1B`) @ `.h:106574-106578`
/// Sent by `CPlayer::SendMsg_ExitWorldResult` @ `0x14009A4F0`.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _exit_world_result_zocl {
    pub byRetCode: u8,
}

impl _exit_world_result_zocl {
    pub const TYPE0: u8 = 3;
    pub const TYPE1: u8 = 42;

    pub fn encode(self) -> RfFrame {
        RfFrame::new(Self::TYPE0, Self::TYPE1, vec![self.byRetCode])
    }
}

/// Native: `struct _player_fixpositon_zocl` (`[4, 9]` S→C, `34B` = `0x22`, preserves historical CCR typo `fixpositon`)
/// @ `.h:106414-106426`, sent by `CPlayer::SendMsg_FixPosition` @ `0x140099240`.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _player_fixpositon_zocl {
    pub wIndex: u16,
    pub dwSerial: u32,
    pub wEquipVer: u16,
    pub byRaceCode: u8,
    pub zCur: [i16; 3],
    pub wLastEffectCode: u16,
    pub dwStateFlag: u64,
    pub dwStateFlagEx: u64,
    pub byColor: u8,
}

impl _player_fixpositon_zocl {
    pub const TYPE0: u8 = 4;
    pub const TYPE1: u8 = 9;
    pub const PAYLOAD_LEN: usize = 34;

    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u16_le(self.wIndex);
        buf.put_u32_le(self.dwSerial);
        buf.put_u16_le(self.wEquipVer);
        buf.put_u8(self.byRaceCode);
        for z in self.zCur {
            buf.put_i16_le(z);
        }
        buf.put_u16_le(self.wLastEffectCode);
        buf.put_u64_le(self.dwStateFlag);
        buf.put_u64_le(self.dwStateFlagEx);
        buf.put_u8(self.byColor);
        debug_assert_eq!(buf.len(), Self::PAYLOAD_LEN);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            wIndex: u16::from_le_bytes([p[0], p[1]]),
            dwSerial: u32::from_le_bytes([p[2], p[3], p[4], p[5]]),
            wEquipVer: u16::from_le_bytes([p[6], p[7]]),
            byRaceCode: p[8],
            zCur: [
                i16::from_le_bytes([p[9], p[10]]),
                i16::from_le_bytes([p[11], p[12]]),
                i16::from_le_bytes([p[13], p[14]]),
            ],
            wLastEffectCode: u16::from_le_bytes([p[15], p[16]]),
            dwStateFlag: u64::from_le_bytes([
                p[17], p[18], p[19], p[20], p[21], p[22], p[23], p[24],
            ]),
            dwStateFlagEx: u64::from_le_bytes([
                p[25], p[26], p[27], p[28], p[29], p[30], p[31], p[32],
            ]),
            byColor: p[33],
        })
    }
}

/// Native: `struct _map_env_code_inform_zocl` (`[8, 5]` S→C, `9B`) @ `.h:108057-108062`
/// Sent by `CPlayer::SendMsg_MapEnvInform` @ `0x1400A8720`.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _map_env_code_inform_zocl {
    pub byMapCode: u8,
    pub dwEnvCode: u32,
    pub long_time: i32,
}

impl _map_env_code_inform_zocl {
    pub const TYPE0: u8 = 8;
    pub const TYPE1: u8 = 5;
    pub const PAYLOAD_LEN: usize = 9;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u8(self.byMapCode);
        buf.put_u32_le(self.dwEnvCode);
        buf.put_i32_le(self.long_time);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _alter_link_slot_request_clzo::__list` (`4B`) @ `.h`
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _alter_link_slot_entry {
    pub bySlotIndex: u8,
    pub byLinkCode: u8,
    pub wIndex: u16,
}

/// Native: `struct _alter_link_slot_request_clzo` (`[13, 17]` C→S, `2 + byNum * 4` B)
/// Handled by `CNetworkEX::AlterLinkBoardSlotRequest` @ `0x14016B530` ->
/// `CPlayer::pc_AlterLinkBoardSlotRequest` @ `0x1400B98A0`.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _alter_link_slot_request_clzo {
    pub byLinkLock: u8,
    pub list: Vec<_alter_link_slot_entry>,
}

impl _alter_link_slot_request_clzo {
    pub const TYPE0: u8 = 13;
    pub const TYPE1: u8 = 17;
    pub const MAX_SLOTS: usize = 50;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, 2)?;
        let byLinkLock = p[0];
        let count = usize::from(p[1]);
        if count >= Self::MAX_SLOTS {
            return Err(ProtocolError::InvalidPayload(
                "alter_link_slot_request_clzo byNum >= 50",
            ));
        }
        check_min_len(Self::TYPE0, Self::TYPE1, p, 2 + count * 4)?;
        let mut list = Vec::with_capacity(count);
        for i in 0..count {
            let off = 2 + i * 4;
            list.push(_alter_link_slot_entry {
                bySlotIndex: p[off],
                byLinkCode: p[off + 1],
                wIndex: u16::from_le_bytes([p[off + 2], p[off + 3]]),
            });
        }
        Ok(Self { byLinkLock, list })
    }

    pub fn encode(&self) -> RfFrame {
        let n = self.list.len().min(Self::MAX_SLOTS - 1);
        let mut buf = BytesMut::with_capacity(2 + n * 4);
        buf.put_u8(self.byLinkLock);
        buf.put_u8(n as u8);
        for e in &self.list[..n] {
            buf.put_u8(e.bySlotIndex);
            buf.put_u8(e.byLinkCode);
            buf.put_u16_le(e.wIndex);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _player_macro_update_request_clzo` (`[13, 36]` C→S, `954B` = `0x3BA` exact)
/// Handled by `CNetworkEX::PlayerMacroUpdate` -> `CPlayer::pc_MacroUpdate` @ `0x1400BBB30`.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _player_macro_update_request_clzo {
    pub raw: Vec<u8>,
}

impl _player_macro_update_request_clzo {
    pub const TYPE0: u8 = 13;
    pub const TYPE1: u8 = 36;
    pub const PAYLOAD_LEN: usize = _player_macro_result_zocl::PAYLOAD_LEN;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self { raw: p.to_vec() })
    }

    pub fn encode(&self) -> RfFrame {
        let mut out = vec![0u8; Self::PAYLOAD_LEN];
        let n = self.raw.len().min(Self::PAYLOAD_LEN);
        out[..n].copy_from_slice(&self.raw[..n]);
        RfFrame::new(Self::TYPE0, Self::TYPE1, out)
    }
}

/// Native: `struct _notify_raceboss_cry_msg_request_zocl` (`[13, 105]` S→C, `650B` = `0x28A` exact)
/// Sent by `CPlayer::SendMsg_RaceBossCryMsg` @ `0x1400AA9F0` in response to `[13, 104]`.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _notify_raceboss_cry_msg_request_zocl {
    pub wszCryMsg: [String; 10],
}

impl Default for _notify_raceboss_cry_msg_request_zocl {
    fn default() -> Self {
        Self {
            wszCryMsg: std::array::from_fn(|_| String::new()),
        }
    }
}

impl _notify_raceboss_cry_msg_request_zocl {
    pub const TYPE0: u8 = 13;
    pub const TYPE1: u8 = 105;
    pub const PAYLOAD_LEN: usize = 650;

    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        for msg in &self.wszCryMsg {
            buf.put_slice(&write_fixed_cstr::<65>(msg));
        }
        debug_assert_eq!(buf.len(), Self::PAYLOAD_LEN);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _guild_honor_list_requst_clzo` (`[27, 111]` C→S, `1B`, preserves CCR typo `requst`)
/// Handled by `CNetworkEX::GuildHonorListRequest` -> `CPlayer::pc_GuildHonorListRequest` @ `0x140077410`.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _guild_honor_list_requst_clzo {
    pub byUI: u8,
}

impl _guild_honor_list_requst_clzo {
    pub const TYPE0: u8 = 27;
    pub const TYPE1: u8 = 111;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, 1)?;
        Ok(Self { byUI: p[0] })
    }

    pub fn encode(self) -> RfFrame {
        RfFrame::new(Self::TYPE0, Self::TYPE1, vec![self.byUI])
    }
}

/// Native: `struct _guild_honor_list_result_zocl` (`[27, 112]` S→C, `2 + byListNum * 47` B)
/// Sent by `CHonorGuild::SendCurrHonorGuildList` @ `0x1401DCAC0` (`size() = 237 - 47 * (5 - byListNum)`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _guild_honor_list_result_zocl {
    pub byListNum: u8,
    pub byUI: u8,
}

impl _guild_honor_list_result_zocl {
    pub const TYPE0: u8 = 27;
    pub const TYPE1: u8 = 112;

    pub fn encode_empty(byUI: u8) -> RfFrame {
        RfFrame::new(Self::TYPE0, Self::TYPE1, vec![0u8, byUI])
    }
}

/// Native: `struct _buddy_download_result_zocl` (`[31, 4]` S→C, `2 + wDataSize` B)
/// Sent by `CPlayer::pc_BuddyDownloadRequest` @ `0x14005FCF0` in response to `[31, 3]`.
/// When empty (`byBudNum == 0`), `wDataSize = 1` and `sData = [0]` (`3B` total).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _buddy_download_result_zocl {
    pub sData: Vec<u8>,
}

impl Default for _buddy_download_result_zocl {
    fn default() -> Self {
        Self { sData: vec![0u8] }
    }
}

impl _buddy_download_result_zocl {
    pub const TYPE0: u8 = 31;
    pub const TYPE1: u8 = 4;

    pub fn encode(&self) -> RfFrame {
        let n = self.sData.len().min(10_000);
        let mut buf = BytesMut::with_capacity(2 + n);
        buf.put_u16_le(n as u16);
        buf.put_slice(&self.sData[..n]);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _set_target_object_request_clzo` (`[13, 26]` C->S, `8B`) @ `.h:104260-104266`.
/// Dispatched in `ClientLineAnalysis` (`case 12` => `type0 = 13`, `v48 -= 2` `case 24` => `type1 = 26`)
/// to `CNetworkEX::SetTargetObjectRequest` (`.c:200622-200645`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _set_target_object_request_clzo {
    pub byKind: u8,
    pub byID: u8,
    pub wIndex: u16,
    pub dwSerial: u32,
}

impl _set_target_object_request_clzo {
    pub const TYPE0: u8 = 13;
    pub const TYPE1: u8 = 26;
    pub const SIZE: usize = 8;

    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::SIZE);
        buf.put_u8(self.byKind);
        buf.put_u8(self.byID);
        buf.put_u16_le(self.wIndex);
        buf.put_u32_le(self.dwSerial);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
        Ok(Self {
            byKind: p[0],
            byID: p[1],
            wIndex: u16::from_le_bytes([p[2], p[3]]),
            dwSerial: u32::from_le_bytes([p[4], p[5], p[6], p[7]]),
        })
    }
}

/// Native: `struct _set_target_object_result_zocl` (`[13, 27]` S->C, `11B` = `0xB`) @ `.h:107728-107737`.
/// Sent by `CPlayer::SendMsg_SetTargetObjectResult` (`.c:108102-108133`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _set_target_object_result_zocl {
    pub byRetCode: u8,
    pub byKind: u8,
    pub byID: u8,
    pub dwSerial: u32,
    pub wHPRate: u16,
    pub byGrade: u8,
    pub bForce: bool,
}

impl _set_target_object_result_zocl {
    pub const TYPE0: u8 = 13;
    pub const TYPE1: u8 = 27;
    pub const SIZE: usize = 11;

    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::SIZE);
        buf.put_u8(self.byRetCode);
        buf.put_u8(self.byKind);
        buf.put_u8(self.byID);
        buf.put_u32_le(self.dwSerial);
        buf.put_u16_le(self.wHPRate);
        buf.put_u8(self.byGrade);
        buf.put_u8(u8::from(self.bForce));
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
        Ok(Self {
            byRetCode: p[0],
            byKind: p[1],
            byID: p[2],
            dwSerial: u32::from_le_bytes([p[3], p[4], p[5], p[6]]),
            wHPRate: u16::from_le_bytes([p[7], p[8]]),
            byGrade: p[9],
            bForce: p[10] != 0,
        })
    }
}

/// Native: `struct _stat_inform_zocl` (`[3, 43]` S->C, `6B`) @ `.h:106580-106585`.
/// Sent by `CPlayer::SendMsg_StatInform` (`0x14009A580`, `.c:102508-102532`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _stat_inform_zocl {
    pub byStatIndex: u8,
    pub dwNewStat: u32,
    pub byReason: u8,
}

impl _stat_inform_zocl {
    pub const TYPE0: u8 = 3;
    pub const TYPE1: u8 = 43;
    pub const SIZE: usize = 6;

    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::SIZE);
        buf.put_u8(self.byStatIndex);
        buf.put_u32_le(self.dwNewStat);
        buf.put_u8(self.byReason);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::SIZE)?;
        Ok(Self {
            byStatIndex: p[0],
            dwNewStat: u32::from_le_bytes([p[1], p[2], p[3], p[4]]),
            byReason: p[5],
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn field_download_burst_results_match_exact_native_size_formulas() {
        let inv = _inven_download_result_zocl::default().encode();
        assert_eq!((inv.type0, inv.type1, inv.payload.len()), (3, 6, 3));

        let mut inv_1 = _inven_download_result_zocl::default();
        inv_1.ItemSlotInfo.push(_inven_download_result_zocl_list {
            byTableCode: 6,
            wItemIndex: 12,
            dwDurPoint: 1,
            sClientIndex: 0,
            dwUptInfo: 0x0FFF_FFFF,
            byCsMethod: 0,
            dwT: 0,
        });
        let inv_1_f = inv_1.encode();
        assert_eq!(inv_1_f.payload.len(), 3 + 21);
        assert_eq!(
            _inven_download_result_zocl::decode(&inv_1_f.payload).unwrap(),
            inv_1
        );

        let cum = _cum_download_result_zocl::default().encode();
        assert_eq!((cum.type0, cum.type1, cum.payload.len()), (3, 8, 322));
        assert_eq!(
            _cum_download_result_zocl::decode(&cum.payload).unwrap(),
            _cum_download_result_zocl::default()
        );

        let frc = _force_download_result_zocl::default().encode();
        assert_eq!((frc.type0, frc.type1, frc.payload.len()), (3, 10, 2));

        let qst = _quest_download_result_zocl::default().encode();
        assert_eq!((qst.type0, qst.type1, qst.payload.len()), (3, 12, 2));

        let qhist = _quest_history_download_result_zocl::default().encode();
        assert_eq!((qhist.type0, qhist.type1, qhist.payload.len()), (3, 57, 1));

        let unit = _unit_download_result_zocl::default().encode();
        assert_eq!((unit.type0, unit.type1, unit.payload.len()), (3, 14, 1));

        let animus = _animus_download_result_zocl::default().encode();
        assert_eq!((animus.type0, animus.type1, animus.payload.len()), (3, 15, 1));

        let link = _linkboard_download_result_zocl::default().encode();
        assert_eq!((link.type0, link.type1, link.payload.len()), (3, 45, 157));

        let macro_f = _player_macro_result_zocl::default().encode();
        assert_eq!((macro_f.type0, macro_f.type1, macro_f.payload.len()), (3, 50, 954));

        let amp = _personal_automine_download_zocl::default().encode();
        assert_eq!((amp.type0, amp.type1, amp.payload.len()), (3, 55, 2));
    }

    #[test]
    fn fixpositon_and_other_shape_all_match_synaptix_client_offsets() {
        let fix = _player_fixpositon_zocl {
            wIndex: 5,
            dwSerial: 1007,
            wEquipVer: 1,
            byRaceCode: 4,
            zCur: [-3806, 762, -2872],
            wLastEffectCode: 0xFFFF,
            dwStateFlag: 0,
            dwStateFlagEx: 0,
            byColor: 0xFF,
        };
        let fix_f = fix.encode();
        assert_eq!((fix_f.type0, fix_f.type1, fix_f.payload.len()), (4, 9, 34));
        assert_eq!(_player_fixpositon_zocl::decode(&fix_f.payload).unwrap(), fix);

        let shape = _other_shape_all_zocl {
            wIndex: 5,
            dwSerial: 1007,
            wszName: "Nyx".to_string(),
            ..Default::default()
        };
        let shape_f = shape.encode();
        assert_eq!((shape_f.type0, shape_f.type1, shape_f.payload.len()), (3, 31, 68));
        assert_eq!(_other_shape_all_zocl::decode(&shape_f.payload).unwrap(), shape);
    }

    #[test]
    fn ui_macro_linkboard_cry_honor_and_buddy_wire_roundtrips() {
        // [13, 17] AlterLinkBoardSlotRequest: empty (2B) & 1 entry (6B)
        let empty_lb = _alter_link_slot_request_clzo {
            byLinkLock: 1,
            list: vec![],
        };
        let empty_f = empty_lb.encode();
        assert_eq!((empty_f.type0, empty_f.type1, empty_f.payload.len()), (13, 17, 2));
        assert_eq!(_alter_link_slot_request_clzo::decode(&empty_f.payload).unwrap(), empty_lb);

        let one_lb = _alter_link_slot_request_clzo {
            byLinkLock: 0,
            list: vec![_alter_link_slot_entry {
                bySlotIndex: 3,
                byLinkCode: 1,
                wIndex: 0x0123,
            }],
        };
        let one_f = one_lb.encode();
        assert_eq!((one_f.type0, one_f.type1, one_f.payload.len()), (13, 17, 6));
        assert_eq!(_alter_link_slot_request_clzo::decode(&one_f.payload).unwrap(), one_lb);

        // [13, 36] PlayerMacroUpdate (954B)
        let mut raw = vec![0u8; 954];
        raw[0] = 0xAA;
        raw[953] = 0x55;
        let mac = _player_macro_update_request_clzo { raw };
        let mac_f = mac.encode();
        assert_eq!((mac_f.type0, mac_f.type1, mac_f.payload.len()), (13, 36, 954));
        assert_eq!(_player_macro_update_request_clzo::decode(&mac_f.payload).unwrap(), mac);

        // [13, 105] NotifyRaceBossCryMsg (650B)
        let cry = _notify_raceboss_cry_msg_request_zocl::default().encode();
        assert_eq!((cry.type0, cry.type1, cry.payload.len()), (13, 105, 650));

        // [27, 111] / [27, 112] GuildHonorList
        let hreq = _guild_honor_list_requst_clzo { byUI: 2 }.encode();
        assert_eq!((hreq.type0, hreq.type1, hreq.payload.len()), (27, 111, 1));
        assert_eq!(_guild_honor_list_requst_clzo::decode(&hreq.payload).unwrap().byUI, 2);
        let hres = _guild_honor_list_result_zocl::encode_empty(2);
        assert_eq!((hres.type0, hres.type1), (27, 112));
        assert_eq!(hres.payload.as_ref(), &[0u8, 2u8]);

        // [31, 4] BuddyDownloadResult empty (3B: wDataSize=1, byBudNum=0)
        let bud = _buddy_download_result_zocl::default().encode();
        assert_eq!((bud.type0, bud.type1), (31, 4));
        assert_eq!(bud.payload.as_ref(), &[1u8, 0u8, 0u8]);
    }
}
