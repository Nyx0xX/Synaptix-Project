//! Milestone 8 (`M8`) Native AoP 4.15 `#pragma pack(1)` wire codecs for:
//! - **Chip War / Holy Stone / Holy Keeper:** `[25, 1/2/3/11/14/19]`, `[3, 209..212]`, `[4, 166..167]`, `[5, 151]`
//! - **Mining & Ore Cutting:** `[14, 1/2/3/4/6/9/10/11/12/13]`
//! - **Patriarch Election & Tax:** `[13, 114/119/121]`, `[56, 4]`
//! - **Nuclear Bomb:** `[60, 1..=8]`
//!
//! Verified 1:1 against `ZoneServer_Regular_1_0_x64 (Default).exe` (`ImageBase = 0x140000000`).

#![allow(non_snake_case, non_camel_case_types)]

use bytes::{BufMut, BytesMut};

use crate::frame::RfFrame;
use crate::stat_uncap::_attack_dam_list_t_32;
use crate::{ProtocolError, Result};

/// Native object IDs for Chip War world entities.
/// `CMainThread::ObjectInit` (`.c:209048`, `.c:209073`): stone 5, keeper 6, trap 7.
pub const OBJ_ID_STONE: u8 = 5;
pub const OBJ_ID_KEEPER: u8 = 6;

/// Signed `i8` minor opcodes cast to wire `u8` for Holy Stone & Holy Keeper packets.
pub const SUB_STONE_CREATE: u8 = (-45i8) as u8; // 211
pub const SUB_STONE_DESTROY: u8 = (-47i8) as u8; // 209
pub const SUB_STONE_FIXPOS: u8 = (-90i8) as u8; // 166
pub const SUB_KEEPER_CREATE: u8 = (-44i8) as u8; // 212
pub const SUB_KEEPER_DESTROY: u8 = (-46i8) as u8; // 210
pub const SUB_KEEPER_FIXPOS: u8 = (-89i8) as u8; // 167
pub const SUB_KEEPER_ATTACK: u8 = (-105i8) as u8; // 151

#[inline]
fn read_u8(b: &[u8], off: &mut usize) -> Result<u8> {
    let v = *b.get(*off).ok_or(ProtocolError::TruncatedFrame {
        expected: *off + 1,
        actual: b.len(),
    })?;
    *off += 1;
    Ok(v)
}

#[inline]
fn read_u16(b: &[u8], off: &mut usize) -> Result<u16> {
    let sl = b
        .get(*off..*off + 2)
        .ok_or(ProtocolError::TruncatedFrame {
            expected: *off + 2,
            actual: b.len(),
        })?;
    *off += 2;
    Ok(u16::from_le_bytes([sl[0], sl[1]]))
}

#[inline]
fn read_u32(b: &[u8], off: &mut usize) -> Result<u32> {
    let sl = b
        .get(*off..*off + 4)
        .ok_or(ProtocolError::TruncatedFrame {
            expected: *off + 4,
            actual: b.len(),
        })?;
    *off += 4;
    Ok(u32::from_le_bytes([sl[0], sl[1], sl[2], sl[3]]))
}

#[inline]
fn read_f32(b: &[u8], off: &mut usize) -> Result<f32> {
    Ok(f32::from_bits(read_u32(b, off)?))
}

#[inline]
fn write_fixed_cstr(buf: &mut BytesMut, s: &str, width: usize) {
    let bytes = s.as_bytes();
    let copy_len = bytes.len().min(width.saturating_sub(1));
    buf.put_slice(&bytes[..copy_len]);
    for _ in copy_len..width {
        buf.put_u8(0);
    }
}

// ============================================================================
// 1. Chip War / Holy Stone / Holy Keeper (`[25, *]`, `[3, 209..212]`, `[4, 166..167]`, `[5, 151]`)
// ============================================================================

/// Native: `_stone_enter_inform_zocl` (`[25, 1]` S→C, `9B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _stone_enter_inform_zocl {
    pub bNow: bool,
    pub wTotalSecTime: u16,
    pub zHurrySecTime: i16,
    pub zExitSecTime: i16,
    pub wElapseTime: u16,
}

impl _stone_enter_inform_zocl {
    pub const WIRE_SIZE: usize = 9;
    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::WIRE_SIZE);
        buf.put_u8(u8::from(self.bNow));
        buf.put_u16_le(self.wTotalSecTime);
        buf.put_i16_le(self.zHurrySecTime);
        buf.put_i16_le(self.zExitSecTime);
        buf.put_u16_le(self.wElapseTime);
        RfFrame::new(25, 1, buf.to_vec())
    }
}

