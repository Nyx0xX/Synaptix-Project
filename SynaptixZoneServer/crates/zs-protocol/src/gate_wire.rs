//! Zone Gate (`TCP :27780`) bootstrap, lobby character selection, and field download wire structs.
//! Every byte offset and struct size is verified 1:1 against `ZoneServer_Regular_1_0_x64 (Default).exe.h`
//! and `SynaptixClient/docs/PROTOCOL_CONCORDANCE.md` §4.

#![allow(non_snake_case, non_camel_case_types)]

use bytes::{BufMut, BytesMut};

use crate::frame::RfFrame;
use crate::{
    check_exact_len, check_min_len, read_fixed_cstr, write_fixed_cstr, ProtocolError, _EQUIPKEY,
    _SYSTEMTIME,
};

/// Native: `struct _enter_world_request_zone` (`[1, 1]` C→S, `58B` payload / `62B` inner frame) @ `.h:41804-41811`
/// Handled by `CNetworkEX::EnterWorldRequest` @ `0x140166070` (RVA `0x166070`, `.c:197337-197427`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _enter_world_request_zone {
    pub dwAccountSerial: u32,
    pub dwMasterKey: [u32; 4],
    pub bFullMode: bool,
    pub dwProtocolVer: u32,
    pub szClientVerCheckKey: String,
}