/// Native: `_stone_exit_inform_zocl` (`[25, 2]` S→C, `1B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _stone_exit_inform_zocl {
    pub byMasterRace: u8,
}

impl _stone_exit_inform_zocl {
    pub const WIRE_SIZE: usize = 1;
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(25, 2, vec![self.byMasterRace])
    }
}

/// Native: `_keeper_enter_inform_zocl` (`[25, 3]` S→C, `10B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _keeper_enter_inform_zocl {
    pub bNow: bool,
    pub wTotalSecTime: u16,
    pub zHurrySecTime: i16,
    pub zExitSecTime: i16,
    pub byMasterRace: u8,
    pub bChaos: bool,
    pub byAttackAbleType: u8,
}

impl _keeper_enter_inform_zocl {
    pub const WIRE_SIZE: usize = 10;
    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::WIRE_SIZE);
        buf.put_u8(u8::from(self.bNow));
        buf.put_u16_le(self.wTotalSecTime);
        buf.put_i16_le(self.zHurrySecTime);
        buf.put_i16_le(self.zExitSecTime);
        buf.put_u8(self.byMasterRace);
        buf.put_u8(u8::from(self.bChaos));
        buf.put_u8(self.byAttackAbleType);
        RfFrame::new(25, 3, buf.to_vec())
    }
}

/// Native: `_create_holy_master_zocl` (`[25, 11]` S→C, `28B`).
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _create_holy_master_zocl {
    pub byHolyStoneRaceCode: u8,
    pub byPlayerRaceCode: u8,
    pub wszName: String,
    pub nControlSec: i32,
    pub dwObjSerial: u32,
}

impl _create_holy_master_zocl {
    pub const WIRE_SIZE: usize = 28;
    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::WIRE_SIZE);
        // `strlen + 1` (`.c:266770`).
        let name_len = self.wszName.len().min(16) as u8 + 1;
        buf.put_u8(self.byHolyStoneRaceCode);
        buf.put_u8(self.byPlayerRaceCode);
        buf.put_u8(name_len);
        write_fixed_cstr(&mut buf, &self.wszName, 17);
        buf.put_i32_le(self.nControlSec);
        buf.put_u32_le(self.dwObjSerial);
        RfFrame::new(25, 11, buf.to_vec())
    }
}

/// Native: `_holystone_alter_oper_circle_inform_zocl` (`[25, 14]` S→C, `7B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _holystone_alter_oper_circle_inform_zocl {
    pub dwSerial: u32,
    pub bOper: bool,
    pub wCurHPRate: u16,
}

impl _holystone_alter_oper_circle_inform_zocl {
    pub const WIRE_SIZE: usize = 7;
    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::WIRE_SIZE);
        buf.put_u32_le(self.dwSerial);
        buf.put_u8(u8::from(self.bOper));
        buf.put_u16_le(self.wCurHPRate);
        RfFrame::new(25, 14, buf.to_vec())
    }
}

/// Native: `_notice_end_quest_inform_zocl` (`[25, 19]` S→C, `2B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _notice_end_quest_inform_zocl {
    pub byWinRace: u8,
    pub byLoseRace: u8,
}

impl _notice_end_quest_inform_zocl {
    pub const WIRE_SIZE: usize = 2;
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(25, 19, vec![self.byWinRace, self.byLoseRace])
    }
}

/// Native: `_stone_create_zocl` (`[3, 211]` / `[3, -45]` S→C, `15B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _stone_create_zocl {
    pub wRecIndex: u16,
    pub wIndex: u16,
    pub dwSerial: u32,
    pub zPos: [i16; 3],
    pub byMasterRace: u8,
}

impl _stone_create_zocl {
    pub const WIRE_SIZE: usize = 15;
    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::WIRE_SIZE);
        buf.put_u16_le(self.wRecIndex);
        buf.put_u16_le(self.wIndex);
        buf.put_u32_le(self.dwSerial);
        for v in self.zPos {
            buf.put_i16_le(v);
        }
        buf.put_u8(self.byMasterRace);
        RfFrame::new(3, SUB_STONE_CREATE, buf.to_vec())
    }
}

/// Native: `_stone_destroy_zocl` (`[3, 209]` / `[3, -47]` S→C, `9B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _stone_destroy_zocl {
    pub dwSerial: u32,
    pub byDestroyCode: u8,
    pub dwDestroyerSerial: u32,
}

impl _stone_destroy_zocl {
    pub const WIRE_SIZE: usize = 9;
    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::WIRE_SIZE);
        buf.put_u32_le(self.dwSerial);
        buf.put_u8(self.byDestroyCode);
        buf.put_u32_le(self.dwDestroyerSerial);
        RfFrame::new(3, SUB_STONE_DESTROY, buf.to_vec())
    }
}

/// Native: `_stone_fixpositon_zocl` (`[4, 166]` / `[4, -90]` S→C, `21B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _stone_fixpositon_zocl {
    pub wRecIndex: u16,
    pub wIndex: u16,
    pub dwSerial: u32,
    pub zCur: [i16; 3],
    pub byMasterRace: u8,
    pub bOper: bool,
    pub bChip: bool,
    pub nControlLeftSec: i32,
}

impl _stone_fixpositon_zocl {
    pub const WIRE_SIZE: usize = 21;
    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::WIRE_SIZE);
        buf.put_u16_le(self.wRecIndex);
        buf.put_u16_le(self.wIndex);
        buf.put_u32_le(self.dwSerial);
        for v in self.zCur {
            buf.put_i16_le(v);
        }
        buf.put_u8(self.byMasterRace);
        buf.put_u8(u8::from(self.bOper));
        buf.put_u8(u8::from(self.bChip));
        buf.put_i32_le(self.nControlLeftSec);
        RfFrame::new(4, SUB_STONE_FIXPOS, buf.to_vec())
    }
}

/// Native: `_keeper_create_zocl` (`[3, 212]` / `[3, -44]` S→C, `14B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _keeper_create_zocl {
    pub wRecIndex: u16,
    pub wIndex: u16,
    pub dwSerial: u32,
    pub zPos: [i16; 3],
}

impl _keeper_create_zocl {
    pub const WIRE_SIZE: usize = 14;
    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::WIRE_SIZE);
        buf.put_u16_le(self.wRecIndex);
        buf.put_u16_le(self.wIndex);
        buf.put_u32_le(self.dwSerial);
        for v in self.zPos {
            buf.put_i16_le(v);
        }
        RfFrame::new(3, SUB_KEEPER_CREATE, buf.to_vec())
    }
}

/// Native: `_keeper_destroy_zocl` (`[3, 210]` / `[3, -46]` S→C, `5B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _keeper_destroy_zocl {
    pub dwSerial: u32,
    pub byDestroyCode: u8,
}

impl _keeper_destroy_zocl {
    pub const WIRE_SIZE: usize = 5;
    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::WIRE_SIZE);
        buf.put_u32_le(self.dwSerial);
        buf.put_u8(self.byDestroyCode);
        RfFrame::new(3, SUB_KEEPER_DESTROY, buf.to_vec())
    }
}

/// Native: `_keeper_fixpositon_zocl` (`[4, 167]` / `[4, -89]` S→C, `14B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _keeper_fixpositon_zocl {
    pub wRecIndex: u16,
    pub wIndex: u16,
    pub dwSerial: u32,
    pub zCur: [i16; 3],
}

impl _keeper_fixpositon_zocl {
    pub const WIRE_SIZE: usize = 14;
    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::WIRE_SIZE);
        buf.put_u16_le(self.wRecIndex);
        buf.put_u16_le(self.wIndex);
        buf.put_u32_le(self.dwSerial);
        for v in self.zCur {
            buf.put_i16_le(v);
        }
        RfFrame::new(4, SUB_KEEPER_FIXPOS, buf.to_vec())
    }
}

/// Native: `_attack_keeper_inform_zocl` (`[5, 151]` / `[5, -105]` S→C, `6 + N * 10B`).
///
/// Narrow in `stat_uncap32` too: `Synaptix.dll` does not switch the entry size for it, so the
/// client (`sub_5839B0` -> `sub_582570`) reads 10 byte entries.
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _attack_keeper_inform_zocl {
    pub dwAtterSerial: u32,
    pub bCritical: bool,
    pub DamList: Vec<_attack_dam_list_t_32>,
}

impl _attack_keeper_inform_zocl {
    pub fn encode(&self) -> RfFrame {
        let count = self.DamList.len().min(32);
        let mut buf = BytesMut::with_capacity(6 + count * 10);
        buf.put_u32_le(self.dwAtterSerial);
        buf.put_u8(u8::from(self.bCritical));
        buf.put_u8(count as u8);
        for entry in self.DamList.iter().take(count) {
            entry.write_native(&mut buf);
        }
        RfFrame::new(5, SUB_KEEPER_ATTACK, buf.to_vec())
    }
}

/// `[25, 10]`: the war quest of a player; 100 is none (`.c:108030`).
pub fn recv_hsk_quest_inform(quest: u8, pvp: i32, kills: u16, mental: u8) -> RfFrame {
    let mut b = vec![quest];
    b.extend(pvp.to_le_bytes());
    b.extend(kills.to_le_bytes());
    b.push(mental);
    RfFrame::new(25, 10, b)
}