impl _enter_world_request_zone {
    pub const TYPE0: u8 = 1;
    pub const TYPE1: u8 = 1;
    pub const PAYLOAD_LEN: usize = 58;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            dwAccountSerial: u32::from_le_bytes([p[0], p[1], p[2], p[3]]),
            dwMasterKey: [
                u32::from_le_bytes([p[4], p[5], p[6], p[7]]),
                u32::from_le_bytes([p[8], p[9], p[10], p[11]]),
                u32::from_le_bytes([p[12], p[13], p[14], p[15]]),
                u32::from_le_bytes([p[16], p[17], p[18], p[19]]),
            ],
            bFullMode: p[20] != 0,
            dwProtocolVer: u32::from_le_bytes([p[21], p[22], p[23], p[24]]),
            szClientVerCheckKey: read_fixed_cstr(&p[25..58]),
        })
    }

    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u32_le(self.dwAccountSerial);
        for w in self.dwMasterKey {
            buf.put_u32_le(w);
        }
        buf.put_u8(u8::from(self.bFullMode));
        buf.put_u32_le(self.dwProtocolVer);
        buf.put_slice(&write_fixed_cstr::<33>(&self.szClientVerCheckKey));
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _enter_world_result_zone` (`[1, 2]` S→C, `3B` payload) @ `.h:36232-36239`
/// Note: `byResult == 0` = OK; `0xF2` (`-14i8 as u8`) = key/size check failure (`.c:197372`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _enter_world_result_zone {
    pub byResult: u8,
    pub byUserGrade: u8,
    pub bySvrType: u8,
}

impl _enter_world_result_zone {
    pub const TYPE0: u8 = 1;
    pub const TYPE1: u8 = 2;
    pub const PAYLOAD_LEN: usize = 3;
    pub const ERR_KEY_CHECK: u8 = (-14i8) as u8; // 0xF2

    pub fn encode(self) -> RfFrame {
        RfFrame::new(
            Self::TYPE0,
            Self::TYPE1,
            vec![self.byResult, self.byUserGrade, self.bySvrType],
        )
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            byResult: p[0],
            byUserGrade: p[1],
            bySvrType: p[2],
        })
    }
}

/// Native: `struct _reged_char_request_zone` (`[1, 8]` C→S, `0B` payload) @ `.h:38027-38031`
/// Handled by `CNetworkEX::RegedCharRequest` @ `0x140166380` (RVA `0x166380`, `.c:197428-197453`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _reged_char_request_zone;

impl _reged_char_request_zone {
    pub const TYPE0: u8 = 1;
    pub const TYPE1: u8 = 8;

    pub fn encode(self) -> RfFrame {
        RfFrame::new(Self::TYPE0, Self::TYPE1, Vec::new())
    }
}

/// Native: `enum _reged_char_result_zone::LOCK_TYPE` @ `.h:1838-1845`
/// Logged in `docs/SYMBOL_CONCORDANCE.md` (`_reged_char_result_zone_LOCK_TYPE`).
#[repr(i32)]
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub enum _reged_char_result_zone_LOCK_TYPE {
    #[default]
    LT_NONE = 0,
    LT_REQUEST_MOVE_CHARACTER = 1,
    LT_TOURNAMENT_CHARACTER = 2,
}

/// Native: `struct _REGED_AVATOR_DB` (`sizeof == 69`) @ `.h:19284-19298`
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _REGED_AVATOR_DB {
    pub m_wszAvatorName: String,
    pub m_dwRecordNum: u32,
    pub m_byRaceSexCode: u8,
    pub m_bySlotIndex: u8,
    pub m_szClassCode: String,
    pub m_byLevel: u8,
    pub m_dwDalant: u32,
    pub m_dwGold: u32,
    pub m_dwBaseShape: u32,
    pub m_EquipKey: [_EQUIPKEY; 8],
    pub m_byEquipLv: [u8; 8],
    pub m_dwLastConnTime: u32,
}

impl Default for _REGED_AVATOR_DB {
    fn default() -> Self {
        Self {
            m_wszAvatorName: String::new(),
            m_dwRecordNum: u32::MAX,
            m_byRaceSexCode: 0xFF,
            m_bySlotIndex: 0xFF,
            m_szClassCode: String::new(),
            m_byLevel: 0,
            m_dwDalant: 0,
            m_dwGold: 0,
            m_dwBaseShape: u32::MAX,
            m_EquipKey: [_EQUIPKEY::EMPTY; 8],
            m_byEquipLv: [0; 8],
            m_dwLastConnTime: 0,
        }
    }
}

impl _REGED_AVATOR_DB {
    pub const SIZE: usize = 69;

    pub fn write_into(&self, dst: &mut BytesMut) {
        dst.put_slice(&write_fixed_cstr::<17>(&self.m_wszAvatorName));
        dst.put_u32_le(self.m_dwRecordNum);
        dst.put_u8(self.m_byRaceSexCode);
        dst.put_u8(self.m_bySlotIndex);
        dst.put_slice(&write_fixed_cstr::<5>(&self.m_szClassCode));
        dst.put_u8(self.m_byLevel);
        dst.put_u32_le(self.m_dwDalant);
        dst.put_u32_le(self.m_dwGold);
        dst.put_u32_le(self.m_dwBaseShape);
        for eq in self.m_EquipKey {
            dst.put_i16_le(eq.zItemIndex);
        }
        dst.put_slice(&self.m_byEquipLv);
        dst.put_u32_le(self.m_dwLastConnTime);
    }

    pub fn from_bytes(b: &[u8]) -> Self {
        let mut equip = [_EQUIPKEY::EMPTY; 8];
        for (i, slot) in equip.iter_mut().enumerate() {
            let off = 41 + i * 2;
            slot.zItemIndex = i16::from_le_bytes([b[off], b[off + 1]]);
        }
        let mut equip_lv = [0u8; 8];
        equip_lv.copy_from_slice(&b[57..65]);
        Self {
            m_wszAvatorName: read_fixed_cstr(&b[0..17]),
            m_dwRecordNum: u32::from_le_bytes([b[17], b[18], b[19], b[20]]),
            m_byRaceSexCode: b[21],
            m_bySlotIndex: b[22],
            m_szClassCode: read_fixed_cstr(&b[23..28]),
            m_byLevel: b[28],
            m_dwDalant: u32::from_le_bytes([b[29], b[30], b[31], b[32]]),
            m_dwGold: u32::from_le_bytes([b[33], b[34], b[35], b[36]]),
            m_dwBaseShape: u32::from_le_bytes([b[37], b[38], b[39], b[40]]),
            m_EquipKey: equip,
            m_byEquipLv: equip_lv,
            m_dwLastConnTime: u32::from_le_bytes([b[65], b[66], b[67], b[68]]),
        }
    }
}

/// Native: `struct _reged_char_result_zone` (`[1, 9]` S→C, `221B` payload) @ `.h:36283-36289`
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _reged_char_result_zone {
    pub byRetCode: u8,
    pub byCharNum: u8,
    pub iLockType: [i32; 3],
    pub RegedList: [_REGED_AVATOR_DB; 3],
}

impl _reged_char_result_zone {
    pub const TYPE0: u8 = 1;
    pub const TYPE1: u8 = 9;
    pub const PAYLOAD_LEN: usize = 221; // 1 + 1 + 12 + (3 * 69)

    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u8(self.byRetCode);
        buf.put_u8(self.byCharNum);
        for lock in self.iLockType {
            buf.put_i32_le(lock);
        }
        for av in &self.RegedList {
            av.write_into(&mut buf);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        let iLockType = [
            i32::from_le_bytes([p[2], p[3], p[4], p[5]]),
            i32::from_le_bytes([p[6], p[7], p[8], p[9]]),
            i32::from_le_bytes([p[10], p[11], p[12], p[13]]),
        ];
        let RegedList = [
            _REGED_AVATOR_DB::from_bytes(&p[14..83]),
            _REGED_AVATOR_DB::from_bytes(&p[83..152]),
            _REGED_AVATOR_DB::from_bytes(&p[152..221]),
        ];
        Ok(Self {
            byRetCode: p[0],
            byCharNum: p[1],
            iLockType,
            RegedList,
        })
    }
}

/// Native: `struct _sel_char_request_zone` (`[1, 14]` C→S, `1B` payload) @ `.h:35987-35992`
/// Handled by `CNetworkEX::SelCharRequest` @ `0x1401668A0` (RVA `0x1668A0`, `.c:197566-197613`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _sel_char_request_zone {
    pub bySlotIndex: u8,
}

impl _sel_char_request_zone {
    pub const TYPE0: u8 = 1;
    pub const TYPE1: u8 = 14;
    pub const PAYLOAD_LEN: usize = 1;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self { bySlotIndex: p[0] })
    }

    pub fn encode(self) -> RfFrame {
        RfFrame::new(Self::TYPE0, Self::TYPE1, vec![self.bySlotIndex])
    }
}

/// Native: `struct _sel_char_result_zone` (`[1, 15]` S→C, `14B` payload) @ `.h:36973-36980`
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _sel_char_result_zone {
    pub byRetCode: u8,
    pub bySlotIndex: u8,
    pub dwWorldSerial: u32,
    pub dwDalant: u32,
    pub dwGold: u32,
}

impl _sel_char_result_zone {
    pub const TYPE0: u8 = 1;
    pub const TYPE1: u8 = 15;
    pub const PAYLOAD_LEN: usize = 14;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u8(self.byRetCode);
        buf.put_u8(self.bySlotIndex);
        buf.put_u32_le(self.dwWorldSerial);
        buf.put_u32_le(self.dwDalant);
        buf.put_u32_le(self.dwGold);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            byRetCode: p[0],
            bySlotIndex: p[1],
            dwWorldSerial: u32::from_le_bytes([p[2], p[3], p[4], p[5]]),
            dwDalant: u32::from_le_bytes([p[6], p[7], p[8], p[9]]),
            dwGold: u32::from_le_bytes([p[10], p[11], p[12], p[13]]),
        })
    }
}

/// Native: `struct _moveout_user_request_zone` (`[1, 6]` C->S, `1B`) @ `.h:35763-35768`
/// Handled by `CNetworkEX::MoveLobbyRequest` @ `0x140166AB0` (`.c:197614-197639`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _moveout_user_request_zone {
    pub byNextZoneType: u8,
}

impl _moveout_user_request_zone {
    pub const TYPE0: u8 = 1;
    pub const TYPE1: u8 = 6;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        Ok(Self {
            byNextZoneType: p.first().copied().unwrap_or(0),
        })
    }

    pub fn encode(self) -> RfFrame {
        RfFrame::new(Self::TYPE0, Self::TYPE1, vec![self.byNextZoneType])
    }
}

/// Native: `struct _moveout_user_result_zone` (`[1, 7]` S->C, `11B`) @ `.h:41442-41448`
/// `::size()` @ `0x1400D4C40` (`11`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _moveout_user_result_zone {
    pub byRetCode: u8,
    pub dwIP: [u8; 4],
    pub wPort: u16,
    pub dwZoneMasterKey: u32,
}

impl _moveout_user_result_zone {
    pub const TYPE0: u8 = 1;
    pub const TYPE1: u8 = 7;
    pub const PAYLOAD_LEN: usize = 11;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u8(self.byRetCode);
        buf.put_slice(&self.dwIP);
        buf.put_u16_le(self.wPort);
        buf.put_u32_le(self.dwZoneMasterKey);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            byRetCode: p[0],
            dwIP: [p[1], p[2], p[3], p[4]],
            wPort: u16::from_le_bytes([p[5], p[6]]),
            dwZoneMasterKey: u32::from_le_bytes([p[7], p[8], p[9], p[10]]),
        })
    }
}

/// Native: `struct _add_char_request_zone` (`[1, 10]` C->S, `28B`) @ `.h:41098-41107`
/// Handled by `CNetworkEX::AddCharRequest` @ `0x1401664C0` (`.c:197454-197528`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _add_char_request_zone {
    pub bySlotIndex: u8,
    pub wszCharName: String,
    pub byRaceSexCode: u8,
    pub szClassCode: String,
    pub dwBaseShape: u32,
}

impl _add_char_request_zone {
    pub const TYPE0: u8 = 1;
    pub const TYPE1: u8 = 10;
    pub const PAYLOAD_LEN: usize = 28;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            bySlotIndex: p[0],
            wszCharName: read_fixed_cstr(&p[1..18]),
            byRaceSexCode: p[18],
            szClassCode: read_fixed_cstr(&p[19..24]),
            dwBaseShape: u32::from_le_bytes([p[24], p[25], p[26], p[27]]),
        })
    }

    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u8(self.bySlotIndex);
        buf.put_slice(&write_fixed_cstr::<17>(&self.wszCharName));
        buf.put_u8(self.byRaceSexCode);
        buf.put_slice(&write_fixed_cstr::<5>(&self.szClassCode));
        buf.put_u32_le(self.dwBaseShape);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _add_char_result_zone` (`[1, 11]` S->C, `2B`) @ `.h:30123-30129`