/// `[25, 12]`: PvP cash and kills of this war (`.c:106491`).
pub fn hsk_quest_act_cum(pvp: i32, kills: u16, mental: u8) -> RfFrame {
    let mut b = pvp.to_le_bytes().to_vec();
    b.extend(kills.to_le_bytes());
    b.push(mental);
    RfFrame::new(25, 12, b)
}

/// `[25, 13]`.
pub fn hsk_quest_result(success: bool) -> RfFrame {
    RfFrame::new(25, 13, vec![0, u8::from(success)])
}

/// `[25, 15]`: the keeper went wild.
pub fn keeper_chaos_inform(serial: u32, master: u8) -> RfFrame {
    let mut b = serial.to_le_bytes().to_vec();
    b.push(master);
    RfFrame::new(25, 15, b)
}

/// `[25, 16]`: the next war starts soon; `offer` 1 asks for the move to the stones.
pub fn next_war_inform(left_sec: u16, offer: u8) -> RfFrame {
    let mut b = left_sec.to_le_bytes().to_vec();
    b.push(offer);
    RfFrame::new(25, 16, b)
}

/// `[25, 17]`: whether the one who broke the stone reached the mine.
pub fn destroyer_arrived_inform(arrived: bool, race: u8, name: &str, serial: u32) -> RfFrame {
    let mut b = BytesMut::with_capacity(23);
    b.put_u8(u8::from(arrived));
    b.put_u8(race);
    write_fixed_cstr(&mut b, name, 17);
    b.put_u32_le(serial);
    RfFrame::new(25, 17, b.to_vec())
}

/// `[25, 18]`: the battle begins.
pub fn war_started_inform(number: u8) -> RfFrame {
    RfFrame::new(25, 18, vec![number])
}

/// `[25, 22]`.
pub fn keeper_attackable_inform(serial: u32, master: u8, attackable: bool) -> RfFrame {
    let mut b = serial.to_le_bytes().to_vec();
    b.extend([master, u8::from(attackable)]);
    RfFrame::new(25, 22, b)
}

/// `[25, 26]`: whether the move to the stones is still on offer.
pub fn stone_map_move_inform(offer: u8) -> RfFrame {
    RfFrame::new(25, 26, vec![offer])
}

/// `[25, 27]`: whether the race that won kept its mine.
pub fn mine_kept_inform(kept: bool) -> RfFrame {
    RfFrame::new(25, 27, vec![u8::from(kept)])
}

/// `[25, 28]`: PvP points of the war (`kind` 0) or lost by a long absence (1).
pub fn race_battle_point_inform(kind: u8, points: i32) -> RfFrame {
    let mut b = vec![kind];
    b.extend(points.to_le_bytes());
    RfFrame::new(25, 28, b)
}

/// `[25, 44]`: waiting for the keeper (`kind` 0) or for the end after its death (1).
pub fn keeper_wait_inform(master: u8, kind: u8) -> RfFrame {
    RfFrame::new(25, 44, vec![master, kind])
}

/// `[25, 45]`: no war.
pub fn stone_wait_inform() -> RfFrame {
    RfFrame::new(25, 45, vec![0])
}

/// `[13, 33]`: hit points of the three stones in 1/10,000, only for the council.
pub fn stone_hp_inform(rates: [u16; 3]) -> RfFrame {
    RfFrame::new(13, 33, rates.into_iter().flat_map(u16::to_le_bytes).collect::<Vec<u8>>())
}

/// `[13, 34]`: the council hears that a stone fell; 255 is none.
pub fn stone_fell_inform(race: u8) -> RfFrame {
    RfFrame::new(13, 34, vec![race])
}

/// `[17, 25]`: the war effect of a player at login.
pub fn race_buff_start(level: u8, effect: u16) -> RfFrame {
    let mut b = vec![level];
    b.extend(effect.to_le_bytes());
    b.extend([0, 0]);
    RfFrame::new(17, 25, b)
}

/// `[17, 36]`: the war effect of a player, for everybody around.
pub fn race_buff_set(level: u8, effect: u16, serial: u32) -> RfFrame {
    let mut b = vec![level];
    b.extend(effect.to_le_bytes());
    b.extend(serial.to_le_bytes());
    RfFrame::new(17, 36, b)
}

/// `[17, 37]`: 0 when the effect has ended.
pub fn race_buff_released(error: i32) -> RfFrame {
    RfFrame::new(17, 37, error.to_le_bytes().to_vec())
}

// ============================================================================
// 2. Mining & Ore Cutting (`[14, 1..=13]`)
// ============================================================================