/// Sent by `CUserDB::Insert_Char_Complete` @ `0x1400CA3A0`.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _add_char_result_zone {
    pub byRetCode: u8,
    pub byAddSlotIndex: u8,
}

impl _add_char_result_zone {
    pub const TYPE0: u8 = 1;
    pub const TYPE1: u8 = 11;
    pub const PAYLOAD_LEN: usize = 2;

    pub fn encode(self) -> RfFrame {
        RfFrame::new(Self::TYPE0, Self::TYPE1, vec![self.byRetCode, self.byAddSlotIndex])
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self { byRetCode: p[0], byAddSlotIndex: p[1] })
    }
}

/// Native: `struct _del_char_request_zone` (`[1, 12]` C->S, `1B`) @ `.h:37374-37379`
/// Handled by `CNetworkEX::DelCharRequest` @ `0x140166710`.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _del_char_request_zone {
    pub bySlotIndex: u8,
}

impl _del_char_request_zone {
    pub const TYPE0: u8 = 1;
    pub const TYPE1: u8 = 12;
    pub const PAYLOAD_LEN: usize = 1;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self { bySlotIndex: p[0] })
    }

    pub fn encode(self) -> RfFrame {
        RfFrame::new(Self::TYPE0, Self::TYPE1, vec![self.bySlotIndex])
    }
}