/// Native: `_mine_start_request_clzo` (`[14, 1]` C→S, `4B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _mine_start_request_clzo {
    pub byMineIndex: u8,
    pub byOreIndex: u8,
    pub wBatterySerial: u16,
}

impl _mine_start_request_clzo {
    pub const WIRE_SIZE: usize = 4;
    pub fn decode(b: &[u8]) -> Result<Self> {
        if b.len() < Self::WIRE_SIZE {
            return Err(ProtocolError::TruncatedFrame {
                expected: Self::WIRE_SIZE,
                actual: b.len(),
            });
        }
        let mut off = 0;
        Ok(Self {
            byMineIndex: read_u8(b, &mut off)?,
            byOreIndex: read_u8(b, &mut off)?,
            wBatterySerial: read_u16(b, &mut off)?,
        })
    }

    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::WIRE_SIZE);
        buf.put_u8(self.byMineIndex);
        buf.put_u8(self.byOreIndex);
        buf.put_u16_le(self.wBatterySerial);
        RfFrame::new(14, 1, buf.to_vec())
    }
}

/// Native: `_mine_start_result_zocl` (`[14, 2]` S→C, `1B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _mine_start_result_zocl {
    pub byErrCode: u8,
}

impl _mine_start_result_zocl {
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(14, 2, vec![self.byErrCode])
    }
}

/// Native: `_mine_cancle_request_clzo` (`[14, 3]` C→S, `1B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _mine_cancle_request_clzo {
    pub sDum: i8,
}

impl _mine_cancle_request_clzo {
    pub fn decode(b: &[u8]) -> Result<Self> {
        Ok(Self {
            sDum: b.first().copied().unwrap_or(0) as i8,
        })
    }
}

/// Native: `_mine_cancle_result_zocl` (`[14, 4]` S→C, `1B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _mine_cancle_result_zocl {
    pub sDum: i8,
}

impl _mine_cancle_result_zocl {
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(14, 4, vec![self.sDum as u8])
    }
}

/// Native: `_mine_complete_result_zocl` (`[14, 6]` S→C, `9B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _mine_complete_result_zocl {
    pub byErrCode: u8,
    pub wEquipLeftDur: u16,
    pub wBatteryLeftDur: u16,
    pub byOreIndex: u8,
    pub wOreSerial: u16,
    pub byOreDur: u8,
}

impl _mine_complete_result_zocl {
    pub const WIRE_SIZE: usize = 9;
    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::WIRE_SIZE);
        buf.put_u8(self.byErrCode);
        buf.put_u16_le(self.wEquipLeftDur);
        buf.put_u16_le(self.wBatteryLeftDur);
        buf.put_u8(self.byOreIndex);
        buf.put_u16_le(self.wOreSerial);
        buf.put_u8(self.byOreDur);
        RfFrame::new(14, 6, buf.to_vec())
    }
}

/// Native: `_ore_cutting_request_clzo` (`[14, 9]` C→S, `4B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _ore_cutting_request_clzo {
    pub byCuttingHouse: u8,
    pub wOreSerial: u16,
    pub byProcessNum: u8,
}

impl _ore_cutting_request_clzo {
    pub const WIRE_SIZE: usize = 4;
    pub fn decode(b: &[u8]) -> Result<Self> {
        if b.len() < Self::WIRE_SIZE {
            return Err(ProtocolError::TruncatedFrame {
                expected: Self::WIRE_SIZE,
                actual: b.len(),
            });
        }
        let mut off = 0;
        Ok(Self {
            byCuttingHouse: read_u8(b, &mut off)?,
            wOreSerial: read_u16(b, &mut off)?,
            byProcessNum: read_u8(b, &mut off)?,
        })
    }

    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::WIRE_SIZE);
        buf.put_u8(self.byCuttingHouse);
        buf.put_u16_le(self.wOreSerial);
        buf.put_u8(self.byProcessNum);
        RfFrame::new(14, 9, buf.to_vec())
    }
}

/// Native: `_ore_cutting_result_zocl::_list` (`3B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _ore_cutting_result_zocl_list {
    pub wResIndex: u16,
    pub byAddAmount: u8,
}

/// Native: `_ore_cutting_result_zocl` (`[14, 10]` S→C, `11 + 3N B`).
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _ore_cutting_result_zocl {
    pub byErrCode: u8,
    pub byLeftNum: u8,
    pub dwLeftDalant: u32,
    pub dwConsumDalant: u32,
    pub ResList: Vec<_ore_cutting_result_zocl_list>,
}