/// Native: `struct _del_char_result_zone` (`[1, 13]` S->C, `2B`) @ `.h:40705-40711`
/// Sent by `CUserDB::Delete_Char_Complete` @ `0x1400CA730`.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _del_char_result_zone {
    pub byRetCode: u8,
    pub bySlotIndex: u8,
}

impl _del_char_result_zone {
    pub const TYPE0: u8 = 1;
    pub const TYPE1: u8 = 13;
    pub const PAYLOAD_LEN: usize = 2;

    pub fn encode(self) -> RfFrame {
        RfFrame::new(Self::TYPE0, Self::TYPE1, vec![self.byRetCode, self.bySlotIndex])
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self { byRetCode: p[0], bySlotIndex: p[1] })
    }
}

/// Native: `struct _not_arranged_char_inform_zocl` (`[1, 21]` S->C, `1 + 69 * byCharNum` B) @ `.h:33925-33931`
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _not_arranged_char_inform_zocl {
    pub raw_entries: Vec<[u8; 69]>,
}

impl _not_arranged_char_inform_zocl {
    pub const TYPE0: u8 = 1;
    pub const TYPE1: u8 = 21;

    pub fn encode(&self) -> RfFrame {
        let count = self.raw_entries.len().min(50);
        let mut buf = BytesMut::with_capacity(1 + count * 69);
        buf.put_u8(count as u8);
        for row in self.raw_entries.iter().take(count) {
            buf.put_slice(row);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _uilock_init_request_clzo` (`[13, 127]` C->S, `44B`) @ `.h:40925-40933`
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _uilock_init_request_clzo {
    pub uszUILockPW: String,
    pub uszUILockPW_Confirm: String,
    pub byUILock_HintIndex: u8,
    pub uszUILock_HintAnswer: String,
}

impl _uilock_init_request_clzo {
    pub const TYPE0: u8 = 13;
    pub const TYPE1: u8 = 127;
    pub const PAYLOAD_LEN: usize = 44;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            uszUILockPW: read_fixed_cstr(&p[0..13]),
            uszUILockPW_Confirm: read_fixed_cstr(&p[13..26]),
            byUILock_HintIndex: p[26],
            uszUILock_HintAnswer: read_fixed_cstr(&p[27..44]),
        })
    }

    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_slice(&write_fixed_cstr::<13>(&self.uszUILockPW));
        buf.put_slice(&write_fixed_cstr::<13>(&self.uszUILockPW_Confirm));
        buf.put_u8(self.byUILock_HintIndex);
        buf.put_slice(&write_fixed_cstr::<17>(&self.uszUILock_HintAnswer));
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _uilock_init_result_zocl` (`[13, 128]` S->C, `2B`) @ `.h:33678-33684`
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _uilock_init_result_zocl {
    pub byRet: u8,
    pub byUILock_HintIndex: u8,
}

impl _uilock_init_result_zocl {
    pub const TYPE0: u8 = 13;
    pub const TYPE1: u8 = 128;

    pub fn encode(self) -> RfFrame {
        RfFrame::new(Self::TYPE0, Self::TYPE1, vec![self.byRet, self.byUILock_HintIndex])
    }
}

/// Native: `struct _uilock_user_certify_request_clzo` (`[13, 129]` C->S, `13B`) @ `.h:41108-41113`
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _uilock_user_certify_request_clzo {
    pub szUILockPW: String,
}

impl _uilock_user_certify_request_clzo {
    pub const TYPE0: u8 = 13;
    pub const TYPE1: u8 = 129;
    pub const PAYLOAD_LEN: usize = 13;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self { szUILockPW: read_fixed_cstr(&p[0..13]) })
    }

    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_slice(&write_fixed_cstr::<13>(&self.szUILockPW));
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _uilock_user_certify_result_zocl` (`[13, 130]` S->C, `2B`) @ `.h:36382-36388`
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _uilock_user_certify_result_zocl {
    pub byRet: u8,
    pub byFailCount: u8,
}

impl _uilock_user_certify_result_zocl {
    pub const TYPE0: u8 = 13;
    pub const TYPE1: u8 = 130;

    pub fn encode(self) -> RfFrame {
        RfFrame::new(Self::TYPE0, Self::TYPE1, vec![self.byRet, self.byFailCount])
    }
}

/// Native: `struct _uilock_update_info_request_clzo` (`[13, 131]` C->S, `57B`) @ `.h:34915-34924`
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _uilock_update_info_request_clzo {
    pub uszUILockPW_Old: String,
    pub uszUILockPW: String,
    pub uszUILockPW_Confirm: String,
    pub byHintIndex: u8,
    pub uszHintAnswer: String,
}

impl _uilock_update_info_request_clzo {
    pub const TYPE0: u8 = 13;
    pub const TYPE1: u8 = 131;
    pub const PAYLOAD_LEN: usize = 57;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            uszUILockPW_Old: read_fixed_cstr(&p[0..13]),
            uszUILockPW: read_fixed_cstr(&p[13..26]),
            uszUILockPW_Confirm: read_fixed_cstr(&p[26..39]),
            byHintIndex: p[39],
            uszHintAnswer: read_fixed_cstr(&p[40..57]),
        })
    }
}

/// Native: `struct _uilock_update_info_result_zocl` (`[13, 132]` S->C, `1B`) @ `.h:38083-38088`
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _uilock_update_info_result_zocl {
    pub byRet: u8,
}

impl _uilock_update_info_result_zocl {
    pub const TYPE0: u8 = 13;
    pub const TYPE1: u8 = 132;

    pub fn encode(self) -> RfFrame {
        RfFrame::new(Self::TYPE0, Self::TYPE1, vec![self.byRet])
    }
}

/// Native: `struct _uilock_inform_request_zocl` (`[13, 133]` S->C, `4B`) @ `.h:34950-34958`
/// Sent by `CUserDB::SendMsg_Inform_UILock` @ `0x1400D0740`.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _uilock_inform_request_zocl {
    pub byInformType: u8,
    pub byFailCount: u8,
    pub byHintIndex: u8,
    pub byFindPassFailCount: u8,
}

impl _uilock_inform_request_zocl {
    pub const TYPE0: u8 = 13;
    pub const TYPE1: u8 = 133;

    pub fn encode(self) -> RfFrame {
        RfFrame::new(
            Self::TYPE0,
            Self::TYPE1,
            vec![self.byInformType, self.byFailCount, self.byHintIndex, self.byFindPassFailCount],
        )
    }
}

/// Native: `struct _uilock_find_pw_request_clzo` (`[13, 134]` C->S, `17B`) @ `.h:38710-38715`
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _uilock_find_pw_request_clzo {
    pub uszHintAnswer: String,
}

impl _uilock_find_pw_request_clzo {
    pub const TYPE0: u8 = 13;
    pub const TYPE1: u8 = 134;
    pub const PAYLOAD_LEN: usize = 17;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self { uszHintAnswer: read_fixed_cstr(&p[0..17]) })
    }
}

/// Native: `struct _uilock_find_pw_result_zocl` (`[13, 135]` S->C, `15B`) @ `.h:42283-42290`
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _uilock_find_pw_result_zocl {
    pub byRet: u8,
    pub byFindPassFailCount: u8,
    pub uszUILockPW: String,
}

impl _uilock_find_pw_result_zocl {
    pub const TYPE0: u8 = 13;
    pub const TYPE1: u8 = 135;
    pub const PAYLOAD_LEN: usize = 15;

    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u8(self.byRet);
        buf.put_u8(self.byFindPassFailCount);
        buf.put_slice(&write_fixed_cstr::<13>(&self.uszUILockPW));
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _billing_inform_zocl` (`[29, 2]` S->C, `23B`) @ `CUserDB::SendMsg_BillingInfo` (`0x1400D0350`)
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _billing_inform_zocl {
    pub iType: i16,
    pub byPaymentType: u8,
    pub lRemainMin: i32,
    pub stEndDate: _SYSTEMTIME,
}

impl _billing_inform_zocl {
    pub const TYPE0: u8 = 29;
    pub const TYPE1: u8 = 2;
    pub const PAYLOAD_LEN: usize = 23;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_i16_le(self.iType);
        buf.put_u8(self.byPaymentType);
        buf.put_i32_le(self.lRemainMin);
        buf.put_slice(&self.stEndDate.to_bytes());
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// Native: `struct _base_download_result_zocl::_list_equip` (`sizeof == 12`) @ `.h:40549-40556`
/// Logged in `docs/SYMBOL_CONCORDANCE.md` (`_base_download_result_zocl_list_equip`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _base_download_result_zocl_list_equip {
    pub sTableCode: i8,
    pub wItemIndex: u16,
    pub dwUptInfo: u32,
    pub byCsMethod: u8,
    pub dwT: u32,
}

impl Default for _base_download_result_zocl_list_equip {
    fn default() -> Self {
        Self {
            sTableCode: -1,
            wItemIndex: u16::MAX,
            dwUptInfo: u32::MAX,
            byCsMethod: 0,
            dwT: 0,
        }
    }
}

impl _base_download_result_zocl_list_equip {
    pub const SIZE: usize = 12;

    pub fn write_into(self, dst: &mut BytesMut) {
        dst.put_i8(self.sTableCode);
        dst.put_u16_le(self.wItemIndex);
        dst.put_u32_le(self.dwUptInfo);
        dst.put_u8(self.byCsMethod);
        dst.put_u32_le(self.dwT);
    }

    pub fn from_bytes(b: &[u8]) -> Self {
        Self {
            sTableCode: b[0] as i8,
            wItemIndex: u16::from_le_bytes([b[1], b[2]]),
            dwUptInfo: u32::from_le_bytes([b[3], b[4], b[5], b[6]]),
            byCsMethod: b[7],
            dwT: u32::from_le_bytes([b[8], b[9], b[10], b[11]]),
        }
    }
}

/// Native: `struct _base_download_result_zocl::_list_embellish` (`sizeof == 11`) @ `.h:40559-40567`
/// Logged in `docs/SYMBOL_CONCORDANCE.md` (`_base_download_result_zocl_list_embellish`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _base_download_result_zocl_list_embellish {
    pub sTableCode: i8,
    pub wItemIndex: u16,
    pub wNum: u16,
    pub sClientIndex: i8,
    pub byCsMethod: u8,
    pub dwT: u32,
}

impl Default for _base_download_result_zocl_list_embellish {
    fn default() -> Self {
        Self {
            sTableCode: -1,
            wItemIndex: u16::MAX,
            wNum: 0,
            sClientIndex: -1,
            byCsMethod: 0,
            dwT: 0,
        }
    }
}

impl _base_download_result_zocl_list_embellish {
    pub const SIZE: usize = 11;

    pub fn write_into(self, dst: &mut BytesMut) {
        dst.put_i8(self.sTableCode);
        dst.put_u16_le(self.wItemIndex);
        dst.put_u16_le(self.wNum);
        dst.put_i8(self.sClientIndex);
        dst.put_u8(self.byCsMethod);
        dst.put_u32_le(self.dwT);
    }

    pub fn from_bytes(b: &[u8]) -> Self {
        Self {
            sTableCode: b[0] as i8,
            wItemIndex: u16::from_le_bytes([b[1], b[2]]),
            wNum: u16::from_le_bytes([b[3], b[4]]),
            sClientIndex: b[5] as i8,
            byCsMethod: b[6],
            dwT: u32::from_le_bytes([b[7], b[8], b[9], b[10]]),
        }
    }
}

/// Native: `struct _base_download_result_zocl` (`[3, 4]` S→C, `274B` payload) @ `.h:40570-40601`
/// Verified critical offsets:
/// - `dwHP/dwSP/dwFP` @ `13..25`
/// - `byPlusKey` @ `54`, `wXorKey` @ `55..57`
/// - `dwMaxHP/dwMaxSP/dwMaxFP` @ `57..69`
/// - `wMapIndex` @ `69..71`, `fPos[3]` @ `71..83`
/// - `EquipList[8]` @ `83..179`, `EmbellishList[7]` @ `179..256`
/// - `dwMaxDP/dwDP` @ `265..273`, `byHonorGuildRank` @ `273`
#[derive(Debug, Clone, PartialEq)]
pub struct _base_download_result_zocl {
    pub byRetCode: u8,
    pub wZoneIndex: u16,
    pub dwExpRate: u32,
    pub wClassHistory: [u16; 3],
    pub dwHP: u32,
    pub dwSP: u32,
    pub dwFP: u32,
    pub dPvpPoint: f64,
    pub dPvpCashBag: f64,
    pub dPvpTempCash: f64,
    pub dwPvpRank: u32,
    pub byPvpClass: u8,
    pub byPlusKey: u8,
    pub wXorKey: u16,
    pub dwMaxHP: u32,
    pub dwMaxSP: u32,
    pub dwMaxFP: u32,
    pub wMapIndex: u16,
    pub fPos: [f32; 3],
    pub EquipList: [_base_download_result_zocl_list_equip; 8],
    pub EmbellishList: [_base_download_result_zocl_list_embellish; 7],
    pub byHolyMasterState: u8,
    pub dwGuildSerial: u32,
    pub byGuildGrade: u8,
    pub byEffectValue: [u8; 2],
    pub byUseTrunkSlotNum: u8,
    pub dwMaxDP: u32,
    pub dwDP: u32,
    pub byHonorGuildRank: u8,
}

impl Default for _base_download_result_zocl {
    fn default() -> Self {
        Self {
            byRetCode: 0,
            wZoneIndex: 0,
            dwExpRate: 0,
            wClassHistory: [u16::MAX; 3],
            dwHP: 100,
            dwSP: 100,
            dwFP: 100,
            dPvpPoint: 0.0,
            dPvpCashBag: 0.0,
            dPvpTempCash: 0.0,
            dwPvpRank: 0,
            byPvpClass: 0,
            byPlusKey: 0,
            wXorKey: 0,
            dwMaxHP: 100,
            dwMaxSP: 100,
            dwMaxFP: 100,
            wMapIndex: 0,
            fPos: [0.0; 3],
            EquipList: [_base_download_result_zocl_list_equip::default(); 8],
            EmbellishList: [_base_download_result_zocl_list_embellish::default(); 7],
            byHolyMasterState: 0,
            dwGuildSerial: u32::MAX,
            byGuildGrade: 0xFF,
            byEffectValue: [0; 2],
            byUseTrunkSlotNum: 0,
            dwMaxDP: 0,
            dwDP: 0,
            byHonorGuildRank: 0xFF,
        }
    }
}

impl _base_download_result_zocl {
    pub const TYPE0: u8 = 3;
    pub const TYPE1: u8 = 4;
    pub const PAYLOAD_LEN: usize = 274;

    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u8(self.byRetCode);
        buf.put_u16_le(self.wZoneIndex);
        buf.put_u32_le(self.dwExpRate);
        for ch in self.wClassHistory {
            buf.put_u16_le(ch);
        }
        buf.put_u32_le(self.dwHP);
        buf.put_u32_le(self.dwSP);
        buf.put_u32_le(self.dwFP);
        buf.put_f64_le(self.dPvpPoint);
        buf.put_f64_le(self.dPvpCashBag);
        buf.put_f64_le(self.dPvpTempCash);
        buf.put_u32_le(self.dwPvpRank);
        buf.put_u8(self.byPvpClass);
        buf.put_u8(self.byPlusKey);
        buf.put_u16_le(self.wXorKey);
        buf.put_u32_le(self.dwMaxHP);
        buf.put_u32_le(self.dwMaxSP);
        buf.put_u32_le(self.dwMaxFP);
        buf.put_u16_le(self.wMapIndex);
        for f in self.fPos {
            buf.put_f32_le(f);
        }
        for eq in self.EquipList {
            eq.write_into(&mut buf);
        }
        for em in self.EmbellishList {
            em.write_into(&mut buf);
        }
        buf.put_u8(self.byHolyMasterState);
        buf.put_u32_le(self.dwGuildSerial);
        buf.put_u8(self.byGuildGrade);
        buf.put_slice(&self.byEffectValue);
        buf.put_u8(self.byUseTrunkSlotNum);
        buf.put_u32_le(self.dwMaxDP);
        buf.put_u32_le(self.dwDP);
        buf.put_u8(self.byHonorGuildRank);
        debug_assert_eq!(buf.len(), Self::PAYLOAD_LEN);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        let mut EquipList = [_base_download_result_zocl_list_equip::default(); 8];
        for (i, slot) in EquipList.iter_mut().enumerate() {
            let off = 83 + i * 12;
            *slot = _base_download_result_zocl_list_equip::from_bytes(&p[off..off + 12]);
        }
        let mut EmbellishList = [_base_download_result_zocl_list_embellish::default(); 7];
        for (i, slot) in EmbellishList.iter_mut().enumerate() {
            let off = 179 + i * 11;
            *slot = _base_download_result_zocl_list_embellish::from_bytes(&p[off..off + 11]);
        }
        Ok(Self {
            byRetCode: p[0],
            wZoneIndex: u16::from_le_bytes([p[1], p[2]]),
            dwExpRate: u32::from_le_bytes([p[3], p[4], p[5], p[6]]),
            wClassHistory: [
                u16::from_le_bytes([p[7], p[8]]),
                u16::from_le_bytes([p[9], p[10]]),
                u16::from_le_bytes([p[11], p[12]]),
            ],
            dwHP: u32::from_le_bytes([p[13], p[14], p[15], p[16]]),
            dwSP: u32::from_le_bytes([p[17], p[18], p[19], p[20]]),
            dwFP: u32::from_le_bytes([p[21], p[22], p[23], p[24]]),
            dPvpPoint: f64::from_le_bytes(p[25..33].try_into().unwrap_or([0; 8])),
            dPvpCashBag: f64::from_le_bytes(p[33..41].try_into().unwrap_or([0; 8])),
            dPvpTempCash: f64::from_le_bytes(p[41..49].try_into().unwrap_or([0; 8])),
            dwPvpRank: u32::from_le_bytes([p[49], p[50], p[51], p[52]]),
            byPvpClass: p[53],
            byPlusKey: p[54],
            wXorKey: u16::from_le_bytes([p[55], p[56]]),
            dwMaxHP: u32::from_le_bytes([p[57], p[58], p[59], p[60]]),
            dwMaxSP: u32::from_le_bytes([p[61], p[62], p[63], p[64]]),
            dwMaxFP: u32::from_le_bytes([p[65], p[66], p[67], p[68]]),
            wMapIndex: u16::from_le_bytes([p[69], p[70]]),
            fPos: [
                f32::from_le_bytes([p[71], p[72], p[73], p[74]]),
                f32::from_le_bytes([p[75], p[76], p[77], p[78]]),
                f32::from_le_bytes([p[79], p[80], p[81], p[82]]),
            ],
            EquipList,
            EmbellishList,
            byHolyMasterState: p[256],
            dwGuildSerial: u32::from_le_bytes([p[257], p[258], p[259], p[260]]),
            byGuildGrade: p[261],
            byEffectValue: [p[262], p[263]],
            byUseTrunkSlotNum: p[264],
            dwMaxDP: u32::from_le_bytes([p[265], p[266], p[267], p[268]]),
            dwDP: u32::from_le_bytes([p[269], p[270], p[271], p[272]]),
            byHonorGuildRank: p[273],
        })
    }
}