impl _ore_cutting_result_zocl {
    pub fn encode(&self) -> RfFrame {
        let count = self.ResList.len().min(100);
        let mut buf = BytesMut::with_capacity(11 + count * 3);
        buf.put_u8(self.byErrCode);
        buf.put_u8(self.byLeftNum);
        buf.put_u32_le(self.dwLeftDalant);
        buf.put_u32_le(self.dwConsumDalant);
        buf.put_u8(count as u8);
        for item in self.ResList.iter().take(count) {
            buf.put_u16_le(item.wResIndex);
            buf.put_u8(item.byAddAmount);
        }
        RfFrame::new(14, 10, buf.to_vec())
    }
}

/// Native: `_ore_into_bag_request_clzo` (`[14, 11]` C→S, `5B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _ore_into_bag_request_clzo {
    pub wResIndex: u16,
    pub wSerial: u16,
    pub byAddAmount: u8,
}

impl _ore_into_bag_request_clzo {
    pub const WIRE_SIZE: usize = 5;
    pub fn decode(b: &[u8]) -> Result<Self> {
        if b.len() < Self::WIRE_SIZE {
            return Err(ProtocolError::TruncatedFrame {
                expected: Self::WIRE_SIZE,
                actual: b.len(),
            });
        }
        let mut off = 0;
        Ok(Self {
            wResIndex: read_u16(b, &mut off)?,
            wSerial: read_u16(b, &mut off)?,
            byAddAmount: read_u8(b, &mut off)?,
        })
    }
}

/// Native: `_ore_into_bag_result_zocl` (`[14, 12]` S→C, `8B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _ore_into_bag_result_zocl {
    pub byErrCode: u8,
    pub wNewSerial: u16,
    pub byCsMethod: u8,
    pub dwT: u32,
}

impl _ore_into_bag_result_zocl {
    pub const WIRE_SIZE: usize = 8;
    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::WIRE_SIZE);
        buf.put_u8(self.byErrCode);
        buf.put_u16_le(self.wNewSerial);
        buf.put_u8(self.byCsMethod);
        buf.put_u32_le(self.dwT);
        RfFrame::new(14, 12, buf.to_vec())
    }
}

/// Native: `_cutting_complete_request_clzo` (`[14, 13]` C→S, `1B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _cutting_complete_request_clzo {
    pub byNpcRace: u8,
}

impl _cutting_complete_request_clzo {
    pub fn decode(b: &[u8]) -> Result<Self> {
        Ok(Self {
            byNpcRace: b.first().copied().unwrap_or(0),
        })
    }
}

/// Native: `_cutting_complete_result_zocl` (`[14, 14]` S→C, `5B`, `.h:107055`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _cutting_complete_result_zocl {
    pub dwLeftGold: u32,
    pub byRet: u8,
}

impl _cutting_complete_result_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut buf = self.dwLeftGold.to_le_bytes().to_vec();
        buf.push(self.byRet);
        RfFrame::new(14, 14, buf)
    }
}

/// `[14, 68]` S→C, `1B`: percent of the ore that is left until the next war (`.c:111000`).
pub fn remain_ore_rate_inform(byDepositRate: u8) -> RfFrame {
    RfFrame::new(14, 68, vec![byDepositRate])
}

/// `[14, 69]` S→C, `1B`: ore deliveries of this war (`.c:111057`).
pub fn ore_transfer_count_inform(byOreTransferCount: u8) -> RfFrame {
    RfFrame::new(14, 69, vec![byOreTransferCount])
}

// ============================================================================
// 3. Patriarch Election & Tax (`[13, 114/118/120/121]`, `[56, 1/3/4]`)
// ============================================================================

/// Native: `_pt_request_change_tax_rate_clzo` (`[13, 120]` C→S, `1B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _pt_request_change_tax_rate_clzo {
    pub byNextTax: u8,
}

impl _pt_request_change_tax_rate_clzo {
    pub fn decode(b: &[u8]) -> Result<Self> {
        if b.is_empty() {
            return Err(ProtocolError::TruncatedFrame {
                expected: 1,
                actual: 0,
            });
        }
        Ok(Self { byNextTax: b[0] })
    }

    pub fn encode(&self) -> RfFrame {
        RfFrame::new(13, 120, vec![self.byNextTax])
    }
}

/// Native: `_pt_result_change_tax_rate_zocl` (`[13, 121]` S→C, `2B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _pt_result_change_tax_rate_zocl {
    pub byRet: u8,
    pub byNextTax: u8,
}

impl _pt_result_change_tax_rate_zocl {
    pub const WIRE_SIZE: usize = 2;
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(13, 121, vec![self.byRet, self.byNextTax])
    }
}