/// Native: `struct _new_pos_start_request_clzo` (`[3, 1]` C→S, `1B` payload) @ `.h:105037-105042`
/// Handled by `CNetworkEX::NewPosStartRequest` @ `0x140160050` (RVA `0x160050`, `.c:193815-193850`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _new_pos_start_request_clzo {
    pub byMapInMode: u8,
}

impl _new_pos_start_request_clzo {
    pub const TYPE0: u8 = 3;
    pub const TYPE1: u8 = 1;
    pub const PAYLOAD_LEN: usize = 1;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self { byMapInMode: p[0] })
    }

    pub fn encode(self) -> RfFrame {
        RfFrame::new(Self::TYPE0, Self::TYPE1, vec![self.byMapInMode])
    }
}

/// Native: `struct _new_pos_start_result_zocl` (`[3, 2]` S→C, `1B` payload) @ `.h:106947-106952`
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _new_pos_start_result_zocl {
    pub byMapInMode: u8,
}

impl _new_pos_start_result_zocl {
    pub const TYPE0: u8 = 3;
    pub const TYPE1: u8 = 2;
    pub const PAYLOAD_LEN: usize = 1;

    pub fn encode(self) -> RfFrame {
        RfFrame::new(Self::TYPE0, Self::TYPE1, vec![self.byMapInMode])
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self { byMapInMode: p[0] })
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::{DEFAULT_CLIENT_VER_CHECK_KEY, PROTOCOL_VER_DEFAULT_415};