// ============================================================================
// 4. Nuclear Bomb (`[60, 1..=8]`)
// ============================================================================

/// Native: `_enable_nuclear_control_request_clzo` (`[60, 1]` C→S, `2B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _enable_nuclear_control_request_clzo {
    pub wNuclearSerial: u16,
}

impl _enable_nuclear_control_request_clzo {
    pub const WIRE_SIZE: usize = 2;
    pub fn decode(b: &[u8]) -> Result<Self> {
        if b.len() < Self::WIRE_SIZE {
            return Err(ProtocolError::TruncatedFrame {
                expected: Self::WIRE_SIZE,
                actual: b.len(),
            });
        }
        let mut off = 0;
        Ok(Self {
            wNuclearSerial: read_u16(b, &mut off)?,
        })
    }

    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::WIRE_SIZE);
        buf.put_u16_le(self.wNuclearSerial);
        RfFrame::new(60, 1, buf.to_vec())
    }
}

/// Native: `_select_nuclear_pos_request_clzo` (`[60, 2]` C→S, `12B`).
#[derive(Debug, Clone, Copy, PartialEq, Default)]
pub struct _select_nuclear_pos_request_clzo {
    pub zPos: [f32; 3],
}

impl _select_nuclear_pos_request_clzo {
    pub const WIRE_SIZE: usize = 12;
    pub fn decode(b: &[u8]) -> Result<Self> {
        if b.len() < Self::WIRE_SIZE {
            return Err(ProtocolError::TruncatedFrame {
                expected: Self::WIRE_SIZE,
                actual: b.len(),
            });
        }
        let mut off = 0;
        Ok(Self {
            zPos: [
                read_f32(b, &mut off)?,
                read_f32(b, &mut off)?,
                read_f32(b, &mut off)?,
            ],
        })
    }

    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::WIRE_SIZE);
        for v in self.zPos {
            buf.put_f32_le(v);
        }
        RfFrame::new(60, 2, buf.to_vec())
    }
}

/// Native: `_nuclear_result_code_zocl` (`[60, 0]` S→C, `1B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _nuclear_result_code_zocl {
    pub byRetCode: u8,
}

impl _nuclear_result_code_zocl {
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(60, 0, vec![self.byRetCode])
    }
}

/// Native: `_nuclear_find_rader_result_zocl` (`[60, 4]` S→C, `2B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _nuclear_find_rader_result_zocl {
    pub byRaceCode: u8,
    pub byUseClass: u8,
}

impl _nuclear_find_rader_result_zocl {
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(60, 4, vec![self.byRaceCode, self.byUseClass])
    }
}

/// Native: `_nuclear_bomb_drop_result_zocl` (`[60, 5]` S→C, `5B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _nuclear_bomb_drop_result_zocl {
    pub byRaceCode: u8,
    pub byItemTableCode: u8,
    pub wItemRecIndex: u16,
    pub byUseClass: u8,
}

impl _nuclear_bomb_drop_result_zocl {
    pub const WIRE_SIZE: usize = 5;
    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::WIRE_SIZE);
        buf.put_u8(self.byRaceCode);
        buf.put_u8(self.byItemTableCode);
        buf.put_u16_le(self.wItemRecIndex);
        buf.put_u8(self.byUseClass);
        RfFrame::new(60, 5, buf.to_vec())
    }
}

/// Native: `_nuclear_bomb_explosion_result_zocl` (`[60, 6]` S→C, `2B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _nuclear_bomb_explosion_result_zocl {
    pub byRaceCode: u8,
    pub byUseClass: u8,
}

impl _nuclear_bomb_explosion_result_zocl {
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(60, 6, vec![self.byRaceCode, self.byUseClass])
    }
}

/// Native: `_nuclear_bomb_position_inform_zocl` (`[60, 7]` S→C, `14B`).
#[derive(Debug, Clone, Copy, PartialEq, Default)]
pub struct _nuclear_bomb_position_inform_zocl {
    pub byRaceCode: u8,
    pub byUseClass: u8,
    pub zPos: [f32; 3],
}

impl _nuclear_bomb_position_inform_zocl {
    pub const WIRE_SIZE: usize = 14;
    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::WIRE_SIZE);
        buf.put_u8(self.byRaceCode);
        buf.put_u8(self.byUseClass);
        for v in self.zPos {
            buf.put_f32_le(v);
        }
        RfFrame::new(60, 7, buf.to_vec())
    }
}

/// Native: `_nuclear_explosion_success_zocl` (`[60, 8]` S→C, `2B`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _nuclear_explosion_success_zocl {
    pub byRaceCode: u8,
    pub byUseClass: u8,
}