    #[test]
    fn enter_world_request_is_exact_58b_payload_62b_inner_frame() {
        let pkt = _enter_world_request_zone {
            dwAccountSerial: 42,
            dwMasterKey: [1, 2, 3, 4],
            bFullMode: true,
            dwProtocolVer: PROTOCOL_VER_DEFAULT_415,
            szClientVerCheckKey: DEFAULT_CLIENT_VER_CHECK_KEY.to_string(),
        };
        let frame = pkt.encode();
        assert_eq!(frame.payload.len(), 58);
        assert_eq!(frame.inner_wire_len(), 62);
        assert_eq!(_enter_world_request_zone::decode(&frame.payload).unwrap(), pkt);
    }

    #[test]
    fn reged_char_and_base_download_match_exact_native_offsets() {
        let mut reg = _reged_char_result_zone {
            byRetCode: 0,
            byCharNum: 1,
            iLockType: [0, 0, 0],
            RegedList: Default::default(),
        };
        reg.RegedList[0].m_wszAvatorName = "Nyx".to_string();
        reg.RegedList[0].m_bySlotIndex = 0;
        reg.RegedList[0].m_szClassCode = "BWB0".to_string();
        reg.RegedList[0].m_byLevel = 65;

        let reg_frame = reg.encode();
        assert_eq!(reg_frame.payload.len(), 221);
        assert_eq!(_reged_char_result_zone::decode(&reg_frame.payload).unwrap(), reg);

        let base = _base_download_result_zocl {
            byPlusKey: 0x5A,
            wXorKey: 0xBEEF,
            wMapIndex: 4,
            fPos: [120.5, 34.0, -88.25],
            dwMaxDP: 3500,
            dwDP: 3500,
            ..Default::default()
        };
        let base_frame = base.encode();
        assert_eq!(base_frame.payload.len(), 274);
        assert_eq!(base_frame.payload[54], 0x5A);
        assert_eq!(
            u16::from_le_bytes([base_frame.payload[55], base_frame.payload[56]]),
            0xBEEF
        );
        assert_eq!(
            _base_download_result_zocl::decode(&base_frame.payload).unwrap(),
            base
        );
    }

    #[test]
    fn char_create_delete_lobby_moveout_and_uilock_roundtrip_exact_bytes() {
        let add_req = _add_char_request_zone {
            bySlotIndex: 1,
            wszCharName: "ArchonNyx".to_string(),
            byRaceSexCode: 4,
            szClassCode: "AWB0".to_string(),
            dwBaseShape: 0x0001_0203,
        };
        let add_f = add_req.encode();
        assert_eq!((add_f.type0, add_f.type1, add_f.payload.len()), (1, 10, 28));
        assert_eq!(_add_char_request_zone::decode(&add_f.payload).unwrap(), add_req);

        let del_req = _del_char_request_zone { bySlotIndex: 1 };
        let del_f = del_req.encode();
        assert_eq!((del_f.type0, del_f.type1, del_f.payload.len()), (1, 12, 1));
        assert_eq!(_del_char_request_zone::decode(&del_f.payload).unwrap(), del_req);

        let mo_res = _moveout_user_result_zone {
            byRetCode: 0,
            dwIP: [127, 0, 0, 1],
            wPort: 27780,
            dwZoneMasterKey: 0,
        };
        let mo_f = mo_res.encode();
        assert_eq!((mo_f.type0, mo_f.type1, mo_f.payload.len()), (1, 7, 11));
        assert_eq!(_moveout_user_result_zone::decode(&mo_f.payload).unwrap(), mo_res);

        let ui_init = _uilock_init_request_clzo {
            uszUILockPW: "1234".to_string(),
            uszUILockPW_Confirm: "1234".to_string(),
            byUILock_HintIndex: 1,
            uszUILock_HintAnswer: "Novus".to_string(),
        };
        let ui_init_f = ui_init.encode();
        assert_eq!((ui_init_f.type0, ui_init_f.type1, ui_init_f.payload.len()), (13, 127, 44));
        assert_eq!(_uilock_init_request_clzo::decode(&ui_init_f.payload).unwrap(), ui_init);

        let ui_cert = _uilock_user_certify_request_clzo { szUILockPW: "1234".to_string() };
        let ui_cert_f = ui_cert.encode();
        assert_eq!((ui_cert_f.type0, ui_cert_f.type1, ui_cert_f.payload.len()), (13, 129, 13));
        assert_eq!(_uilock_user_certify_request_clzo::decode(&ui_cert_f.payload).unwrap(), ui_cert);
        assert_eq!((_uilock_update_info_request_clzo::TYPE0, _uilock_update_info_request_clzo::TYPE1), (13, 131));
        assert_eq!((_uilock_find_pw_request_clzo::TYPE0, _uilock_find_pw_request_clzo::TYPE1), (13, 134));

        let ui_inf = _uilock_inform_request_zocl {
            byInformType: 2,
            byFailCount: 0,
            byHintIndex: 1,
            byFindPassFailCount: 0,
        }
        .encode();
        assert_eq!((ui_inf.type0, ui_inf.type1, ui_inf.payload.len()), (13, 133, 4));
        assert_eq!(_billing_inform_zocl::default().encode().payload.len(), 23);
    }
}