impl _nuclear_explosion_success_zocl {
    pub fn encode(&self) -> RfFrame {
        RfFrame::new(60, 8, vec![self.byRaceCode, self.byUseClass])
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn chipwar_holystone_and_keeper_exact_wire_sizes() {
        assert_eq!(_stone_enter_inform_zocl::default().encode().payload.len(), 9);
        assert_eq!(_stone_exit_inform_zocl::default().encode().payload.len(), 1);
        assert_eq!(_keeper_enter_inform_zocl::default().encode().payload.len(), 10);
        assert_eq!(
            _create_holy_master_zocl {
                byHolyStoneRaceCode: 0,
                byPlayerRaceCode: 1,
                wszName: "ChipBreaker".to_string(),
                nControlSec: 7200,
                dwObjSerial: 1234,
            }
            .encode()
            .payload
            .len(),
            28
        );
        assert_eq!(
            _holystone_alter_oper_circle_inform_zocl::default()
                .encode()
                .payload
                .len(),
            7
        );
        let sc = _stone_create_zocl::default().encode();
        assert_eq!((sc.type0, sc.type1, sc.payload.len()), (3, 211, 15));
        let sd = _stone_destroy_zocl::default().encode();
        assert_eq!((sd.type0, sd.type1, sd.payload.len()), (3, 209, 9));
        let sf = _stone_fixpositon_zocl::default().encode();
        assert_eq!((sf.type0, sf.type1, sf.payload.len()), (4, 166, 21));
        let kc = _keeper_create_zocl::default().encode();
        assert_eq!((kc.type0, kc.type1, kc.payload.len()), (3, 212, 14));
        let hit = |serial, damage| _attack_dam_list_t_32 {
            byDstID: 0,
            dwDstSerial: serial,
            dwDamage: damage,
            bActive: 0,
            dwActiveDamage: 0,
        };
        let ka = _attack_keeper_inform_zocl {
            dwAtterSerial: 99,
            bCritical: true,
            DamList: vec![hit(500, 85_000), hit(501, 1_200)],
        }
        .encode();
        // The second target starts 10 bytes after the first, where the client reads it.
        assert_eq!(ka.payload.len(), 6 + 2 * 10);
        assert_eq!(ka.payload[11..13], 0xFFFDu16.to_le_bytes());
        assert_eq!(ka.payload[17..21], 501u32.to_le_bytes());
        assert_eq!(ka.payload[21..23], 1_200u16.to_le_bytes());
    }

    #[test]
    fn mining_patriarch_and_nuclear_codecs_roundtrip() {
        let ms = _mine_start_request_clzo {
            byMineIndex: 2,
            byOreIndex: 1,
            wBatterySerial: 77,
        };
        assert_eq!(
            _mine_start_request_clzo::decode(&ms.encode().payload).unwrap(),
            ms
        );
        assert_eq!(_mine_complete_result_zocl::default().encode().payload.len(), 9);

        let oc = _ore_cutting_request_clzo {
            byCuttingHouse: 1,
            wOreSerial: 55,
            byProcessNum: 10,
        };
        assert_eq!(
            _ore_cutting_request_clzo::decode(&oc.encode().payload).unwrap(),
            oc
        );
        let oc_res = _ore_cutting_result_zocl {
            byErrCode: 0,
            byLeftNum: 0,
            dwLeftDalant: 99_000,
            dwConsumDalant: 1_000,
            ResList: vec![
                _ore_cutting_result_zocl_list {
                    wResIndex: 10,
                    byAddAmount: 3,
                },
                _ore_cutting_result_zocl_list {
                    wResIndex: 12,
                    byAddAmount: 2,
                },
            ],
        };
        assert_eq!(oc_res.encode().payload.len(), 11 + 6);

        let tax_req = _pt_request_change_tax_rate_clzo { byNextTax: 15 };
        let tax_f = tax_req.encode();
        assert_eq!((tax_f.type0, tax_f.type1, tax_f.payload.len()), (13, 120, 1));
        assert_eq!(
            _pt_request_change_tax_rate_clzo::decode(&tax_f.payload).unwrap(),
            tax_req
        );

        let pos_req = _select_nuclear_pos_request_clzo {
            zPos: [100.5, 25.0, -300.25],
        };
        assert_eq!(
            _select_nuclear_pos_request_clzo::decode(&pos_req.encode().payload).unwrap(),
            pos_req
        );
        assert_eq!(
            _nuclear_bomb_position_inform_zocl::default()
                .encode()
                .payload
                .len(),
            14
        );
        assert_eq!(
            _nuclear_bomb_drop_result_zocl::default()
                .encode()
                .payload
                .len(),
            5
        );
    }
}
