//! RF Online Age of Patron 4.15 wire packet structures and codecs.
//!
//! Cross-verified against:
//! - `RF_Online_415.bin` (`sub_55A800`, `sub_55A7B0`, `sub_583FC0`, `sub_896FE0`, `sub_896D10`, `sub_554000`)
//! - `ZoneServer_Regular_1_0_x64.exe` (`_enter_world_request_zone`, `_reged_char_result_zone`,
//!   `_new_pos_start_request_clzo`, `_base_download_result_zocl`, `_move_request_clzo`)
//! - `SynaptixAuthServer/crates/auth-proto/src/login_wire.rs`
//! - `SynaptixGuard/src/shared/protocol/{Protocol.h, Opcodes.h, StatUncapProtocol.h}`

use std::net::Ipv4Addr;

use serde::{Deserialize, Serialize};
use thiserror::Error;

use crate::frame::{
    calc_code_key, crypt_move_payload_in_place, decrypt_move_payload_in_place,
    encode_login_plain_field, LoginCryptKey, WireMessage,
};

pub mod msg_type {
    pub const SYSTEM: u8 = 1;
    pub const CHAT: u8 = 2;
    pub const INIT: u8 = 3;
    pub const MOVE: u8 = 4;
    pub const COMBAT: u8 = 5;
    pub const ITEM: u8 = 7;
    pub const MAP: u8 = 8;
    pub const EFFECT: u8 = 11;
    pub const STORE: u8 = 12;
    pub const UI: u8 = 13;
    pub const MINING: u8 = 14;
    pub const PARTY: u8 = 16;
    pub const ASSIST: u8 = 17;
    pub const DTRADE: u8 = 18;
    pub const LOGIN: u8 = 21;
    pub const ANIMUS: u8 = 22;
    pub const UNIT: u8 = 23;
    pub const QUEST: u8 = 24;
    pub const HOLY_STONE: u8 = 25;
    pub const VOTE: u8 = 26;
    pub const GUILD: u8 = 27;
    pub const SIEGE: u8 = 28;
    pub const AUCTION: u8 = 30;
    pub const BUDDY: u8 = 31;
    pub const TRUNK: u8 = 34;
    pub const DARK_HOLE: u8 = 35;
    pub const PATRIARCH: u8 = 56;
    pub const POST: u8 = 58;
    pub const NUCLEAR: u8 = 60;
    pub const ITEM_LOCK: u8 = 85;
    pub const HACKSHIELD: u8 = 98;
    pub const KEEPALIVE: u8 = 101;
    pub const SPEED_CHALLENGE: u8 = 102;
    pub const MOUNT_SYSTEM: u8 = 250;
    /// Server-authoritative world clock, weather & Chip War atmosphere sync (`v1`).
    pub const ATMOSPHERE: u8 = 251;
}

/// Atmosphere / World Time / Weather / Chip War server contract version (`[251, *]`).
pub const ATMOSPHERE_CONTRACT_VERSION: u8 = 1;

/// Native `ZoneServer_Regular_1_0_x64 (Default).exe` protocol version (`R-NET-01` §3).
pub const ZONE_PROTOCOL_VER_DEFAULT: u32 = 126_455;
/// Stock `RF_Online_415.bin` native client protocol version (`sub_55A800`; kept during S0–S5 for live comparison).
pub const ZONE_PROTOCOL_VER_NATIVE_CLIENT_415: u32 = 100_644;
/// Literal 32-char hex version check key in `sub_55A800` (`0x0055A800`).
pub const NATIVE_VER_CHECK_KEY: &str = "4ec74e3e8d40705eaf389410eb131999";

/// SynaptixGuard Control Plane (`TCP :10005`) magic (`Protocol.h:8`).
pub const SYN_CONTROL_PLANE_MAGIC: u16 = 0x5359; // 'SY'

/// Dual-mode wire schema selector for servers running `SynaptixGuard` `StatUncap` (`StatUncapProtocol.h`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub enum WireMode {
    Vanilla415,
    StatUncap32,
}

#[derive(Debug, Error, Clone, PartialEq, Eq)]
pub enum PacketError {
    #[error("unexpected message [{actual_type}, {actual_sub}], expected [{expected_type}, {expected_sub}]")]
    UnexpectedOpcode {
        expected_type: u8,
        expected_sub: u8,
        actual_type: u8,
        actual_sub: u8,
    },
    #[error("payload for [{msg_type}, {sub_type}] too short: expected >= {expected} bytes, got {actual}")]
    TruncatedPayload {
        msg_type: u8,
        sub_type: u8,
        expected: usize,
        actual: usize,
    },
    #[error("invalid world list entry table in [21, 6]")]
    MalformedWorldList,
    #[error("unsupported contract version {actual} for [{msg_type}, {sub_type}], expected {expected}")]
    UnsupportedVersion {
        msg_type: u8,
        sub_type: u8,
        expected: u8,
        actual: u8,
    },
    #[error("malformed payload in [{msg_type}, {sub_type}]: {reason}")]
    MalformedPayload {
        msg_type: u8,
        sub_type: u8,
        reason: &'static str,
    },
}

fn read_cstr(slice: &[u8]) -> String {
    let end = slice.iter().position(|&b| b == 0).unwrap_or(slice.len());
    String::from_utf8_lossy(&slice[..end]).into_owned()
}

fn read_u16(p: &[u8], off: usize) -> u16 {
    u16::from_le_bytes([p[off], p[off + 1]])
}

fn read_i16(p: &[u8], off: usize) -> i16 {
    i16::from_le_bytes([p[off], p[off + 1]])
}

fn read_u32(p: &[u8], off: usize) -> u32 {
    u32::from_le_bytes([p[off], p[off + 1], p[off + 2], p[off + 3]])
}

fn read_i32(p: &[u8], off: usize) -> i32 {
    i32::from_le_bytes([p[off], p[off + 1], p[off + 2], p[off + 3]])
}

fn read_u64(p: &[u8], off: usize) -> u64 {
    u64::from_le_bytes(p[off..off + 8].try_into().unwrap())
}

fn read_f32(p: &[u8], off: usize) -> f32 {
    f32::from_le_bytes([p[off], p[off + 1], p[off + 2], p[off + 3]])
}

fn read_f64(p: &[u8], off: usize) -> f64 {
    f64::from_le_bytes(p[off..off + 8].try_into().unwrap())
}

// ============================================================================
// LoginServer (`TCP :10001`, plain 4-byte `_MSG_HEADER`, `byType = 21`)
// ============================================================================

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct WorldServerEntry {
    pub index: u16,
    pub open: bool,
    pub name: String,
    pub world_type: u8,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct LoginAccountOutcome {
    pub ret_code: u8,
    pub accepted: bool,
    pub account_serial: u32,
    pub billing_type: u32,
    pub is_adult: bool,
    pub block_reason: String,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct SelectWorldOutcome {
    pub ret_code: u8,
    pub gate_ip: Ipv4Addr,
    pub gate_port: u16,
    pub master_keys: [u32; 4],
    pub allow_alt_tab: bool,
}

/// `[21, 12]` `_crypty_key_request_cllo` (1B zero payload -> 5B frame).
pub fn build_login_crypt_key_request() -> WireMessage {
    WireMessage::new(msg_type::LOGIN, 12, vec![0])
}

/// `[21, 13]` `_crypty_key_inform_locl` (3B payload: `plus: u8`, `xor: u16 LE`).
pub fn decode_login_crypt_key_inform(msg: &WireMessage) -> Result<LoginCryptKey, PacketError> {
    if msg.msg_type != msg_type::LOGIN || msg.sub_type != 13 {
        return Err(PacketError::UnexpectedOpcode {
            expected_type: msg_type::LOGIN,
            expected_sub: 13,
            actual_type: msg.msg_type,
            actual_sub: msg.sub_type,
        });
    }
    if msg.payload.len() < 3 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg_type::LOGIN,
            sub_type: 13,
            expected: 3,
            actual: msg.payload.len(),
        });
    }
    Ok(LoginCryptKey {
        plus: msg.payload[0],
        xor: read_u16(&msg.payload, 1),
    })
}

/// `[21, 3]` `_login_account_request_cllo` (53B Launcher v4.15 payload -> 57B frame).
pub fn build_login_account_request(
    key: LoginCryptKey,
    username: &str,
    password: &str,
) -> WireMessage {
    let plain_id = encode_login_plain_field(username);
    let plain_pw = encode_login_plain_field(password);
    let enc_id = key.encrypt_field(&plain_id);
    let enc_pw = key.encrypt_field(&plain_pw);

    let mut payload = Vec::with_capacity(53);
    payload.extend_from_slice(&enc_id);
    payload.extend_from_slice(&enc_pw);
    payload.extend_from_slice(&plain_id);
    payload.extend_from_slice(&plain_pw);
    payload.push(0);
    WireMessage::new(msg_type::LOGIN, 3, payload)
}

/// `[21, 4]` `_login_account_result_locl` (50..52B payload).
/// CRITICAL (`login_wire.rs:32`): Both `0` and `6` signify login acceptance!
pub fn decode_login_account_result(msg: &WireMessage) -> Result<LoginAccountOutcome, PacketError> {
    if msg.msg_type != msg_type::LOGIN || msg.sub_type != 4 {
        return Err(PacketError::UnexpectedOpcode {
            expected_type: msg_type::LOGIN,
            expected_sub: 4,
            actual_type: msg.msg_type,
            actual_sub: msg.sub_type,
        });
    }
    let p = &msg.payload;
    if p.len() < 20 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg_type::LOGIN,
            sub_type: 4,
            expected: 20,
            actual: p.len(),
        });
    }
    let ret_code = p[0];
    let accepted = ret_code == 0 || ret_code == 6;
    let account_serial = read_u32(p, 1);
    let billing_type = read_u32(p, 6);
    let is_adult = p[13] != 0;
    let block_reason = if p.len() >= 52 {
        read_cstr(&p[20..52])
    } else {
        String::new()
    };
    Ok(LoginAccountOutcome {
        ret_code,
        accepted,
        account_serial,
        billing_type,
        is_adult,
        block_reason,
    })
}

/// `[21, 5]` `_world_list_request_cllo` (4B `client_version = 0` -> 8B frame).
pub fn build_world_list_request(client_version: u32) -> WireMessage {
    WireMessage::new(msg_type::LOGIN, 5, client_version.to_le_bytes().to_vec())
}

/// `[21, 6]` `_world_list_result_locl`.
pub fn decode_world_list_result(msg: &WireMessage) -> Result<Vec<WorldServerEntry>, PacketError> {
    if msg.msg_type != msg_type::LOGIN || msg.sub_type != 6 {
        return Err(PacketError::UnexpectedOpcode {
            expected_type: msg_type::LOGIN,
            expected_sub: 6,
            actual_type: msg.msg_type,
            actual_sub: msg.sub_type,
        });
    }
    let p = &msg.payload;
    if p.len() < 4 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg_type::LOGIN,
            sub_type: 6,
            expected: 4,
            actual: p.len(),
        });
    }
    if p[0] != 0 {
        return Ok(Vec::new());
    }
    let count = usize::from(p[3]);
    let mut cursor = 4usize;
    let mut worlds = Vec::with_capacity(count);
    for idx in 0..count {
        if cursor + 2 > p.len() {
            return Err(PacketError::MalformedWorldList);
        }
        let open = p[cursor] != 0;
        let name_len = usize::from(p[cursor + 1]);
        cursor += 2;
        if cursor + name_len + 1 > p.len() {
            return Err(PacketError::MalformedWorldList);
        }
        let name = read_cstr(&p[cursor..cursor + name_len]);
        cursor += name_len;
        let world_type = p[cursor];
        cursor += 1;
        worlds.push(WorldServerEntry {
            index: idx as u16,
            open,
            name,
            world_type,
        });
    }
    Ok(worlds)
}

/// `[21, 7]` `_select_world_request_cllo` (2B `world_index: u16 LE` -> 6B frame).
pub fn build_select_world_request(world_index: u16) -> WireMessage {
    WireMessage::new(msg_type::LOGIN, 7, world_index.to_le_bytes().to_vec())
}

/// `[21, 8]` `_select_world_result_locl` (23..24B payload).
pub fn decode_select_world_result(msg: &WireMessage) -> Result<SelectWorldOutcome, PacketError> {
    if msg.msg_type != msg_type::LOGIN || msg.sub_type != 8 {
        return Err(PacketError::UnexpectedOpcode {
            expected_type: msg_type::LOGIN,
            expected_sub: 8,
            actual_type: msg.msg_type,
            actual_sub: msg.sub_type,
        });
    }
    let p = &msg.payload;
    if p.len() < 23 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg_type::LOGIN,
            sub_type: 8,
            expected: 23,
            actual: p.len(),
        });
    }
    let ret_code = p[0];
    let gate_ip = Ipv4Addr::new(p[1], p[2], p[3], p[4]);
    let gate_port = read_u16(p, 5);
    let master_keys = [
        read_u32(p, 7),
        read_u32(p, 11),
        read_u32(p, 15),
        read_u32(p, 19),
    ];
    let allow_alt_tab = p.get(23).copied().unwrap_or(1) != 0;
    Ok(SelectWorldOutcome {
        ret_code,
        gate_ip,
        gate_port,
        master_keys,
        allow_alt_tab,
    })
}

// ============================================================================
// ZoneServer (`TCP :27780`, `VCAES` AES-192-CBC Encrypted Channel)
// ============================================================================

/// `[1, 1]` `_enter_world_request_zone` (`sub_55A800`, 58B payload -> 62B inner frame).
pub fn build_enter_world_request(
    account_serial: u32,
    raw_master_keys: &[u32; 4],
    full_mode: bool,
    protocol_ver: u32,
    ver_check_key: &str,
) -> WireMessage {
    let mixed = calc_code_key(raw_master_keys);
    let mut buf = vec![0u8; 58];
    buf[0..4].copy_from_slice(&account_serial.to_le_bytes());
    for (i, &w) in mixed.iter().enumerate() {
        let off = 4 + i * 4;
        buf[off..off + 4].copy_from_slice(&w.to_le_bytes());
    }
    buf[20] = u8::from(full_mode);
    buf[21..25].copy_from_slice(&protocol_ver.to_le_bytes());
    let key_bytes = ver_check_key.as_bytes();
    let copy_len = key_bytes.len().min(32);
    buf[25..25 + copy_len].copy_from_slice(&key_bytes[..copy_len]);
    WireMessage::new(msg_type::SYSTEM, 1, buf)
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct EnterWorldOutcome {
    pub result: u8,
    pub user_grade: u8,
    pub server_type: u8,
}

/// `[1, 2]` `_enter_world_result_zone` (`sub_55A920`, 3B payload).
pub fn decode_enter_world_result(msg: &WireMessage) -> Result<EnterWorldOutcome, PacketError> {
    if msg.payload.len() < 3 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg.msg_type,
            sub_type: msg.sub_type,
            expected: 3,
            actual: msg.payload.len(),
        });
    }
    Ok(EnterWorldOutcome {
        result: msg.payload[0],
        user_grade: msg.payload[1],
        server_type: msg.payload[2],
    })
}

/// `[1, 8]` `_reged_char_request_zone` (0B payload).
pub fn build_reged_char_request() -> WireMessage {
    WireMessage::new(msg_type::SYSTEM, 8, Vec::new())
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct CharacterLobbySlot {
    pub slot_index: u8,
    pub name: String,
    pub record_num: u32,
    pub race_sex_code: u8,
    pub class_code: String,
    pub level: u8,
    pub dalant: u32,
    pub gold: u32,
    pub base_shape: u32,
    pub equip_item_indices: [i16; 8],
    pub equip_levels: [u8; 8],
    pub lock_type: i32,
}

/// `[1, 9]` `_reged_char_result_zone` (221B payload: `u8 ret`, `u8 num`, `i32 lock[3]`, `3 * 69B RegedAvatorDb`).
pub fn decode_reged_char_result(
    msg: &WireMessage,
) -> Result<(u8, Vec<CharacterLobbySlot>), PacketError> {
    let p = &msg.payload;
    if p.len() < 221 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg.msg_type,
            sub_type: msg.sub_type,
            expected: 221,
            actual: p.len(),
        });
    }
    let ret_code = p[0];
    let char_num = usize::from(p[1]).min(3);
    let locks = [read_i32(p, 2), read_i32(p, 6), read_i32(p, 10)];

    let mut chars = Vec::with_capacity(char_num);
    for i in 0..3 {
        let base = 14 + i * 69;
        let name = read_cstr(&p[base..base + 17]);
        let record_num = read_u32(p, base + 17);
        // An empty slot carries slot index 0xFF.
        if p[base + 22] >= 3 || (name.is_empty() && record_num == 0) {
            continue;
        }
        let race_sex_code = p[base + 21];
        let slot_index = p[base + 22];
        let class_code = read_cstr(&p[base + 23..base + 28]);
        let level = p[base + 28];
        let dalant = read_u32(p, base + 29);
        let gold = read_u32(p, base + 33);
        let base_shape = read_u32(p, base + 37);
        let mut equip_item_indices = [-1i16; 8];
        for (e_idx, slot) in equip_item_indices.iter_mut().enumerate() {
            *slot = read_i16(p, base + 41 + e_idx * 2);
        }
        let mut equip_levels = [0u8; 8];
        equip_levels.copy_from_slice(&p[base + 57..base + 65]);

        chars.push(CharacterLobbySlot {
            slot_index,
            name,
            record_num,
            race_sex_code,
            class_code,
            level,
            dalant,
            gold,
            base_shape,
            equip_item_indices,
            equip_levels,
            lock_type: locks[i],
        });
    }
    Ok((ret_code, chars))
}

/// `[1, 14]` `_sel_char_request_zone` (1B `slot_index`).
pub fn build_select_char_request(slot_index: u8) -> WireMessage {
    WireMessage::new(msg_type::SYSTEM, 14, vec![slot_index])
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct SelectCharOutcome {
    pub ret_code: u8,
    pub slot_index: u8,
    pub world_serial: u32,
    pub dalant: u32,
    pub gold: u32,
}

/// `[1, 15]` `_sel_char_result_zone` (14B payload).
pub fn decode_select_char_result(msg: &WireMessage) -> Result<SelectCharOutcome, PacketError> {
    let p = &msg.payload;
    if p.len() < 14 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg.msg_type,
            sub_type: msg.sub_type,
            expected: 14,
            actual: p.len(),
        });
    }
    Ok(SelectCharOutcome {
        ret_code: p[0],
        slot_index: p[1],
        world_serial: read_u32(p, 2),
        dalant: read_u32(p, 6),
        gold: read_u32(p, 10),
    })
}

/// Builds the witnessed 10-packet post-character-select field download burst (`ZoneSessionCore.cpp:147-158`).
pub fn build_field_download_burst() -> Vec<WireMessage> {
    vec![
        WireMessage::new(msg_type::INIT, 3, Vec::new()),  // _base_download_request_clzo
        WireMessage::new(msg_type::INIT, 5, Vec::new()),  // _inven_download_request_clzo
        WireMessage::new(msg_type::INIT, 9, Vec::new()),  // _force_download_request_clzo
        WireMessage::new(msg_type::INIT, 7, Vec::new()),  // _skill_download_request_clzo
        WireMessage::new(msg_type::INIT, 11, Vec::new()), // _quest_download_request_clzo
        WireMessage::new(msg_type::INIT, 13, Vec::new()), // _special_download_request_clzo
        WireMessage::new(msg_type::INIT, 54, Vec::new()), // _amp_download_request_clzo
        WireMessage::new(msg_type::INIT, 46, Vec::new()), // _res_list_download_request_clzo
        WireMessage::new(msg_type::INIT, 49, vec![0]),    // _macro_request_clzo
        WireMessage::new(msg_type::INIT, 1, vec![0]),     // _new_pos_start_request_clzo (byMapInMode=0)
    ]
}

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct BaseDownloadInfo {
    pub ret_code: u8,
    pub zone_index: u16,
    pub exp_rate: u32,
    pub hp: u32,
    pub sp: u32,
    pub fp: u32,
    pub max_hp: u32,
    pub max_sp: u32,
    pub max_fp: u32,
    pub dp: u32,
    pub max_dp: u32,
    pub pvp_point: f64,
    pub move_plus_key: u8,
    pub move_xor_key: u16,
    pub map_index: u16,
    pub position: [f32; 3],
}

/// `[3, 4]` `_base_download_result_zocl` (274B payload, `WireCore.h:330-362`).
pub fn decode_base_download_result(msg: &WireMessage) -> Result<BaseDownloadInfo, PacketError> {
    let p = &msg.payload;
    if p.len() < 274 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg.msg_type,
            sub_type: msg.sub_type,
            expected: 274,
            actual: p.len(),
        });
    }
    Ok(BaseDownloadInfo {
        ret_code: p[0],
        zone_index: read_u16(p, 1),
        exp_rate: read_u32(p, 3),
        hp: read_u32(p, 13),
        sp: read_u32(p, 17),
        fp: read_u32(p, 21),
        pvp_point: read_f64(p, 25),
        move_plus_key: p[54],
        move_xor_key: read_u16(p, 55),
        max_hp: read_u32(p, 57),
        max_sp: read_u32(p, 61),
        max_fp: read_u32(p, 65),
        map_index: read_u16(p, 69),
        position: [read_f32(p, 71), read_f32(p, 75), read_f32(p, 79)],
        max_dp: read_u32(p, 265),
        dp: read_u32(p, 269),
    })
}

/// `[4, 1]` `_move_request_clzo` (26B AoP 4.15 wire payload obfuscated via `sub_553EB0`).
pub fn build_move_request(
    move_type: u8,
    cur: [f32; 3],
    serial: u32,
    tar_xz: [i16; 2],
    direct: u8,
    add_speed: f32,
    plus_key: u8,
    xor_key: u16,
) -> WireMessage {
    let mut buf = Vec::with_capacity(26);
    buf.push(move_type);
    for c in cur {
        buf.extend_from_slice(&c.to_le_bytes());
    }
    buf.extend_from_slice(&serial.to_le_bytes());
    buf.extend_from_slice(&tar_xz[0].to_le_bytes());
    buf.extend_from_slice(&tar_xz[1].to_le_bytes());
    buf.push(direct);
    buf.extend_from_slice(&add_speed.to_le_bytes());
    crypt_move_payload_in_place(&mut buf, plus_key, xor_key, 1);
    WireMessage::new(msg_type::MOVE, 1, buf)
}

/// `[4, 2]` `_real_movpos_request_clzo` (16B payload obfuscated via `sub_553EB0` with `subType = 2`).
pub fn build_real_movpos_request(
    serial: u32,
    cur: [f32; 3],
    plus_key: u8,
    xor_key: u16,
) -> WireMessage {
    let mut buf = Vec::with_capacity(16);
    buf.extend_from_slice(&serial.to_le_bytes());
    for c in cur {
        buf.extend_from_slice(&c.to_le_bytes());
    }
    crypt_move_payload_in_place(&mut buf, plus_key, xor_key, 2);
    WireMessage::new(msg_type::MOVE, 2, buf)
}

/// `[4, 19]` `_player_stop_clzo` (16B payload obfuscated via `sub_553EB0` with `subType = 19`).
pub fn build_player_stop_request(
    serial: u32,
    cur: [f32; 3],
    plus_key: u8,
    xor_key: u16,
) -> WireMessage {
    let mut buf = Vec::with_capacity(16);
    buf.extend_from_slice(&serial.to_le_bytes());
    for c in cur {
        buf.extend_from_slice(&c.to_le_bytes());
    }
    crypt_move_payload_in_place(&mut buf, plus_key, xor_key, 19);
    WireMessage::new(msg_type::MOVE, 19, buf)
}

/// Decodes `[4, 1]` for loopback unit verification.
pub fn decode_move_request_loopback(
    payload: &[u8],
    plus_key: u8,
    xor_key: u16,
) -> Result<(u8, [f32; 3], u32, [i16; 2], u8), PacketError> {
    if payload.len() < 22 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg_type::MOVE,
            sub_type: 1,
            expected: 22,
            actual: payload.len(),
        });
    }
    let mut scratch = payload.to_vec();
    decrypt_move_payload_in_place(&mut scratch, plus_key, xor_key, 1);
    let move_type = scratch[0];
    let cur = [
        read_f32(&scratch, 1),
        read_f32(&scratch, 5),
        read_f32(&scratch, 9),
    ];
    let serial = read_u32(&scratch, 13);
    let tar = [read_i16(&scratch, 17), read_i16(&scratch, 19)];
    let direct = scratch[21];
    Ok((move_type, cur, serial, tar, direct))
}

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct RemoteActorMotion {
    pub serial: u32,
    pub net_index: Option<u16>,
    pub race_or_rec: u16,
    pub cur: [f32; 3],
    pub target_xz: Option<[f32; 2]>,
    pub is_monster: bool,
}

/// Decodes S2C movement packets `[4, 4]` (`PlayerMove` 17B), `[4, 5]` (`MonsterMove` 14B),
/// `[4, 9]` (`PlayerFixPos` 34B), `[4, 20]` (`PlayerStop` 10B), and `[4, 21]` (`PlayerRealMove` 41B).
pub fn decode_remote_actor_motion(msg: &WireMessage) -> Result<RemoteActorMotion, PacketError> {
    let p = &msg.payload;
    match (msg.msg_type, msg.sub_type) {
        (msg_type::MOVE, 4) => {
            if p.len() < 17 {
                return Err(PacketError::TruncatedPayload {
                    msg_type: 4,
                    sub_type: 4,
                    expected: 17,
                    actual: p.len(),
                });
            }
            Ok(RemoteActorMotion {
                serial: read_u32(p, 0),
                net_index: None,
                race_or_rec: 0,
                cur: [
                    f32::from(read_i16(p, 4)),
                    f32::from(read_i16(p, 6)),
                    f32::from(read_i16(p, 8)),
                ],
                target_xz: Some([f32::from(read_i16(p, 10)), f32::from(read_i16(p, 12))]),
                is_monster: false,
            })
        }
        (msg_type::MOVE, 5) => {
            if p.len() < 14 {
                return Err(PacketError::TruncatedPayload {
                    msg_type: 4,
                    sub_type: 5,
                    expected: 14,
                    actual: p.len(),
                });
            }
            Ok(RemoteActorMotion {
                serial: read_u32(p, 0),
                net_index: None,
                race_or_rec: 0,
                cur: [
                    f32::from(read_i16(p, 4)),
                    f32::from(read_i16(p, 6)),
                    f32::from(read_i16(p, 8)),
                ],
                target_xz: Some([f32::from(read_i16(p, 10)), f32::from(read_i16(p, 12))]),
                is_monster: true,
            })
        }
        (msg_type::MOVE, 9) => {
            if p.len() < 34 {
                return Err(PacketError::TruncatedPayload {
                    msg_type: 4,
                    sub_type: 9,
                    expected: 34,
                    actual: p.len(),
                });
            }
            Ok(RemoteActorMotion {
                net_index: Some(read_u16(p, 0)),
                serial: read_u32(p, 2),
                race_or_rec: u16::from(p[8]),
                cur: [
                    f32::from(read_i16(p, 9)),
                    f32::from(read_i16(p, 11)),
                    f32::from(read_i16(p, 13)),
                ],
                target_xz: None,
                is_monster: false,
            })
        }
        (msg_type::MOVE, 20) => {
            if p.len() < 10 {
                return Err(PacketError::TruncatedPayload {
                    msg_type: 4,
                    sub_type: 20,
                    expected: 10,
                    actual: p.len(),
                });
            }
            Ok(RemoteActorMotion {
                serial: read_u32(p, 0),
                net_index: None,
                race_or_rec: 0,
                cur: [
                    f32::from(read_i16(p, 4)),
                    f32::from(read_i16(p, 6)),
                    f32::from(read_i16(p, 8)),
                ],
                target_xz: None,
                is_monster: false,
            })
        }
        (msg_type::MOVE, 21) => {
            if p.len() < 41 {
                return Err(PacketError::TruncatedPayload {
                    msg_type: 4,
                    sub_type: 21,
                    expected: 41,
                    actual: p.len(),
                });
            }
            Ok(RemoteActorMotion {
                net_index: Some(read_u16(p, 0)),
                serial: read_u32(p, 2),
                race_or_rec: u16::from(p[8]),
                cur: [
                    f32::from(read_i16(p, 9)),
                    f32::from(read_i16(p, 11)),
                    f32::from(read_i16(p, 13)),
                ],
                target_xz: Some([f32::from(read_i16(p, 15)), f32::from(read_i16(p, 17))]),
                is_monster: false,
            })
        }
        _ => Err(PacketError::UnexpectedOpcode {
            expected_type: 4,
            expected_sub: 4,
            actual_type: msg.msg_type,
            actual_sub: msg.sub_type,
        }),
    }
}

/// `[4, 3]` `_move_error_result_zocl` (13B: `u8 err_code`, `f32 cur[3]`).
pub fn decode_move_error_result(msg: &WireMessage) -> Result<(u8, [f32; 3]), PacketError> {
    let p = &msg.payload;
    if p.len() < 13 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg.msg_type,
            sub_type: msg.sub_type,
            expected: 13,
            actual: p.len(),
        });
    }
    Ok((p[0], [read_f32(p, 1), read_f32(p, 5), read_f32(p, 9)]))
}

/// `[11, 2]` `_recover_zocl` dual-mode decoder (`Vanilla415` 8B `u16[4]` vs `StatUncap32` 16B `u32[4]`).
pub fn decode_vitals_recover(
    msg: &WireMessage,
    mode: WireMode,
) -> Result<(u32, u32, u32, u32), PacketError> {
    let p = &msg.payload;
    if mode == WireMode::StatUncap32 || p.len() >= 16 {
        if p.len() < 16 {
            return Err(PacketError::TruncatedPayload {
                msg_type: 11,
                sub_type: 2,
                expected: 16,
                actual: p.len(),
            });
        }
        Ok((
            read_u32(p, 0),
            read_u32(p, 4),
            read_u32(p, 8),
            read_u32(p, 12),
        ))
    } else {
        if p.len() < 8 {
            return Err(PacketError::TruncatedPayload {
                msg_type: 11,
                sub_type: 2,
                expected: 8,
                actual: p.len(),
            });
        }
        Ok((
            u32::from(read_u16(p, 0)),
            u32::from(read_u16(p, 2)),
            u32::from(read_u16(p, 4)),
            u32::from(read_u16(p, 6)),
        ))
    }
}

/// `[102, 2]` SpeedHack server challenge (16B `u32 key[4]`, `sub_896FE0`).
pub fn decode_speed_challenge(msg: &WireMessage) -> Result<[u32; 4], PacketError> {
    let p = &msg.payload;
    if p.len() < 16 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg_type::SPEED_CHALLENGE,
            sub_type: 2,
            expected: 16,
            actual: p.len(),
        });
    }
    Ok([
        read_u32(p, 0),
        read_u32(p, 4),
        read_u32(p, 8),
        read_u32(p, 12),
    ])
}

/// `[102, 3]` SpeedHack delayed response (16B `CalcCodeKey(challenge)`, `sub_896D10`, MUST send after `>= 5000 ms`).
pub fn build_speed_challenge_response(challenge_keys: &[u32; 4]) -> WireMessage {
    let mixed = calc_code_key(challenge_keys);
    let mut payload = Vec::with_capacity(16);
    for w in mixed {
        payload.extend_from_slice(&w.to_le_bytes());
    }
    WireMessage::new(msg_type::SPEED_CHALLENGE, 3, payload)
}

// ============================================================================
// Milestone 2: Combat (`[5, x]`, `sub_582780`), Assist Buffs (`[17, x]`, `sub_57E470`),
// Multi-Channel Chat (`[2, x]`, `sub_5A3950`), and Party (`[16, x]`, `sub_55F940`)
// Verified against `ZoneServer_Regular_1_0_x64 (Default).exe.h:105323-105355` &
// `SynaptixGuard/src/shared/protocol/StatUncapProtocol.h`.
// ============================================================================

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct AttackDamageTarget {
    pub dst_id: u8,
    pub dst_serial: u32,
    pub damage: u32,
    pub active: bool,
    pub active_damage: u32,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub enum CombatResultKind {
    Normal,
    Skill {
        effect_code: u8,
        skill_index: u16,
        skill_level: u8,
    },
    Force {
        force_index: u8,
        force_level: u8,
    },
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct CombatAttackResult {
    pub kind: CombatResultKind,
    pub attacker_id: u8,
    pub attacker_serial: u32,
    pub attack_part: u8,
    pub critical: bool,
    pub wp_active: bool,
    pub targets: Vec<AttackDamageTarget>,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct AssistBuffEvent {
    pub active: bool,
    pub effect_code: u8,
    pub effect_index: u16,
    pub left_time_sec: u16,
    pub actor_serial: u32,
    pub caster_name: String,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct ChatReceiptInfo {
    pub message_type: u8,
    pub sender_serial: u32,
    pub sender_name: String,
    pub race_code: u8,
    pub text: String,
}

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct PartyMemberState {
    pub serial: u32,
    pub hp_ratio: f32,
    pub fp_ratio: f32,
    pub sp_ratio: f32,
    pub level: u8,
    pub map_index: u8,
    pub x: i16,
    pub z: i16,
    pub buff_count: u8,
}

/// `[5, 1]` `_attack_gen_request_clzo` (8B exact: `byID: u8`, `wIndex: u16`, `byAttPart: u8`, `wBulletSerial: u16`, `wEffBulletSerial: u16`).
pub fn build_attack_gen_request(
    dst_id: u8,
    dst_index: u16,
    att_part: u8,
    bullet_serial: u16,
    eff_bullet_serial: u16,
) -> WireMessage {
    let mut p = Vec::with_capacity(8);
    p.push(dst_id);
    p.extend_from_slice(&dst_index.to_le_bytes());
    p.push(att_part);
    p.extend_from_slice(&bullet_serial.to_le_bytes());
    p.extend_from_slice(&eff_bullet_serial.to_le_bytes());
    WireMessage::new(msg_type::COMBAT, 1, p)
}

/// `[5, 2]` `_attack_skill_request_clzo` (20B exact per `ZoneServer.exe.h:105333`).
pub fn build_attack_skill_request(
    dst_id: u8,
    dst_index: u16,
    effect_code: u8,
    skill_index: u16,
    bullet_serial: u16,
    area_xz: [i16; 2],
    consume_serials: [u16; 3],
    eff_bullet_serial: u16,
) -> WireMessage {
    let mut p = Vec::with_capacity(20);
    p.push(dst_id);
    p.extend_from_slice(&dst_index.to_le_bytes());
    p.push(effect_code);
    p.extend_from_slice(&skill_index.to_le_bytes());
    p.extend_from_slice(&bullet_serial.to_le_bytes());
    p.extend_from_slice(&area_xz[0].to_le_bytes());
    p.extend_from_slice(&area_xz[1].to_le_bytes());
    for cs in consume_serials {
        p.extend_from_slice(&cs.to_le_bytes());
    }
    p.extend_from_slice(&eff_bullet_serial.to_le_bytes());
    WireMessage::new(msg_type::COMBAT, 2, p)
}

/// `[5, 3]` `_attack_force_request_clzo` (17B exact per `ZoneServer.exe.h:105346`).
pub fn build_attack_force_request(
    dst_id: u8,
    dst_index: u16,
    area_xz: [i16; 2],
    force_serial: u16,
    consume_serials: [u16; 3],
    eff_bullet_serial: u16,
) -> WireMessage {
    let mut p = Vec::with_capacity(17);
    p.push(dst_id);
    p.extend_from_slice(&dst_index.to_le_bytes());
    p.extend_from_slice(&area_xz[0].to_le_bytes());
    p.extend_from_slice(&area_xz[1].to_le_bytes());
    p.extend_from_slice(&force_serial.to_le_bytes());
    for cs in consume_serials {
        p.extend_from_slice(&cs.to_le_bytes());
    }
    p.extend_from_slice(&eff_bullet_serial.to_le_bytes());
    WireMessage::new(msg_type::COMBAT, 3, p)
}

fn decode_damage_targets(
    msg_type_val: u8,
    sub_type_val: u8,
    tail: &[u8],
    list_num: u8,
    mode: WireMode,
) -> Result<Vec<AttackDamageTarget>, PacketError> {
    let count = usize::from(list_num);
    if count == 0 {
        return Ok(Vec::new());
    }
    let vanilla_len = count * 10;
    let uncap_len = count * 14;
    let use_uncap = if mode == WireMode::StatUncap32 {
        tail.len() != vanilla_len
    } else {
        tail.len() == uncap_len
    };
    let stride = if use_uncap { 14 } else { 10 };
    if tail.len() < count * stride {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg_type_val,
            sub_type: sub_type_val,
            expected: count * stride,
            actual: tail.len(),
        });
    }
    let mut out = Vec::with_capacity(count);
    for i in 0..count {
        let o = i * stride;
        if use_uncap {
            out.push(AttackDamageTarget {
                dst_id: tail[o],
                dst_serial: read_u32(tail, o + 1),
                damage: read_u32(tail, o + 5),
                active: tail[o + 9] != 0,
                active_damage: read_u32(tail, o + 10),
            });
        } else {
            out.push(AttackDamageTarget {
                dst_id: tail[o],
                dst_serial: read_u32(tail, o + 1),
                damage: u32::from(read_u16(tail, o + 5)),
                active: tail[o + 7] != 0,
                active_damage: u32::from(read_u16(tail, o + 8)),
            });
        }
    }
    Ok(out)
}

/// Decodes `[5, 7]` (`AttackGenResult` 11B+N), `[5, 8]` (`AttackSkillResult` 19B+N), and `[5, 9]` (`AttackForceResult` 15B+N).
pub fn decode_combat_attack_result(
    msg: &WireMessage,
    mode: WireMode,
) -> Result<CombatAttackResult, PacketError> {
    let p = &msg.payload;
    match (msg.msg_type, msg.sub_type) {
        (msg_type::COMBAT, 7) => {
            if p.len() < 11 {
                return Err(PacketError::TruncatedPayload {
                    msg_type: 5,
                    sub_type: 7,
                    expected: 11,
                    actual: p.len(),
                });
            }
            let targets = decode_damage_targets(5, 7, &p[11..], p[10], mode)?;
            Ok(CombatAttackResult {
                kind: CombatResultKind::Normal,
                attacker_id: p[0],
                attacker_serial: read_u32(p, 1),
                attack_part: p[5],
                critical: p[8] != 0,
                wp_active: p[9] != 0,
                targets,
            })
        }
        (msg_type::COMBAT, 8) => {
            if p.len() < 19 {
                return Err(PacketError::TruncatedPayload {
                    msg_type: 5,
                    sub_type: 8,
                    expected: 19,
                    actual: p.len(),
                });
            }
            let targets = decode_damage_targets(5, 8, &p[19..], p[18], mode)?;
            Ok(CombatAttackResult {
                kind: CombatResultKind::Skill {
                    effect_code: p[5],
                    skill_index: read_u16(p, 6),
                    skill_level: p[8],
                },
                attacker_id: p[0],
                attacker_serial: read_u32(p, 1),
                attack_part: p[9],
                critical: p[12] != 0,
                wp_active: p[17] != 0,
                targets,
            })
        }
        (msg_type::COMBAT, 9) => {
            if p.len() < 15 {
                return Err(PacketError::TruncatedPayload {
                    msg_type: 5,
                    sub_type: 9,
                    expected: 15,
                    actual: p.len(),
                });
            }
            let targets = decode_damage_targets(5, 9, &p[15..], p[14], mode)?;
            Ok(CombatAttackResult {
                kind: CombatResultKind::Force {
                    force_index: p[5],
                    force_level: p[6],
                },
                attacker_id: p[0],
                attacker_serial: read_u32(p, 1),
                attack_part: p[11],
                critical: p[12] != 0,
                wp_active: p[13] != 0,
                targets,
            })
        }
        _ => Err(PacketError::UnexpectedOpcode {
            expected_type: 5,
            expected_sub: 7,
            actual_type: msg.msg_type,
            actual_sub: msg.sub_type,
        }),
    }
}

/// `[17, 10]` `AssistInsert` continuous buff/aura insertion (25B payload).
pub fn decode_assist_insert(
    msg: &WireMessage,
    local_serial: u32,
) -> Result<AssistBuffEvent, PacketError> {
    let p = &msg.payload;
    if p.len() < 25 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg_type::ASSIST,
            sub_type: 10,
            expected: 25,
            actual: p.len(),
        });
    }
    Ok(AssistBuffEvent {
        active: true,
        effect_code: p[0],
        effect_index: read_u16(p, 1),
        left_time_sec: read_u16(p, 3),
        actor_serial: local_serial,
        caster_name: read_cstr(&p[9..25]),
    })
}

/// `[17, 11]` `AssistDelete` continuous buff/aura expiration (6B payload).
pub fn decode_assist_delete(msg: &WireMessage) -> Result<AssistBuffEvent, PacketError> {
    let p = &msg.payload;
    if p.len() < 6 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg_type::ASSIST,
            sub_type: 11,
            expected: 6,
            actual: p.len(),
        });
    }
    Ok(AssistBuffEvent {
        active: false,
        effect_code: 0,
        effect_index: read_u16(p, 0),
        left_time_sec: 0,
        actor_serial: read_u32(p, 2),
        caster_name: String::new(),
    })
}

/// `[2, sub_type]` Fixed 257B chat request (`sub_type`: `2`=Normal, `3`=Party, `4`=Guild, `7`=Cheat, `8`=Race, `11`=Map, `13`=Trade).
pub fn build_chat_text_request(sub_type: u8, text: &str) -> WireMessage {
    let bytes = chat_bytes(text);
    // [2, 20] trade chat has one byte (`bySubType`) in front of the size.
    let head = usize::from(sub_type == 20);
    let mut p = vec![0u8; head + 257];
    p[head] = (bytes.len() + 1) as u8;
    p[head + 1..head + 1 + bytes.len()].copy_from_slice(bytes);
    WireMessage::new(msg_type::CHAT, sub_type, p)
}

/// The server refuses a size of 255 and more: at most 253 bytes of text, cut between characters.
fn chat_bytes(text: &str) -> &[u8] {
    let mut end = text.len().min(253);
    while !text.is_char_boundary(end) {
        end -= 1;
    }
    &text.as_bytes()[..end]
}

/// `[2, 3]` Stock native `ChatFarRequest` whisper (`char dstName[17]` + `u8 size` + NUL-terminated text).
pub fn build_chat_whisper_request(dst_name: &str, text: &str) -> WireMessage {
    let dst_bytes = dst_name.as_bytes();
    let dst_len = dst_bytes.len().min(16);
    let txt_bytes = chat_bytes(text);
    let txt_len = txt_bytes.len();
    let mut p = vec![0u8; 18 + txt_len + 1];
    p[..dst_len].copy_from_slice(&dst_bytes[..dst_len]);
    p[17] = (txt_len + 1) as u8;
    p[18..18 + txt_len].copy_from_slice(&txt_bytes[..txt_len]);
    WireMessage::new(msg_type::CHAT, 3, p)
}

/// `[2, 99]` Stock native `ChatGuildRequest` (`u32 dwDstSerial` + `u8 bySize` + NUL-terminated text).
pub fn build_chat_guild_request(dst_serial: u32, text: &str) -> WireMessage {
    let txt_bytes = chat_bytes(text);
    let txt_len = txt_bytes.len();
    let mut p = vec![0u8; 5 + txt_len + 1];
    p[0..4].copy_from_slice(&dst_serial.to_le_bytes());
    p[4] = (txt_len + 1) as u8;
    p[5..5 + txt_len].copy_from_slice(&txt_bytes[..txt_len]);
    WireMessage::new(msg_type::CHAT, 99, p)
}

/// Decodes `[2, 10]` multi-channel chat receipt (`26B` header + `size` text) and `[2, 14]` GM notice.
pub fn decode_chat_receipt(msg: &WireMessage) -> Result<ChatReceiptInfo, PacketError> {
    let p = &msg.payload;
    match (msg.msg_type, msg.sub_type) {
        (msg_type::CHAT, 10) => {
            if p.len() < 26 {
                return Err(PacketError::TruncatedPayload {
                    msg_type: 2,
                    sub_type: 10,
                    expected: 26,
                    actual: p.len(),
                });
            }
            let txt_size = usize::from(p[25]);
            if p.len() < 26 + txt_size {
                return Err(PacketError::TruncatedPayload {
                    msg_type: 2,
                    sub_type: 10,
                    expected: 26 + txt_size,
                    actual: p.len(),
                });
            }
            Ok(ChatReceiptInfo {
                message_type: p[0],
                sender_serial: read_u32(p, 1),
                sender_name: read_cstr(&p[5..22]),
                race_code: p[22],
                // `bFiltering`: a line of another race, which is not to be read.
                text: if p[23] != 0 { String::new() } else { read_cstr(&p[26..26 + txt_size]) },
            })
        }
        // Guild, race, trade and leader lines: race before serial, then sub type and size.
        (msg_type::CHAT, 11) => {
            let size = p.get(25).copied().map(usize::from);
            let Some(size) = size.filter(|n| p.len() >= 26 + n) else {
                return Err(PacketError::TruncatedPayload {
                    msg_type: 2,
                    sub_type: 11,
                    expected: 26 + size.unwrap_or(0),
                    actual: p.len(),
                });
            };
            Ok(ChatReceiptInfo {
                message_type: p[0],
                sender_serial: read_u32(p, 2),
                sender_name: read_cstr(&p[6..23]),
                race_code: p[1],
                text: read_cstr(&p[26..26 + size]),
            })
        }
        // One byte refusals: whisper not delivered, chat locked, guild chat refused.
        (msg_type::CHAT, sub @ (4 | 12 | 100)) => {
            let code = p.first().copied().unwrap_or(0);
            let text = match (sub, code) {
                (4, 0) => "The whisper did not arrive.".to_owned(),
                (4, _) => "That player does not take your whispers.".to_owned(),
                (12, 0) => "You may chat again.".to_owned(),
                (12, _) => "You may not chat for now.".to_owned(),
                _ => format!("Guild chat refused (code {code})."),
            };
            Ok(ChatReceiptInfo {
                message_type: 255,
                sender_serial: 0,
                sender_name: "SYSTEM".to_owned(),
                race_code: 0,
                text,
            })
        }
        (msg_type::CHAT, 14) => {
            if p.len() < 2 {
                return Err(PacketError::TruncatedPayload {
                    msg_type: 2,
                    sub_type: 14,
                    expected: 2,
                    actual: p.len(),
                });
            }
            Ok(ChatReceiptInfo {
                message_type: 0,
                sender_serial: 0,
                sender_name: "GM".to_string(),
                race_code: 0xFF,
                text: read_cstr(&p[2..]),
            })
        }
        _ => Err(PacketError::UnexpectedOpcode {
            expected_type: 2,
            expected_sub: 10,
            actual_type: msg.msg_type,
            actual_sub: msg.sub_type,
        }),
    }
}

/// `[16, 1]` Party invite request (2B `dst_index: u16`).
pub fn build_party_invite_request(dst_index: u16) -> WireMessage {
    WireMessage::new(msg_type::PARTY, 1, dst_index.to_le_bytes().to_vec())
}

/// `[16, 9]` Party leave self request (0B payload).
pub fn build_party_leave_request() -> WireMessage {
    WireMessage::new(msg_type::PARTY, 9, Vec::new())
}

/// `[16, 19]` Party member vitals/location sync (17B payload).
pub fn decode_party_member_update(msg: &WireMessage) -> Result<PartyMemberState, PacketError> {
    let p = &msg.payload;
    if p.len() < 17 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg_type::PARTY,
            sub_type: 19,
            expected: 17,
            actual: p.len(),
        });
    }
    Ok(PartyMemberState {
        serial: read_u32(p, 0),
        hp_ratio: (f32::from(read_u16(p, 4)) / 10_000.0).clamp(0.0, 1.0),
        fp_ratio: (f32::from(read_u16(p, 6)) / 10_000.0).clamp(0.0, 1.0),
        sp_ratio: (f32::from(read_u16(p, 8)) / 10_000.0).clamp(0.0, 1.0),
        level: p[10],
        map_index: p[11],
        x: read_i16(p, 12),
        z: read_i16(p, 14),
        buff_count: p[16],
    })
}

/// `[8, 2]` `_move_potal_result_zocl` decoded result.
#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct MapPortalMoveResult {
    pub err_code: u8,
    pub map_index: u8,
    pub target_pos: [f32; 3],
}

/// `[8, 1]` `_move_potal_request_clzo` (7B AoP 4.15 payload: `u8 portal_index` + `u16 consume_serial[3]`).
pub fn build_move_portal_request(portal_index: u8, consume_serials: [u16; 3]) -> WireMessage {
    let mut p = Vec::with_capacity(7);
    p.push(portal_index);
    for s in consume_serials {
        p.extend_from_slice(&s.to_le_bytes());
    }
    WireMessage::new(msg_type::MAP, 1, p)
}

/// `[8, 2]` `_move_potal_result_zocl` (`u8 err_code`, and on `err_code == 0`: `u8 map_index` + `f32 start_pos[3]`).
pub fn decode_move_portal_result(msg: &WireMessage) -> Result<MapPortalMoveResult, PacketError> {
    if msg.msg_type != msg_type::MAP || msg.sub_type != 2 {
        return Err(PacketError::UnexpectedOpcode {
            expected_type: msg_type::MAP,
            expected_sub: 2,
            actual_type: msg.msg_type,
            actual_sub: msg.sub_type,
        });
    }
    let p = &msg.payload;
    if p.is_empty() {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg_type::MAP,
            sub_type: 2,
            expected: 1,
            actual: 0,
        });
    }
    let err_code = p[0];
    if err_code != 0 {
        return Ok(MapPortalMoveResult {
            err_code,
            map_index: if p.len() > 1 { p[1] } else { 0 },
            target_pos: [0.0, 0.0, 0.0],
        });
    }
    if p.len() < 14 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg_type::MAP,
            sub_type: 2,
            expected: 14,
            actual: p.len(),
        });
    }
    Ok(MapPortalMoveResult {
        err_code: 0,
        map_index: p[1],
        target_pos: [read_f32(p, 2), read_f32(p, 6), read_f32(p, 10)],
    })
}

// ============================================================================
// Server Atmosphere / World Time / Weather / Chip War Sync (`msg_type = 251`)
// Matches `godot/scripts/world/atmosphere/atmosphere_director.gd` contract v1.
// ============================================================================

/// `[251, 1]` Server -> Client world clock synchronization.
#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct WorldTimeSync {
    pub version: u8,
    pub day_fraction: f32,
    pub day_length_sec: f32,
    pub slew: bool,
    pub server_unix_ms: Option<u64>,
}

/// `[251, 2]` Server -> Client weather state synchronization.
#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct WeatherStateSync {
    pub version: u8,
    pub state_id: String,
    pub intensity: f32,
    pub transition_sec: f32,
    pub seed: Option<u32>,
    pub map_id: Option<String>,
}

/// `[251, 3]` Server -> Client Crag Mine Chip War sky synchronization.
#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct ChipWarPhaseSync {
    pub version: u8,
    pub phase: u8,
    pub progress: f32,
    pub winner_faction: i8,
    pub map_id: Option<String>,
}

/// `[251, 4]` Server -> Client combined atmosphere snapshot (bitmask-optional fields).
#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct AtmosphereSnapshot {
    pub version: u8,
    pub server_unix_ms: Option<u64>,
    pub day_fraction: Option<f32>,
    pub day_length_s: Option<f32>,
    pub map_id: Option<String>,
    pub weather_id: Option<String>,
    pub intensity: Option<f32>,
    pub transition_s: Option<f32>,
    pub seed: Option<u32>,
    pub war_phase: Option<u8>,
    pub war_progress: Option<f32>,
    pub war_winner: Option<i8>,
}

fn sanitize_finite_f32(v: f32, default_val: f32, min_v: f32, max_v: f32) -> f32 {
    if v.is_finite() {
        v.clamp(min_v, max_v)
    } else {
        default_val
    }
}

fn write_len_prefixed_utf8(out: &mut Vec<u8>, s: &str, max_len: usize) {
    let bytes = s.as_bytes();
    let n = bytes.len().min(max_len).min(255);
    out.push(n as u8);
    out.extend_from_slice(&bytes[..n]);
}

fn read_len_prefixed_utf8(
    p: &[u8],
    cursor: &mut usize,
    max_len: usize,
    sub_type: u8,
    reason: &'static str,
) -> Result<String, PacketError> {
    if *cursor >= p.len() {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg_type::ATMOSPHERE,
            sub_type,
            expected: *cursor + 1,
            actual: p.len(),
        });
    }
    let len = usize::from(p[*cursor]);
    *cursor += 1;
    if len > max_len {
        return Err(PacketError::MalformedPayload {
            msg_type: msg_type::ATMOSPHERE,
            sub_type,
            reason,
        });
    }
    if *cursor + len > p.len() {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg_type::ATMOSPHERE,
            sub_type,
            expected: *cursor + len,
            actual: p.len(),
        });
    }
    let s = String::from_utf8_lossy(&p[*cursor..*cursor + len]).into_owned();
    *cursor += len;
    Ok(s)
}

/// `[251, 1]` Builds a 18B `WorldTimeSync` wire message.
pub fn build_world_time_sync(sync: &WorldTimeSync) -> WireMessage {
    let mut p = Vec::with_capacity(18);
    let mut flags: u8 = 0;
    if sync.slew {
        flags |= 0x01;
    }
    if sync.server_unix_ms.is_some() {
        flags |= 0x02;
    }
    p.push(ATMOSPHERE_CONTRACT_VERSION);
    p.push(flags);
    p.extend_from_slice(&sanitize_finite_f32(sync.day_fraction, 0.5, 0.0, 1.0).to_le_bytes());
    p.extend_from_slice(
        &sanitize_finite_f32(sync.day_length_sec, 6000.0, 60.0, 864_000.0).to_le_bytes(),
    );
    p.extend_from_slice(&sync.server_unix_ms.unwrap_or(0).to_le_bytes());
    WireMessage::new(msg_type::ATMOSPHERE, 1, p)
}

/// `[251, 1]` Decodes a 18B `WorldTimeSync` wire message.
pub fn decode_world_time_sync(msg: &WireMessage) -> Result<WorldTimeSync, PacketError> {
    if msg.msg_type != msg_type::ATMOSPHERE || msg.sub_type != 1 {
        return Err(PacketError::UnexpectedOpcode {
            expected_type: msg_type::ATMOSPHERE,
            expected_sub: 1,
            actual_type: msg.msg_type,
            actual_sub: msg.sub_type,
        });
    }
    let p = &msg.payload;
    if p.len() < 18 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg_type::ATMOSPHERE,
            sub_type: 1,
            expected: 18,
            actual: p.len(),
        });
    }
    let version = p[0];
    if version != ATMOSPHERE_CONTRACT_VERSION {
        return Err(PacketError::UnsupportedVersion {
            msg_type: msg_type::ATMOSPHERE,
            sub_type: 1,
            expected: ATMOSPHERE_CONTRACT_VERSION,
            actual: version,
        });
    }
    let flags = p[1];
    let slew = (flags & 0x01) != 0;
    let has_unix = (flags & 0x02) != 0;
    let day_fraction = sanitize_finite_f32(read_f32(p, 2), 0.5, 0.0, 1.0);
    let day_length_sec = sanitize_finite_f32(read_f32(p, 6), 6000.0, 60.0, 864_000.0);
    let raw_unix = read_u64(p, 10);
    let server_unix_ms = if has_unix && raw_unix > 0 {
        Some(raw_unix)
    } else {
        None
    };
    Ok(WorldTimeSync {
        version,
        day_fraction,
        day_length_sec,
        slew,
        server_unix_ms,
    })
}

/// `[251, 2]` Builds a `WeatherStateSync` wire message.
pub fn build_weather_state_sync(sync: &WeatherStateSync) -> WireMessage {
    let mut p = Vec::with_capacity(32);
    let flags: u8 = if sync.seed.is_some() { 0x01 } else { 0x00 };
    p.push(ATMOSPHERE_CONTRACT_VERSION);
    p.push(flags);
    p.extend_from_slice(&sanitize_finite_f32(sync.intensity, 1.0, 0.0, 1.0).to_le_bytes());
    p.extend_from_slice(&sanitize_finite_f32(sync.transition_sec, 20.0, 0.0, 600.0).to_le_bytes());
    p.extend_from_slice(&sync.seed.unwrap_or(0).to_le_bytes());
    write_len_prefixed_utf8(&mut p, sync.state_id.trim(), 32);
    write_len_prefixed_utf8(&mut p, sync.map_id.as_deref().unwrap_or("").trim(), 64);
    WireMessage::new(msg_type::ATMOSPHERE, 2, p)
}

/// `[251, 2]` Decodes a `WeatherStateSync` wire message.
pub fn decode_weather_state_sync(msg: &WireMessage) -> Result<WeatherStateSync, PacketError> {
    if msg.msg_type != msg_type::ATMOSPHERE || msg.sub_type != 2 {
        return Err(PacketError::UnexpectedOpcode {
            expected_type: msg_type::ATMOSPHERE,
            expected_sub: 2,
            actual_type: msg.msg_type,
            actual_sub: msg.sub_type,
        });
    }
    let p = &msg.payload;
    if p.len() < 16 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg_type::ATMOSPHERE,
            sub_type: 2,
            expected: 16,
            actual: p.len(),
        });
    }
    let version = p[0];
    if version != ATMOSPHERE_CONTRACT_VERSION {
        return Err(PacketError::UnsupportedVersion {
            msg_type: msg_type::ATMOSPHERE,
            sub_type: 2,
            expected: ATMOSPHERE_CONTRACT_VERSION,
            actual: version,
        });
    }
    let flags = p[1];
    let intensity = sanitize_finite_f32(read_f32(p, 2), 1.0, 0.0, 1.0);
    let transition_sec = sanitize_finite_f32(read_f32(p, 6), 20.0, 0.0, 600.0);
    let raw_seed = read_u32(p, 10);
    let seed = if (flags & 0x01) != 0 { Some(raw_seed) } else { None };
    let mut cursor = 14usize;
    let state_id = read_len_prefixed_utf8(p, &mut cursor, 32, 2, "weather state_id exceeds 32 bytes")?;
    let map_raw = read_len_prefixed_utf8(p, &mut cursor, 64, 2, "map_id exceeds 64 bytes")?;
    let map_id = if map_raw.is_empty() { None } else { Some(map_raw) };
    Ok(WeatherStateSync {
        version,
        state_id,
        intensity,
        transition_sec,
        seed,
        map_id,
    })
}

/// `[251, 3]` Builds a `ChipWarPhaseSync` wire message.
pub fn build_chip_war_phase_sync(sync: &ChipWarPhaseSync) -> WireMessage {
    let mut p = Vec::with_capacity(24);
    p.push(ATMOSPHERE_CONTRACT_VERSION);
    p.push(sync.phase.min(4));
    p.push(sync.winner_faction.clamp(-1, 2) as u8);
    p.push(0u8);
    p.extend_from_slice(&sanitize_finite_f32(sync.progress, 0.0, 0.0, 1.0).to_le_bytes());
    write_len_prefixed_utf8(&mut p, sync.map_id.as_deref().unwrap_or("").trim(), 64);
    WireMessage::new(msg_type::ATMOSPHERE, 3, p)
}

/// `[251, 3]` Decodes a `ChipWarPhaseSync` wire message.
pub fn decode_chip_war_phase_sync(msg: &WireMessage) -> Result<ChipWarPhaseSync, PacketError> {
    if msg.msg_type != msg_type::ATMOSPHERE || msg.sub_type != 3 {
        return Err(PacketError::UnexpectedOpcode {
            expected_type: msg_type::ATMOSPHERE,
            expected_sub: 3,
            actual_type: msg.msg_type,
            actual_sub: msg.sub_type,
        });
    }
    let p = &msg.payload;
    if p.len() < 9 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg_type::ATMOSPHERE,
            sub_type: 3,
            expected: 9,
            actual: p.len(),
        });
    }
    let version = p[0];
    if version != ATMOSPHERE_CONTRACT_VERSION {
        return Err(PacketError::UnsupportedVersion {
            msg_type: msg_type::ATMOSPHERE,
            sub_type: 3,
            expected: ATMOSPHERE_CONTRACT_VERSION,
            actual: version,
        });
    }
    let phase = p[1].min(4);
    let winner_faction = (p[2] as i8).clamp(-1, 2);
    let progress = sanitize_finite_f32(read_f32(p, 4), 0.0, 0.0, 1.0);
    let mut cursor = 8usize;
    let map_raw = read_len_prefixed_utf8(p, &mut cursor, 64, 3, "map_id exceeds 64 bytes")?;
    let map_id = if map_raw.is_empty() { None } else { Some(map_raw) };
    Ok(ChipWarPhaseSync {
        version,
        phase,
        progress,
        winner_faction,
        map_id,
    })
}

/// `[251, 4]` Builds a combined bitmask-encoded `AtmosphereSnapshot` wire message.
pub fn build_atmosphere_snapshot(snap: &AtmosphereSnapshot) -> WireMessage {
    let mut mask: u16 = 0;
    if snap.server_unix_ms.is_some() {
        mask |= 0x0001;
    }
    if snap.day_fraction.is_some() || snap.day_length_s.is_some() {
        mask |= 0x0002;
    }
    if snap.map_id.as_deref().is_some_and(|s| !s.trim().is_empty()) {
        mask |= 0x0004;
    }
    if snap.weather_id.is_some() {
        mask |= 0x0008;
    }
    if snap.seed.is_some() {
        mask |= 0x0010;
    }
    if snap.war_phase.is_some() {
        mask |= 0x0020;
    }

    let mut p = Vec::with_capacity(64);
    p.push(ATMOSPHERE_CONTRACT_VERSION);
    p.extend_from_slice(&mask.to_le_bytes());
    if (mask & 0x0001) != 0 {
        p.extend_from_slice(&snap.server_unix_ms.unwrap_or(0).to_le_bytes());
    }
    if (mask & 0x0002) != 0 {
        p.extend_from_slice(
            &sanitize_finite_f32(snap.day_fraction.unwrap_or(0.5), 0.5, 0.0, 1.0).to_le_bytes(),
        );
        p.extend_from_slice(
            &sanitize_finite_f32(snap.day_length_s.unwrap_or(6000.0), 6000.0, 60.0, 864_000.0)
                .to_le_bytes(),
        );
    }
    if (mask & 0x0004) != 0 {
        write_len_prefixed_utf8(&mut p, snap.map_id.as_deref().unwrap_or("").trim(), 64);
    }
    if (mask & 0x0008) != 0 {
        write_len_prefixed_utf8(&mut p, snap.weather_id.as_deref().unwrap_or("auto").trim(), 32);
        p.extend_from_slice(
            &sanitize_finite_f32(snap.intensity.unwrap_or(1.0), 1.0, 0.0, 1.0).to_le_bytes(),
        );
        p.extend_from_slice(
            &sanitize_finite_f32(snap.transition_s.unwrap_or(20.0), 20.0, 0.0, 600.0).to_le_bytes(),
        );
    }
    if (mask & 0x0010) != 0 {
        p.extend_from_slice(&snap.seed.unwrap_or(0).to_le_bytes());
    }
    if (mask & 0x0020) != 0 {
        p.push(snap.war_phase.unwrap_or(0).min(4));
        p.extend_from_slice(
            &sanitize_finite_f32(snap.war_progress.unwrap_or(0.0), 0.0, 0.0, 1.0).to_le_bytes(),
        );
        p.push(snap.war_winner.unwrap_or(-1).clamp(-1, 2) as u8);
    }
    WireMessage::new(msg_type::ATMOSPHERE, 4, p)
}

/// `[251, 4]` Decodes a combined bitmask-encoded `AtmosphereSnapshot` wire message.
pub fn decode_atmosphere_snapshot(msg: &WireMessage) -> Result<AtmosphereSnapshot, PacketError> {
    if msg.msg_type != msg_type::ATMOSPHERE || msg.sub_type != 4 {
        return Err(PacketError::UnexpectedOpcode {
            expected_type: msg_type::ATMOSPHERE,
            expected_sub: 4,
            actual_type: msg.msg_type,
            actual_sub: msg.sub_type,
        });
    }
    let p = &msg.payload;
    if p.len() < 3 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg_type::ATMOSPHERE,
            sub_type: 4,
            expected: 3,
            actual: p.len(),
        });
    }
    let version = p[0];
    if version != ATMOSPHERE_CONTRACT_VERSION {
        return Err(PacketError::UnsupportedVersion {
            msg_type: msg_type::ATMOSPHERE,
            sub_type: 4,
            expected: ATMOSPHERE_CONTRACT_VERSION,
            actual: version,
        });
    }
    let mask = read_u16(p, 1);
    let mut cursor = 3usize;
    let mut snap = AtmosphereSnapshot {
        version,
        server_unix_ms: None,
        day_fraction: None,
        day_length_s: None,
        map_id: None,
        weather_id: None,
        intensity: None,
        transition_s: None,
        seed: None,
        war_phase: None,
        war_progress: None,
        war_winner: None,
    };

    if (mask & 0x0001) != 0 {
        if cursor + 8 > p.len() {
            return Err(PacketError::TruncatedPayload {
                msg_type: msg_type::ATMOSPHERE,
                sub_type: 4,
                expected: cursor + 8,
                actual: p.len(),
            });
        }
        let unix = read_u64(p, cursor);
        cursor += 8;
        if unix > 0 {
            snap.server_unix_ms = Some(unix);
        }
    }
    if (mask & 0x0002) != 0 {
        if cursor + 8 > p.len() {
            return Err(PacketError::TruncatedPayload {
                msg_type: msg_type::ATMOSPHERE,
                sub_type: 4,
                expected: cursor + 8,
                actual: p.len(),
            });
        }
        snap.day_fraction = Some(sanitize_finite_f32(read_f32(p, cursor), 0.5, 0.0, 1.0));
        snap.day_length_s = Some(sanitize_finite_f32(
            read_f32(p, cursor + 4),
            6000.0,
            60.0,
            864_000.0,
        ));
        cursor += 8;
    }
    if (mask & 0x0004) != 0 {
        let mid = read_len_prefixed_utf8(p, &mut cursor, 64, 4, "map_id exceeds 64 bytes")?;
        if !mid.is_empty() {
            snap.map_id = Some(mid);
        }
    }
    if (mask & 0x0008) != 0 {
        let wid = read_len_prefixed_utf8(p, &mut cursor, 32, 4, "weather_id exceeds 32 bytes")?;
        if cursor + 8 > p.len() {
            return Err(PacketError::TruncatedPayload {
                msg_type: msg_type::ATMOSPHERE,
                sub_type: 4,
                expected: cursor + 8,
                actual: p.len(),
            });
        }
        snap.weather_id = Some(wid);
        snap.intensity = Some(sanitize_finite_f32(read_f32(p, cursor), 1.0, 0.0, 1.0));
        snap.transition_s = Some(sanitize_finite_f32(read_f32(p, cursor + 4), 20.0, 0.0, 600.0));
        cursor += 8;
    }
    if (mask & 0x0010) != 0 {
        if cursor + 4 > p.len() {
            return Err(PacketError::TruncatedPayload {
                msg_type: msg_type::ATMOSPHERE,
                sub_type: 4,
                expected: cursor + 4,
                actual: p.len(),
            });
        }
        snap.seed = Some(read_u32(p, cursor));
        cursor += 4;
    }
    if (mask & 0x0020) != 0 {
        if cursor + 6 > p.len() {
            return Err(PacketError::TruncatedPayload {
                msg_type: msg_type::ATMOSPHERE,
                sub_type: 4,
                expected: cursor + 6,
                actual: p.len(),
            });
        }
        snap.war_phase = Some(p[cursor].min(4));
        snap.war_progress = Some(sanitize_finite_f32(read_f32(p, cursor + 1), 0.0, 0.0, 1.0));
        snap.war_winner = Some((p[cursor + 5] as i8).clamp(-1, 2));
    }

    Ok(snap)
}

/// `[251, 10]` Client -> Server optional atmosphere resync pull request.
pub fn build_atmosphere_sync_request(map_id: &str) -> WireMessage {
    let mut p = Vec::with_capacity(2 + map_id.len().min(64));
    p.push(ATMOSPHERE_CONTRACT_VERSION);
    write_len_prefixed_utf8(&mut p, map_id.trim(), 64);
    WireMessage::new(msg_type::ATMOSPHERE, 10, p)
}

// ============================================================================
// Milestone S1: Lobby Commands, Inventory Download, ItemBox/Player Destroy,
// and `[251, 11]` ServerCapabilities (OQ-04)
// ============================================================================

pub const CAP_FLAG_STAT_UNCAP32: u16 = 0x0001;
pub const CAP_FLAG_RELIC_COLLECTION: u16 = 0x0002;
pub const CAP_FLAG_ATMOSPHERE_SYNC: u16 = 0x0004;

/// `[251, 11]` Server -> Modern Client capability advertisement (9B fixed payload).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct ServerCapabilities {
    pub contract_version: u8,
    pub wire_mode: u8,
    pub max_party_size: u8,
    pub flags: u16,
    pub protocol_version: u32,
}

impl ServerCapabilities {
    pub fn stat_uncap32(&self) -> bool {
        (self.flags & CAP_FLAG_STAT_UNCAP32) != 0
    }
    pub fn relic_collection(&self) -> bool {
        (self.flags & CAP_FLAG_RELIC_COLLECTION) != 0
    }
    pub fn atmosphere_sync(&self) -> bool {
        (self.flags & CAP_FLAG_ATMOSPHERE_SYNC) != 0
    }
}

/// `[251, 11]` Builds a 9B `ServerCapabilities` wire message.
pub fn build_server_capabilities(cap: &ServerCapabilities) -> WireMessage {
    let mut p = Vec::with_capacity(9);
    p.push(cap.contract_version);
    p.push(cap.wire_mode);
    p.push(cap.max_party_size);
    p.extend_from_slice(&cap.flags.to_le_bytes());
    p.extend_from_slice(&cap.protocol_version.to_le_bytes());
    WireMessage::new(msg_type::ATMOSPHERE, 11, p)
}

/// `[251, 11]` Decodes a 9B `ServerCapabilities` wire message.
pub fn decode_server_capabilities(msg: &WireMessage) -> Result<ServerCapabilities, PacketError> {
    if msg.msg_type != msg_type::ATMOSPHERE || msg.sub_type != 11 {
        return Err(PacketError::UnexpectedOpcode {
            expected_type: msg_type::ATMOSPHERE,
            expected_sub: 11,
            actual_type: msg.msg_type,
            actual_sub: msg.sub_type,
        });
    }
    let p = &msg.payload;
    if p.len() < 9 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg_type::ATMOSPHERE,
            sub_type: 11,
            expected: 9,
            actual: p.len(),
        });
    }
    let contract_version = p[0];
    if contract_version != ATMOSPHERE_CONTRACT_VERSION {
        return Err(PacketError::UnsupportedVersion {
            msg_type: msg_type::ATMOSPHERE,
            sub_type: 11,
            expected: ATMOSPHERE_CONTRACT_VERSION,
            actual: contract_version,
        });
    }
    Ok(ServerCapabilities {
        contract_version,
        wire_mode: p[1],
        max_party_size: p[2],
        flags: read_u16(p, 3),
        protocol_version: read_u32(p, 5),
    })
}

/// `[1, 10]` `_add_char_request_zone` (28B payload: `u8 slot` + `char[17] name` + `u8 race_sex` + `char[5] class_code` + `u32 base_shape`).
pub fn build_create_char_request(
    slot_index: u8,
    char_name: &str,
    race_sex_code: u8,
    class_code: &str,
    base_shape: u32,
) -> WireMessage {
    let mut p = vec![0u8; 28];
    p[0] = slot_index;
    let name_bytes = char_name.as_bytes();
    let name_len = name_bytes.len().min(16);
    p[1..1 + name_len].copy_from_slice(&name_bytes[..name_len]);
    p[18] = race_sex_code;
    let cls_bytes = class_code.as_bytes();
    let cls_len = cls_bytes.len().min(4);
    p[19..19 + cls_len].copy_from_slice(&cls_bytes[..cls_len]);
    p[24..28].copy_from_slice(&base_shape.to_le_bytes());
    WireMessage::new(msg_type::SYSTEM, 10, p)
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct CreateCharOutcome {
    pub ret_code: u8,
    pub slot_index: u8,
}

/// `[1, 11]` `_add_char_result_zone` (2B payload).
pub fn decode_create_char_result(msg: &WireMessage) -> Result<CreateCharOutcome, PacketError> {
    let p = &msg.payload;
    if p.len() < 2 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg.msg_type,
            sub_type: msg.sub_type,
            expected: 2,
            actual: p.len(),
        });
    }
    Ok(CreateCharOutcome {
        ret_code: p[0],
        slot_index: p[1],
    })
}

/// `[1, 12]` `_del_char_request_zone` (1B `slot_index`).
pub fn build_delete_char_request(slot_index: u8) -> WireMessage {
    WireMessage::new(msg_type::SYSTEM, 12, vec![slot_index])
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct DeleteCharOutcome {
    pub ret_code: u8,
    pub slot_index: u8,
}

/// `[1, 13]` `_del_char_result_zone` (2B payload).
pub fn decode_delete_char_result(msg: &WireMessage) -> Result<DeleteCharOutcome, PacketError> {
    let p = &msg.payload;
    if p.len() < 2 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg.msg_type,
            sub_type: msg.sub_type,
            expected: 2,
            actual: p.len(),
        });
    }
    Ok(DeleteCharOutcome {
        ret_code: p[0],
        slot_index: p[1],
    })
}

/// `[1, 6]` `_move_lobby_request_zone` (0B payload).
pub fn build_move_lobby_request() -> WireMessage {
    WireMessage::new(msg_type::SYSTEM, 6, vec![0])
}

/// `[1, 7]` `_move_lobby_result_zone` (1B `ret_code`).
pub fn decode_move_lobby_result(msg: &WireMessage) -> Result<u8, PacketError> {
    let p = &msg.payload;
    if p.is_empty() {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg.msg_type,
            sub_type: msg.sub_type,
            expected: 1,
            actual: 0,
        });
    }
    Ok(p[0])
}

/// `[3, 41]` `_exit_save_data_request_clzo` (0B payload — clean world logout & save).
pub fn build_exit_world_request() -> WireMessage {
    WireMessage::new(msg_type::INIT, 41, Vec::new())
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct InventoryItemSlot {
    pub table_code: u8,
    pub item_index: u16,
    pub dur_point: u64,
    pub client_index: i8,
    pub upt_info: u32,
    pub cs_method: u8,
    pub t: u32,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct InventoryDownloadResult {
    pub ret_code: u8,
    pub bag_num: u8,
    pub items: Vec<InventoryItemSlot>,
}

/// `[3, 6]` `_inven_download_result_zocl` (`1B` on error, or `3 + 21 * count` on success).
pub fn decode_inven_download_result(
    msg: &WireMessage,
) -> Result<InventoryDownloadResult, PacketError> {
    let p = &msg.payload;
    if p.is_empty() {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg.msg_type,
            sub_type: msg.sub_type,
            expected: 1,
            actual: 0,
        });
    }
    if p[0] != 0 {
        return Ok(InventoryDownloadResult {
            ret_code: p[0],
            bag_num: 0,
            items: Vec::new(),
        });
    }
    if p.len() < 3 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg.msg_type,
            sub_type: msg.sub_type,
            expected: 3,
            actual: p.len(),
        });
    }
    let bag_num = p[1];
    let count = usize::from(p[2]).min(100);
    let expected = 3 + count * 21;
    if p.len() < expected {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg.msg_type,
            sub_type: msg.sub_type,
            expected,
            actual: p.len(),
        });
    }
    let mut items = Vec::with_capacity(count);
    for i in 0..count {
        let o = 3 + i * 21;
        items.push(InventoryItemSlot {
            table_code: p[o],
            item_index: read_u16(p, o + 1),
            dur_point: read_u64(p, o + 3),
            client_index: p[o + 11] as i8,
            upt_info: read_u32(p, o + 12),
            cs_method: p[o + 16],
            t: read_u32(p, o + 17),
        });
    }
    Ok(InventoryDownloadResult {
        ret_code: 0,
        bag_num,
        items,
    })
}

#[derive(Debug, Clone, Copy, PartialEq, Serialize, Deserialize)]
pub struct ItemBoxAppeared {
    pub item_table_code: u8,
    pub item_rec_index: u16,
    pub amount: u8,
    pub box_index: u16,
    pub owner_serial: u32,
    pub dumper_id: u8,
    pub dumper_index: u16,
    pub dumper_serial: u32,
    pub state: u8,
    pub pos: [f32; 3],
    pub thrower_race: u8,
}

/// `[3, 20]` `_itembox_create_zocl` (25B payload).
pub fn decode_itembox_create(msg: &WireMessage) -> Result<ItemBoxAppeared, PacketError> {
    let p = &msg.payload;
    if p.len() < 25 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg.msg_type,
            sub_type: msg.sub_type,
            expected: 25,
            actual: p.len(),
        });
    }
    Ok(ItemBoxAppeared {
        item_table_code: p[0],
        item_rec_index: read_u16(p, 1),
        amount: p[3],
        box_index: read_u16(p, 4),
        owner_serial: read_u32(p, 6),
        dumper_id: p[10],
        dumper_index: read_u16(p, 11),
        dumper_serial: read_u32(p, 13),
        state: p[17],
        pos: [
            f32::from(read_i16(p, 18)),
            f32::from(read_i16(p, 20)),
            f32::from(read_i16(p, 22)),
        ],
        thrower_race: p[24],
    })
}

/// `[3, 28]` `_itembox_destroy_zocl` (2B `box_index`).
pub fn decode_itembox_destroy(msg: &WireMessage) -> Result<u16, PacketError> {
    let p = &msg.payload;
    if p.len() < 2 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg.msg_type,
            sub_type: msg.sub_type,
            expected: 2,
            actual: p.len(),
        });
    }
    Ok(read_u16(p, 0))
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct PlayerGone {
    pub net_index: u16,
    pub serial: u32,
    pub state: u8,
}

/// `[3, 22]` `_player_destroy_zocl` (7B payload).
pub fn decode_player_destroy(msg: &WireMessage) -> Result<PlayerGone, PacketError> {
    let p = &msg.payload;
    if p.len() < 7 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg.msg_type,
            sub_type: msg.sub_type,
            expected: 7,
            actual: p.len(),
        });
    }
    Ok(PlayerGone {
        net_index: read_u16(p, 0),
        serial: read_u32(p, 2),
        state: p[6],
    })
}

// --- Milestone S2: Combat Errors, Assist Buffs/Skills, Revival, EXP/Level/Class & Loot Pickup ---

/// `[17, 1]` `_force_request_clzo` (16B: `u16 force_serial` + `u8 dst_id` + `u16 dst_index` + `u32 dst_serial` + `u8 att_serial` + `[u16; 3] consume`).
/// Note: `force_serial` is the Force item/record index (`Force.dat` `m_dwIndex`), NOT a hardcoded `7`.
pub fn build_force_buff_request(
    force_serial: u16,
    dst_id: u8,
    dst_index: u16,
    dst_serial: u32,
) -> WireMessage {
    let mut p = Vec::with_capacity(16);
    p.extend_from_slice(&force_serial.to_le_bytes());
    p.push(dst_id);
    p.extend_from_slice(&dst_index.to_le_bytes());
    p.extend_from_slice(&dst_serial.to_le_bytes());
    p.push(0u8);
    for _ in 0..3 {
        p.extend_from_slice(&0xFFFFu16.to_le_bytes());
    }
    WireMessage::new(msg_type::ASSIST, 1, p)
}

/// `[17, 4]` `_skill_request_clzo` / `[17, 7]` `_class_skill_request_clzo` (16B).
pub fn build_skill_buff_request(
    sub_type: u8,
    skill_index: u16,
    dst_id: u8,
    dst_index: u16,
    dst_serial: u32,
) -> WireMessage {
    let mut p = Vec::with_capacity(16);
    p.extend_from_slice(&skill_index.to_le_bytes());
    p.push(dst_id);
    p.extend_from_slice(&dst_index.to_le_bytes());
    p.extend_from_slice(&dst_serial.to_le_bytes());
    p.push(0u8);
    for _ in 0..3 {
        p.extend_from_slice(&0xFFFFu16.to_le_bytes());
    }
    WireMessage::new(msg_type::ASSIST, sub_type, p)
}

/// `[17, 110]` `_effect_cancel_request_zocl` (8B).
pub fn build_effect_cancel_request(cont_type: u8, effect_code: u16) -> WireMessage {
    let mut p = Vec::with_capacity(8);
    p.push(cont_type);
    p.push(0u8);
    p.extend_from_slice(&effect_code.to_le_bytes());
    p.extend_from_slice(&0u32.to_le_bytes());
    WireMessage::new(msg_type::ASSIST, 110, p)
}

/// `[3, 37]` `_player_revival_request_clzo` (0B).
pub fn build_revival_request() -> WireMessage {
    WireMessage::new(msg_type::INIT, 37, Vec::new())
}

/// `[7, 2]` `_itembox_take_request_clzo` (4B: `u16 box_index`, `u16 add_serial`).
pub fn build_itembox_take_request(box_index: u16, add_serial: u16) -> WireMessage {
    let mut p = Vec::with_capacity(4);
    p.extend_from_slice(&box_index.to_le_bytes());
    p.extend_from_slice(&add_serial.to_le_bytes());
    WireMessage::new(msg_type::ITEM, 2, p)
}

/// `[11, 6]` `SelectClassRequest` (2B `u16 class_index`).
pub fn build_select_class_request(class_index: u16, reward_item: u8) -> WireMessage {
    let mut p = class_index.to_le_bytes().to_vec();
    p.push(reward_item);
    WireMessage::new(msg_type::EFFECT, 6, p)
}

/// `[11, 24]` `InitClassRequest` (0B).
pub fn build_init_class_request(init_type: u8) -> WireMessage {
    WireMessage::new(msg_type::EFFECT, 24, vec![init_type])
}

/// `[11, 26]` `InitClassCostRequest` (0B).
pub fn build_init_class_cost_request() -> WireMessage {
    WireMessage::new(msg_type::EFFECT, 26, Vec::new())
}

/// `[5, 6]` `_attack_error_result_zocl` (1B `i8 failure_code`).
pub fn decode_attack_error(msg: &WireMessage) -> Result<i8, PacketError> {
    if msg.payload.is_empty() {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg.msg_type,
            sub_type: msg.sub_type,
            expected: 1,
            actual: 0,
        });
    }
    Ok(msg.payload[0] as i8)
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct PlayerDied {
    pub slot_index: u16,
    pub serial: u32,
}

/// `[3, 23]` `_player_die_zocl` (6B).
pub fn decode_player_die(msg: &WireMessage) -> Result<PlayerDied, PacketError> {
    let p = &msg.payload;
    if p.len() < 6 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg.msg_type,
            sub_type: msg.sub_type,
            expected: 6,
            actual: p.len(),
        });
    }
    Ok(PlayerDied {
        slot_index: read_u16(p, 0),
        serial: read_u32(p, 2),
    })
}

#[derive(Debug, Clone, Copy, PartialEq, Serialize, Deserialize)]
pub struct PlayerRevived {
    pub ret_code: u8,
    pub map_index: u16,
    pub pos: [f32; 3],
    pub level: u8,
    pub hp: u16,
    pub fp: u16,
    pub sp: u16,
    pub zone_code: u8,
}

/// `[3, 38]` `_player_revival_zocl` (17B).
pub fn decode_player_revival(msg: &WireMessage) -> Result<PlayerRevived, PacketError> {
    let p = &msg.payload;
    if p.len() < 17 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg.msg_type,
            sub_type: msg.sub_type,
            expected: 17,
            actual: p.len(),
        });
    }
    Ok(PlayerRevived {
        ret_code: p[0],
        map_index: read_u16(p, 1),
        pos: [
            f32::from(read_i16(p, 3)),
            f32::from(read_i16(p, 5)),
            f32::from(read_i16(p, 7)),
        ],
        level: p[9],
        hp: read_u16(p, 10),
        fp: read_u16(p, 12),
        sp: read_u16(p, 14),
        zone_code: p[16],
    })
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct PlayerLevelUp {
    pub serial: u32,
    pub level: u8,
}

/// `[11, 1]` `_level_up_zocl` (5B).
pub fn decode_level_up(msg: &WireMessage) -> Result<PlayerLevelUp, PacketError> {
    let p = &msg.payload;
    if p.len() < 5 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg.msg_type,
            sub_type: msg.sub_type,
            expected: 5,
            actual: p.len(),
        });
    }
    Ok(PlayerLevelUp {
        serial: read_u32(p, 0),
        level: p[4],
    })
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct MaxVitalsInfo {
    pub max_hp: u32,
    pub max_fp: u32,
    pub max_sp: u32,
}

/// `[11, 3]` `_max_hfsp_zocl` (6B Vanilla415 / 12B StatUncap32).
pub fn decode_max_hfsp(msg: &WireMessage, wire_mode: WireMode) -> Result<MaxVitalsInfo, PacketError> {
    let p = &msg.payload;
    // The native message is exactly 6 bytes, so the length alone tells the two layouts apart.
    match wire_mode {
        _ if p.len() >= 12 => Ok(MaxVitalsInfo {
            max_hp: read_u32(p, 0),
            max_fp: read_u32(p, 4),
            max_sp: read_u32(p, 8),
        }),
        _ if p.len() >= 6 => Ok(MaxVitalsInfo {
            max_hp: u32::from(read_u16(p, 0)),
            max_fp: u32::from(read_u16(p, 2)),
            max_sp: u32::from(read_u16(p, 4)),
        }),
        _ => Err(PacketError::TruncatedPayload {
            msg_type: msg.msg_type,
            sub_type: msg.sub_type,
            expected: 6,
            actual: p.len(),
        }),
    }
}

/// `[11, 4]` `_exp_alter_zocl` (4B). (`[11, 13]` is the speed of the equipment, not EXP.)
pub fn decode_alter_exp(msg: &WireMessage) -> Result<u32, PacketError> {
    let p = &msg.payload;
    if p.len() < 4 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg.msg_type,
            sub_type: msg.sub_type,
            expected: 4,
            actual: p.len(),
        });
    }
    Ok(read_u32(p, 0))
}

/// `[11, 14]` `_alter_hp_inform_zocl` (2B Vanilla415 / 4B StatUncap32).
pub fn decode_alter_hp(msg: &WireMessage, wire_mode: WireMode) -> Result<u32, PacketError> {
    let p = &msg.payload;
    match wire_mode {
        _ if p.len() >= 4 => Ok(read_u32(p, 0)),
        _ if p.len() >= 2 => Ok(u32::from(read_u16(p, 0))),
        _ => Err(PacketError::TruncatedPayload {
            msg_type: msg.msg_type,
            sub_type: msg.sub_type,
            expected: 2,
            actual: p.len(),
        }),
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct MoneyUpdatedInfo {
    pub reason: u8,
    pub gold: u32,
    pub dalant: u32,
}

/// `[11, 19]` `_alter_money_inform_zocl` (9B).
pub fn decode_alter_money(msg: &WireMessage) -> Result<MoneyUpdatedInfo, PacketError> {
    let p = &msg.payload;
    if p.len() < 9 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg.msg_type,
            sub_type: msg.sub_type,
            expected: 9,
            actual: p.len(),
        });
    }
    Ok(MoneyUpdatedInfo {
        reason: p[0],
        gold: read_u32(p, 1),
        dalant: read_u32(p, 5),
    })
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct ClassSelectedInfo {
    pub ret_code: u8,
    pub class_index: u16,
}

/// `[11, 7]` `_select_class_result_zocl` (3B).
pub fn decode_select_class_result(msg: &WireMessage) -> Result<ClassSelectedInfo, PacketError> {
    let p = &msg.payload;
    if p.len() < 3 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg.msg_type,
            sub_type: msg.sub_type,
            expected: 3,
            actual: p.len(),
        });
    }
    Ok(ClassSelectedInfo {
        ret_code: p[0],
        class_index: read_u16(p, 1),
    })
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct ItemBoxPickupResult {
    pub error_code: i8,
    pub is_stacked: bool,
    pub table_code: u8,
    pub item_index: u16,
    pub item_serial: u16,
    pub dur_or_amount: u64,
    pub upt_info: u32,
}

/// `[7, 3]` `_itembox_take_new_result_zocl` (1B err / 23B ok).
pub fn decode_itembox_take_new_result(msg: &WireMessage) -> Result<ItemBoxPickupResult, PacketError> {
    let p = &msg.payload;
    if p.is_empty() {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg.msg_type,
            sub_type: msg.sub_type,
            expected: 1,
            actual: 0,
        });
    }
    let err = p[0] as i8;
    if err != 0 && p.len() < 23 {
        return Ok(ItemBoxPickupResult {
            error_code: err,
            is_stacked: false,
            table_code: 0,
            item_index: 0,
            item_serial: 0,
            dur_or_amount: 0,
            upt_info: 0,
        });
    }
    if p.len() < 23 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg.msg_type,
            sub_type: msg.sub_type,
            expected: 23,
            actual: p.len(),
        });
    }
    Ok(ItemBoxPickupResult {
        error_code: err,
        is_stacked: false,
        table_code: p[1],
        item_index: read_u16(p, 2),
        dur_or_amount: read_u64(p, 4),
        upt_info: read_u32(p, 12),
        item_serial: read_u16(p, 16),
    })
}

/// `[7, 4]` `_itembox_take_add_result_zocl` (1B err / 4B ok).
pub fn decode_itembox_take_add_result(msg: &WireMessage) -> Result<ItemBoxPickupResult, PacketError> {
    let p = &msg.payload;
    if p.is_empty() {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg.msg_type,
            sub_type: msg.sub_type,
            expected: 1,
            actual: 0,
        });
    }
    let err = p[0] as i8;
    if err != 0 && p.len() < 4 {
        return Ok(ItemBoxPickupResult {
            error_code: err,
            is_stacked: true,
            table_code: 0,
            item_index: 0,
            item_serial: 0,
            dur_or_amount: 0,
            upt_info: 0,
        });
    }
    if p.len() < 4 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg.msg_type,
            sub_type: msg.sub_type,
            expected: 4,
            actual: p.len(),
        });
    }
    Ok(ItemBoxPickupResult {
        error_code: err,
        is_stacked: true,
        table_code: 0,
        item_index: 0,
        item_serial: read_u16(p, 1),
        dur_or_amount: u64::from(p[3]),
        upt_info: 0,
    })
}

// =========================================================================
// Milestone S3: Inventory, Equip, Upgrade, Combine, Store, Trunk, DTrade, AH, Post
// =========================================================================

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct ItemOpResult {
    pub sub_type: u8,
    pub err_code: u8,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct CombineItemResult {
    pub err_code: u8,
    pub dlg_type: u8,
    pub dalant: u32,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct StoreBuyResult {
    pub success: bool,
    pub err_code: u8,
    pub left_dalant: u32,
    pub left_gold: u32,
    pub consumed_dalant: u32,
    pub consumed_gold: u32,
    pub item_serials: Vec<u16>,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct StoreSellResult {
    pub success: bool,
    pub err_code: u8,
    pub left_dalant: u32,
    pub left_gold: u32,
    pub profit_dalant: u32,
    pub profit_gold: u32,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct TrunkEstResult {
    pub ret_code: u8,
    pub left_dalant: u32,
}

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct TrunkItemEntry {
    pub serial: u16,
    pub table_code: u8,
    pub item_index: u16,
    pub dur_point: u64,
    pub client_index: u8,
    pub upt_info: u32,
}

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct TrunkDownloadResult {
    pub ret_code: u8,
    pub dalant: f64,
    pub gold: f64,
    pub pack_num: u8,
    pub items: Vec<TrunkItemEntry>,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct TrunkIoResult {
    pub case: u8,
    pub ret_code: u8,
    pub left_dalant: u32,
    pub consumed_dalant: u32,
}

#[derive(Debug, Clone, Copy, PartialEq, Serialize, Deserialize)]
pub struct TrunkMoneyResult {
    pub ret_code: u8,
    pub trunk_dalant: f64,
    pub trunk_gold: f64,
    pub char_dalant: u32,
    pub char_gold: u32,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct DTradeEvent {
    pub sub_type: u8,
    pub code: u8,
    pub peer_index: u16,
    pub peer_serial: u32,
    pub peer_name: String,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct AuctionResult {
    pub sub_type: u8,
    pub ret_code: u8,
    pub regist_serial: u32,
    pub tax_paid: u32,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct AuctionEntry {
    pub regist_serial: u32,
    pub table_code: u8,
    pub item_index: u16,
    pub amount: u8,
    pub upgrade_lv: u32,
    pub price: u32,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct AuctionSearchResult {
    pub ret_code: u8,
    pub entries: Vec<AuctionEntry>,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct PostResult {
    pub sub_type: u8,
    pub err_code: u8,
    pub post_serial: u32,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct PostListEntry {
    pub post_serial: u32,
    pub state: u8,
    pub sender_name: String,
    pub title: String,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct PostContentResult {
    pub err_code: u8,
    pub post_serial: u32,
    pub content: String,
    pub dalant: u32,
    pub gold: u32,
    pub has_item: bool,
}

fn put_storage_pos(p: &mut Vec<u8>, storage_code: u8, item_serial: u16, num: u8) {
    p.push(storage_code);
    p.extend_from_slice(&item_serial.to_le_bytes());
    p.push(num);
}

/// `[7, 5]` `_throw_storage_request_clzo` (4B).
pub fn build_throw_storage_request(storage_code: u8, item_serial: u16, num: u8) -> WireMessage {
    let mut p = Vec::with_capacity(4);
    put_storage_pos(&mut p, storage_code, item_serial, num);
    WireMessage::new(msg_type::ITEM, 5, p)
}

/// `[7, 7]` `_use_potion_request_clzo` (11B).
pub fn build_use_potion_request(
    dst_id: u8,
    dst_index: u16,
    dst_serial: u32,
    storage_code: u8,
    item_serial: u16,
) -> WireMessage {
    let mut p = Vec::with_capacity(11);
    p.push(dst_id);
    p.extend_from_slice(&dst_index.to_le_bytes());
    p.extend_from_slice(&dst_serial.to_le_bytes());
    put_storage_pos(&mut p, storage_code, item_serial, 1);
    WireMessage::new(msg_type::ITEM, 7, p)
}

/// `[7, 9]` `_equip_part_request_clzo` (4B).
pub fn build_equip_part_request(storage_code: u8, item_serial: u16) -> WireMessage {
    let mut p = Vec::with_capacity(4);
    put_storage_pos(&mut p, storage_code, item_serial, 0);
    WireMessage::new(msg_type::ITEM, 9, p)
}

/// `[7, 11]` `_embellish_request_clzo` (6B): wear a jewel or ammunition (tables 8..10).
/// `change_serial` is the worn one to replace, `0xFFFF` for none.
pub fn build_embellish_request(storage_code: u8, item_serial: u16, change_serial: u16) -> WireMessage {
    let mut p = Vec::with_capacity(6);
    put_storage_pos(&mut p, storage_code, item_serial, 0);
    p.extend_from_slice(&change_serial.to_le_bytes());
    WireMessage::new(msg_type::ITEM, 11, p)
}

/// `[7, 13]` `_off_part_request_clzo` (4B).
pub fn build_off_part_request(storage_code: u8, item_serial: u16) -> WireMessage {
    let mut p = Vec::with_capacity(4);
    put_storage_pos(&mut p, storage_code, item_serial, 0);
    WireMessage::new(msg_type::ITEM, 13, p)
}

/// `[7, 17]` `_upgrade_item_request_clzo` (29B).
pub fn build_upgrade_item_request(
    upg_storage: u8,
    upg_serial: u16,
    talik_serial: u16,
    tool_serial: u16,
    jewel_serials: &[u16],
) -> WireMessage {
    let mut p = Vec::with_capacity(29);
    put_storage_pos(&mut p, upg_storage, upg_serial, 0);
    put_storage_pos(&mut p, 0, talik_serial, 0);
    put_storage_pos(&mut p, 0, tool_serial, 0);
    let n = jewel_serials.len().min(4);
    p.push(n as u8);
    for i in 0..4 {
        if i < n {
            put_storage_pos(&mut p, 0, jewel_serials[i], 0);
        } else {
            put_storage_pos(&mut p, 0xFF, 0xFFFF, 0);
        }
    }
    WireMessage::new(msg_type::ITEM, 17, p)
}

/// `[7, 21]` `_add_bag_request_clzo` (2B).
pub fn build_add_bag_request(bag_item_serial: u16) -> WireMessage {
    WireMessage::new(msg_type::ITEM, 21, bag_item_serial.to_le_bytes().to_vec())
}

/// `[7, 28]` `_combine_item_request_clzo` (`1 + 4N` B).
pub fn build_combine_item_request(
    manual_index: u16,
    overlap_serial: u16,
    materials: &[(u8, u16, u8)],
) -> WireMessage {
    let n = materials.len().min(100);
    let mut p = Vec::with_capacity(5 + n * 4);
    p.extend_from_slice(&manual_index.to_le_bytes());
    p.extend_from_slice(&overlap_serial.to_le_bytes());
    p.push(n as u8);
    for &(sc, ser, num) in materials.iter().take(n) {
        put_storage_pos(&mut p, sc, ser, num);
    }
    WireMessage::new(msg_type::ITEM, 28, p)
}

/// `[13, 6]` `_res_separation_request_clzo` (3B).
pub fn build_res_separation_request(start_serial: u16, amount: u8) -> WireMessage {
    let mut p = Vec::with_capacity(3);
    p.extend_from_slice(&start_serial.to_le_bytes());
    p.push(amount);
    WireMessage::new(msg_type::UI, 6, p)
}

/// `[13, 8]` `_res_division_request_clzo` (5B).
pub fn build_res_division_request(start_serial: u16, tar_serial: u16, amount: u8) -> WireMessage {
    let mut p = Vec::with_capacity(5);
    p.extend_from_slice(&start_serial.to_le_bytes());
    p.extend_from_slice(&tar_serial.to_le_bytes());
    p.push(amount);
    WireMessage::new(msg_type::UI, 8, p)
}

/// `[12, 1]` `_buy_store_request_clzo` (single item, 15B).
pub fn build_buy_store_request(store_index: u32, good_serial: u32, amount: u8) -> WireMessage {
    let mut p = Vec::with_capacity(15);
    p.extend_from_slice(&store_index.to_le_bytes());
    p.push(1u8);
    p.extend_from_slice(&0i32.to_le_bytes());
    p.push(0u8); // STORAGE_POS_INVEN
    p.extend_from_slice(&good_serial.to_le_bytes());
    p.push(amount);
    WireMessage::new(msg_type::STORE, 1, p)
}

/// `[12, 4]` `_sell_store_request_clzo` (single item, 13B).
pub fn build_sell_store_request(
    store_index: u32,
    storage_code: u8,
    item_serial: u16,
    amount: u8,
) -> WireMessage {
    let mut p = Vec::with_capacity(13);
    p.extend_from_slice(&store_index.to_le_bytes());
    p.push(1u8);
    p.extend_from_slice(&0i32.to_le_bytes());
    p.push(storage_code);
    p.extend_from_slice(&item_serial.to_le_bytes());
    p.push(amount);
    WireMessage::new(msg_type::STORE, 4, p)
}

/// `[12, 8]` `_store_list_request_clzo` (0B).
pub fn build_store_list_request() -> WireMessage {
    WireMessage::new(msg_type::STORE, 8, Vec::new())
}

/// `[12, 10]` `_exchange_dalant_for_gold_request_clzo` (4B).
pub fn build_exchange_dalant_for_gold_request(dalant: u32) -> WireMessage {
    WireMessage::new(msg_type::STORE, 10, dalant.to_le_bytes().to_vec())
}

/// `[12, 11]` `_exchange_gold_for_dalant_request_clzo` (4B).
pub fn build_exchange_gold_for_dalant_request(gold: u32) -> WireMessage {
    WireMessage::new(msg_type::STORE, 11, gold.to_le_bytes().to_vec())
}

/// `[34, 1]` `_trunk_est_request_clzo` (31B).
pub fn build_trunk_est_request(password: &str, hint_index: u8, hint_answer: &str) -> WireMessage {
    let mut p = vec![0u8; 31];
    let pw = password.as_bytes();
    let pw_n = pw.len().min(12);
    p[..pw_n].copy_from_slice(&pw[..pw_n]);
    p[13] = hint_index;
    let ans = hint_answer.as_bytes();
    let ans_n = ans.len().min(16);
    p[14..14 + ans_n].copy_from_slice(&ans[..ans_n]);
    WireMessage::new(msg_type::TRUNK, 1, p)
}

/// `[34, 3]` `_trunk_download_request_clzo` (13B).
pub fn build_trunk_download_request(password: &str) -> WireMessage {
    let mut p = vec![0u8; 13];
    let pw = password.as_bytes();
    let pw_n = pw.len().min(12);
    p[..pw_n].copy_from_slice(&pw[..pw_n]);
    WireMessage::new(msg_type::TRUNK, 3, p)
}

/// `[34, 14]` `_trunk_io_move_request_clzo` (5B).
pub fn build_trunk_io_move_request(
    src_storage: u8,
    dst_storage: u8,
    item_serial: u16,
    client_slot: u8,
) -> WireMessage {
    let mut p = Vec::with_capacity(5);
    p.push(src_storage);
    p.push(dst_storage);
    p.extend_from_slice(&item_serial.to_le_bytes());
    p.push(client_slot);
    WireMessage::new(msg_type::TRUNK, 14, p)
}

/// `[34, 18]` `_trunk_io_money_request_clzo` (9B).
pub fn build_trunk_io_money_request(case: u8, dalant: u32, gold: u32) -> WireMessage {
    let mut p = Vec::with_capacity(9);
    p.push(case);
    p.extend_from_slice(&dalant.to_le_bytes());
    p.extend_from_slice(&gold.to_le_bytes());
    WireMessage::new(msg_type::TRUNK, 18, p)
}

/// `[18, 1]` `_d_trade_ask_request_clzo` (2B).
pub fn build_dtrade_ask_request(dst_index: u16) -> WireMessage {
    WireMessage::new(msg_type::DTRADE, 1, dst_index.to_le_bytes().to_vec())
}

/// `[18, 4]` `_d_trade_answer_request_clzo` (6B).
pub fn build_dtrade_answer_request(asker_index: u16, asker_serial: u32) -> WireMessage {
    let mut p = Vec::with_capacity(6);
    p.extend_from_slice(&asker_index.to_le_bytes());
    p.extend_from_slice(&asker_serial.to_le_bytes());
    WireMessage::new(msg_type::DTRADE, 4, p)
}

/// `[18, 7]` `_d_trade_cancle_request_clzo` (0B).
pub fn build_dtrade_cancel_request() -> WireMessage {
    WireMessage::new(msg_type::DTRADE, 7, Vec::new())
}

/// `[18, 10]` `_d_trade_lock_request_clzo` (0B).
pub fn build_dtrade_lock_request() -> WireMessage {
    WireMessage::new(msg_type::DTRADE, 10, Vec::new())
}

/// `[18, 13]` `_d_trade_add_request_clzo` (5B).
pub fn build_dtrade_add_request(
    slot_index: u8,
    storage_code: u8,
    item_serial: u32,
    amount: u8,
) -> WireMessage {
    let mut p = Vec::with_capacity(7);
    p.push(storage_code);
    p.extend_from_slice(&item_serial.to_le_bytes());
    p.push(slot_index);
    p.push(amount);
    WireMessage::new(msg_type::DTRADE, 13, p)
}

/// `[18, 16]` `_d_trade_del_request_clzo` (1B).
pub fn build_dtrade_del_request(slot_index: u8) -> WireMessage {
    WireMessage::new(msg_type::DTRADE, 16, vec![slot_index])
}

/// `[18, 19]` `_d_trade_bet_request_clzo` (5B: `0`=Dalant, `1`=Gold).
pub fn build_dtrade_bet_request(money_unit: u8, amount: u32) -> WireMessage {
    let mut p = Vec::with_capacity(5);
    p.push(money_unit);
    p.extend_from_slice(&amount.to_le_bytes());
    WireMessage::new(msg_type::DTRADE, 19, p)
}

/// `[18, 22]` `_d_trade_ok_request_clzo` (16B: `dwKey: [u32; 4]`; matches `zs-protocol` `economy_social_wire.rs`).
/// `keys` = `dwKey` of `[18, 6]`; same formula as the answer to `[102, 2]`.
pub fn build_dtrade_ok_request(keys: &[u32; 4]) -> WireMessage {
    let mut p = Vec::with_capacity(16);
    for w in calc_code_key(keys) {
        p.extend_from_slice(&w.to_le_bytes());
    }
    WireMessage::new(msg_type::DTRADE, 22, p)
}

/// `[30, 3]` `_a_trade_reg_item_request_clzo` (16B: adds `byTax: u8` + `bUseNpcLink: i32`; matches `zs-protocol` `economy_social_wire.rs`).
pub fn build_atrade_reg_item_request(
    store_index: u8,
    item_serial: u16,
    amount: u8,
    table_code: u8,
    item_index: u16,
    price: u32,
) -> WireMessage {
    let mut p = Vec::with_capacity(16);
    p.push(store_index);
    p.extend_from_slice(&item_serial.to_le_bytes());
    p.push(amount);
    p.push(table_code);
    p.extend_from_slice(&item_index.to_le_bytes());
    p.extend_from_slice(&price.to_le_bytes());
    p.push(0u8); // byTax (server computes authoritative race tax)
    p.extend_from_slice(&0i32.to_le_bytes()); // bUseNpcLink
    WireMessage::new(msg_type::AUCTION, 3, p)
}

/// `[30, 11]` `_a_trade_clear_item_request_clzo` (4B).
pub fn build_atrade_clear_item_request(store_index: u8, item_serial: u16, regist_serial: u32) -> WireMessage {
    let mut p = Vec::with_capacity(7);
    p.push(store_index);
    p.extend_from_slice(&item_serial.to_le_bytes());
    p.extend_from_slice(&regist_serial.to_le_bytes());
    WireMessage::new(msg_type::AUCTION, 11, p)
}

/// `[30, 23]` `ATradeTaxRateRequest` (0B).
pub fn build_atrade_tax_rate_request() -> WireMessage {
    WireMessage::new(msg_type::AUCTION, 23, Vec::new())
}

/// `[30, 30]` `_unmannedtrader_buy_item_request_clzo` (8B).
/// `[30, 30]` (93B). `items` = (register serial, price), at most 10.
pub fn build_atrade_buy_item_request(
    query: &AuctionQuery,
    version: u32,
    items: &[(u32, u32)],
) -> WireMessage {
    let n = items.len().min(10);
    let mut p = Vec::with_capacity(93);
    p.push(query.division);
    p.push(query.class);
    p.push(query.sub_class);
    p.extend_from_slice(&version.to_le_bytes());
    p.push(query.store_index);
    p.push(n as u8);
    for &(serial, price) in items.iter().take(n) {
        p.extend_from_slice(&serial.to_le_bytes());
        p.extend_from_slice(&price.to_le_bytes());
    }
    p.resize(89, 0);
    p.extend_from_slice(&0i32.to_le_bytes());
    WireMessage::new(msg_type::AUCTION, 30, p)
}

/// `[30, 32]` `_unmannedtrader_search_list_request_clzo` (stock native 14B @ `0x140168A70`:
/// `u8 byStoreIndex, u8 byDivision, u8 byClass, u8 bySubClass, u8 bySortType, u32 dwVer, u8 byPage, i32 bUseNpcLink`).
/// `[30, 32]` (14B). `version` is the one of the last `[30, 33]`, 0 before the first.
pub fn build_atrade_search_list_request(query: &AuctionQuery, version: u32, page: u8) -> WireMessage {
    let mut p = Vec::with_capacity(14);
    p.push(query.store_index);
    p.push(query.division);
    p.push(query.class);
    p.push(query.sub_class);
    p.push(query.sort_type);
    p.extend_from_slice(&version.to_le_bytes());
    p.push(page);
    p.extend_from_slice(&0i32.to_le_bytes());
    WireMessage::new(msg_type::AUCTION, 32, p)
}

/// What the player is looking at in the auction window.
#[derive(Debug, Clone, Copy, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct AuctionQuery {
    pub store_index: u8,
    pub division: u8,
    pub class: u8,
    pub sub_class: u8,
    pub sort_type: u8,
}

/// `[58, 1]` `_post_request_clzo` (250B).
/// `[58, 1]` (247B). Mail carries gold only.
pub fn build_post_send_request(
    recv_name: &str,
    title: &str,
    content: &str,
    item_serial: u16,
    item_amount: u8,
    gold: u32,
) -> WireMessage {
    let mut p = vec![0u8; 247];
    let rn = recv_name.as_bytes();
    let rn_n = rn.len().min(16);
    p[..rn_n].copy_from_slice(&rn[..rn_n]);
    let ti = title.as_bytes();
    let ti_n = ti.len().min(20);
    p[17..17 + ti_n].copy_from_slice(&ti[..ti_n]);
    let co = content.as_bytes();
    let co_n = co.len().min(200);
    p[38..38 + co_n].copy_from_slice(&co[..co_n]);
    // byStorageCode 0 = bag
    p[240..242].copy_from_slice(&item_serial.to_le_bytes());
    p[242] = item_amount;
    p[243..247].copy_from_slice(&gold.to_le_bytes());
    WireMessage::new(msg_type::POST, 1, p)
}

/// `[58, 3]` `PostListRequest` (0B).
pub fn build_post_list_request() -> WireMessage {
    WireMessage::new(msg_type::POST, 3, Vec::new())
}

/// `[58, 5/9/11/14]` `_post_serial_request_clzo` (4B).
pub fn build_post_serial_request(sub_type: u8, post_serial: u32) -> WireMessage {
    WireMessage::new(msg_type::POST, sub_type, post_serial.to_le_bytes().to_vec())
}

/// Decodes `[12, 2]` `_buy_store_success_zocl`.
pub fn decode_buy_store_success(msg: &WireMessage) -> Result<StoreBuyResult, PacketError> {
    let p = &msg.payload;
    if p.len() < 50 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg.msg_type,
            sub_type: msg.sub_type,
            expected: 50,
            actual: p.len(),
        });
    }
    let n = usize::from(p[49]).min(100);
    let mut item_serials = Vec::with_capacity(n);
    for i in 0..n {
        let o = 50 + i * 7;
        if o + 2 <= p.len() {
            item_serials.push(read_u16(p, o));
        }
    }
    Ok(StoreBuyResult {
        success: true,
        err_code: 0,
        left_dalant: read_u32(p, 0),
        left_gold: read_u32(p, 4),
        consumed_dalant: read_u32(p, 8),
        consumed_gold: read_u32(p, 12),
        item_serials,
    })
}

/// Decodes `[12, 3]` `_buy_store_failure_zocl`.
pub fn decode_buy_store_failure(msg: &WireMessage) -> Result<StoreBuyResult, PacketError> {
    let p = &msg.payload;
    if p.len() < 29 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg.msg_type,
            sub_type: msg.sub_type,
            expected: 29,
            actual: p.len(),
        });
    }
    Ok(StoreBuyResult {
        success: false,
        err_code: p[28],
        left_dalant: read_u32(p, 0),
        left_gold: read_u32(p, 4),
        consumed_dalant: 0,
        consumed_gold: 0,
        item_serials: Vec::new(),
    })
}

/// Decodes `[12, 5]` `_sell_store_result_zocl`.
pub fn decode_sell_store_result(msg: &WireMessage) -> Result<StoreSellResult, PacketError> {
    let p = &msg.payload;
    if p.len() < 19 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg.msg_type,
            sub_type: msg.sub_type,
            expected: 19,
            actual: p.len(),
        });
    }
    Ok(StoreSellResult {
        success: p[0] != 0,
        left_dalant: read_u32(p, 1),
        left_gold: read_u32(p, 5),
        profit_dalant: read_u32(p, 9),
        profit_gold: read_u32(p, 13),
        err_code: p[18],
    })
}

/// Decodes `[34, 4]` `_trunk_download_result_zocl`.
pub fn decode_trunk_download(msg: &WireMessage) -> Result<TrunkDownloadResult, PacketError> {
    let p = &msg.payload;
    if p.len() < 21 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg.msg_type,
            sub_type: msg.sub_type,
            expected: 21,
            actual: p.len(),
        });
    }
    let list_n = usize::from(p[17]).min(100);
    let ext_n = usize::from(p[19]).min(40);
    let mut items = Vec::with_capacity(list_n);
    let base = 21 + ext_n * 24;
    for i in 0..list_n {
        let o = base + i * 24;
        if o + 24 <= p.len() {
            items.push(TrunkItemEntry {
                serial: read_u16(p, o),
                table_code: p[o + 2],
                item_index: read_u16(p, o + 3),
                dur_point: read_u64(p, o + 5),
                client_index: p[o + 13],
                upt_info: read_u32(p, o + 14),
            });
        }
    }
    Ok(TrunkDownloadResult {
        ret_code: p[0],
        dalant: read_f64(p, 1),
        gold: read_f64(p, 9),
        pack_num: p[18],
        items,
    })
}

/// Decodes `[30, 4/10/12/31/35]` `_unmannedtrader_result_zocl` (9B).
pub fn decode_auction_result(msg: &WireMessage) -> Result<AuctionResult, PacketError> {
    let p = &msg.payload;
    if p.len() < 9 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg.msg_type,
            sub_type: msg.sub_type,
            expected: 9,
            actual: p.len(),
        });
    }
    Ok(AuctionResult {
        sub_type: msg.sub_type,
        ret_code: p[0],
        regist_serial: read_u32(p, 1),
        tax_paid: read_u32(p, 5),
    })
}

/// Decodes `[30, 33]` `_unmannedtrader_search_list_result_zocl`.
pub fn decode_auction_search_list(msg: &WireMessage) -> Result<AuctionSearchResult, PacketError> {
    let p = &msg.payload;
    if p.len() < 2 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg.msg_type,
            sub_type: msg.sub_type,
            expected: 2,
            actual: p.len(),
        });
    }
    let n = usize::from(p[1]).min(50);
    let mut entries = Vec::with_capacity(n);
    for i in 0..n {
        let o = 2 + i * 16;
        if o + 16 <= p.len() {
            entries.push(AuctionEntry {
                regist_serial: read_u32(p, o),
                table_code: p[o + 4],
                item_index: read_u16(p, o + 5),
                amount: p[o + 7],
                upgrade_lv: read_u32(p, o + 8),
                price: read_u32(p, o + 12),
            });
        }
    }
    Ok(AuctionSearchResult {
        ret_code: p[0],
        entries,
    })
}

/// Decodes `[58, 2/10/12/15]` `_post_result_zocl` (5B).
pub fn decode_post_result(msg: &WireMessage) -> Result<PostResult, PacketError> {
    let p = &msg.payload;
    if p.len() < 5 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg.msg_type,
            sub_type: msg.sub_type,
            expected: 5,
            actual: p.len(),
        });
    }
    Ok(PostResult {
        sub_type: msg.sub_type,
        err_code: p[0],
        post_serial: read_u32(p, 1),
    })
}

/// Decodes `[58, 4]` `_post_list_result_zocl`.
pub fn decode_post_list(msg: &WireMessage) -> Result<Vec<PostListEntry>, PacketError> {
    let p = &msg.payload;
    if p.is_empty() {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg.msg_type,
            sub_type: msg.sub_type,
            expected: 1,
            actual: 0,
        });
    }
    let n = usize::from(p[0]).min(50);
    let mut entries = Vec::with_capacity(n);
    for i in 0..n {
        let o = 1 + i * 43;
        if o + 43 <= p.len() {
            entries.push(PostListEntry {
                post_serial: read_u32(p, o),
                state: p[o + 4],
                sender_name: read_cstr(&p[o + 5..o + 22]),
                title: read_cstr(&p[o + 22..o + 43]),
            });
        }
    }
    Ok(entries)
}

/// Decodes `[58, 6]` `_post_content_result_zocl`.
pub fn decode_post_content(msg: &WireMessage) -> Result<PostContentResult, PacketError> {
    let p = &msg.payload;
    if p.len() < 215 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg.msg_type,
            sub_type: msg.sub_type,
            expected: 215,
            actual: p.len(),
        });
    }
    Ok(PostContentResult {
        err_code: p[0],
        post_serial: read_u32(p, 1),
        content: read_cstr(&p[5..206]),
        dalant: read_u32(p, 206),
        gold: read_u32(p, 210),
        has_item: p[214] != 0,
    })
}

// ============================================================================
// Milestone S4 — Social, Party, Guild, GuildBattle, Buddy, Quests & Settings
// ============================================================================

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct GuildEvent {
    pub sub_type: u8,
    pub ret_code: u8,
    pub guild_serial: u32,
    pub grade: u8,
    pub name: String,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct GuildBattleScoreEvent {
    pub battle_id: u32,
    pub red_guild_serial: u32,
    pub blue_guild_serial: u32,
    pub red_score: u32,
    pub blue_score: u32,
    pub state: u8,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct QuestEvent {
    pub sub_type: u8,
    pub quest_slot: u8,
    pub code: u8,
    pub value: u32,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct GestureEvent {
    pub obj_serial: u32,
    pub gesture_index: u16,
}

/// `[16, 3]` `_party_join_invitation_answer_clzo` (6B).
pub fn build_party_invite_answer_request(boss_index: u16, boss_serial: u32) -> WireMessage {
    let mut p = Vec::with_capacity(6);
    p.extend_from_slice(&boss_index.to_le_bytes());
    p.extend_from_slice(&boss_serial.to_le_bytes());
    WireMessage::new(msg_type::PARTY, 3, p)
}

/// `[16, 11]` `_party_leave_compulsion_request_clzo` (4B).
pub fn build_party_kick_request(target_serial: u32) -> WireMessage {
    WireMessage::new(msg_type::PARTY, 11, target_serial.to_le_bytes().to_vec())
}

/// `[16, 13]` `PartyDisjointRequest` (0B).
pub fn build_party_disjoint_request() -> WireMessage {
    WireMessage::new(msg_type::PARTY, 13, Vec::new())
}

/// `[16, 15]` `_party_succession_request_clzo` (4B).
pub fn build_party_succession_request(successor_serial: u32) -> WireMessage {
    WireMessage::new(msg_type::PARTY, 15, successor_serial.to_le_bytes().to_vec())
}

/// `[16, 17]` `_party_lock_request_clzo` (1B).
pub fn build_party_lock_request(locked: bool) -> WireMessage {
    WireMessage::new(msg_type::PARTY, 17, vec![u8::from(locked)])
}

/// `[16, 28]` `_alter_party_loot_share_request_clzo` (1B).
pub fn build_party_loot_share_request(mode: u8) -> WireMessage {
    WireMessage::new(msg_type::PARTY, 28, vec![mode])
}

/// `[16, 31]` `_away_party_invitation_request_clzo` (17B).
pub fn build_away_party_invite_request(char_name: &str) -> WireMessage {
    let mut p = vec![0u8; 17];
    let nb = char_name.as_bytes();
    let n = nb.len().min(16);
    p[..n].copy_from_slice(&nb[..n]);
    WireMessage::new(msg_type::PARTY, 31, p)
}

/// `[27, 1]` `_guild_establish_request_clzo` (17B).
pub fn build_guild_establish_request(guild_name: &str) -> WireMessage {
    let mut p = vec![0u8; 17];
    let nb = guild_name.as_bytes();
    let n = nb.len().min(16);
    p[..n].copy_from_slice(&nb[..n]);
    WireMessage::new(msg_type::GUILD, 1, p)
}

/// `[27, 5]` `GuildDownloadRequest` (0B).
pub fn build_guild_download_request() -> WireMessage {
    WireMessage::new(msg_type::GUILD, 5, vec![0])
}

/// `[27, 6]` `_guild_join_apply_request_clzo` (17B).
pub fn build_guild_join_apply_request(guild_name: &str) -> WireMessage {
    let mut p = vec![0u8; 17];
    let nb = guild_name.as_bytes();
    let n = nb.len().min(16);
    p[..n].copy_from_slice(&nb[..n]);
    WireMessage::new(msg_type::GUILD, 6, p)
}

/// `[27, 13]` `_guild_join_accept_request_clzo` (5B).
pub fn build_guild_join_accept_request(applier_serial: u32, accept: bool) -> WireMessage {
    let mut p = Vec::with_capacity(5);
    p.push(u8::from(accept));
    p.extend_from_slice(&applier_serial.to_le_bytes());
    WireMessage::new(msg_type::GUILD, 13, p)
}

/// `[27, 16]` `GuildSelfLeaveRequest` (0B).
pub fn build_guild_leave_request() -> WireMessage {
    WireMessage::new(msg_type::GUILD, 16, vec![0])
}

/// `[27, 35]` `_guild_push_money_request_clzo` (8B: `dwPushGold`, `dwPushDalant`).
pub fn build_guild_push_money_request(gold: u32, dalant: u32) -> WireMessage {
    let mut p = Vec::with_capacity(8);
    p.extend_from_slice(&gold.to_le_bytes());
    p.extend_from_slice(&dalant.to_le_bytes());
    WireMessage::new(msg_type::GUILD, 35, p)
}

/// `[27, 56]` `_guild_battle_suggest_request_clzo` (5B).
/// `[27, 123]` type 0: ask another guild for a battle.
pub fn build_guild_battle_suggest_request(
    dest_guild_serial: u32,
    start_hour: u32,
    number: u32,
    map_index: u32,
) -> WireMessage {
    let mut p = Vec::with_capacity(17);
    p.push(0);
    for v in [dest_guild_serial, start_hour, number, map_index] {
        p.extend_from_slice(&v.to_le_bytes());
    }
    WireMessage::new(msg_type::GUILD, 123, p)
}

/// `[27, 56]` join the battle of the own guild (empty body).
pub fn build_guild_battle_join_request() -> WireMessage {
    WireMessage::new(msg_type::GUILD, 56, Vec::new())
}

/// `[27, 70|71]` `_guild_battle_take/get_gravity_stone_request_clzo` (4B).
pub fn build_guild_battle_gravity_stone_request(sub_type: u8, portal_inx: i32) -> WireMessage {
    WireMessage::new(msg_type::GUILD, sub_type, portal_inx.to_le_bytes().to_vec())
}

/// `[27, 73]` `_guild_battle_goal_request_clzo` (6B).
pub fn build_guild_battle_goal_request(portal_index: i32) -> WireMessage {
    WireMessage::new(msg_type::GUILD, 73, portal_index.to_le_bytes().to_vec())
}

/// `[27, 115]` `GuildListRequest` (1B).
pub fn build_guild_list_request(page: u8) -> WireMessage {
    WireMessage::new(msg_type::GUILD, 115, vec![page])
}

/// `[31, 3]` `BuddyDownloadRequest` (1B).
pub fn build_buddy_download_request() -> WireMessage {
    WireMessage::new(msg_type::BUDDY, 3, vec![0])
}

/// `[31, 8]` `_buddy_add_request_clzo` (23B).
pub fn build_buddy_add_request(dst_index: u16, dst_serial: u32, dst_name: &str) -> WireMessage {
    let mut p = vec![0u8; 23];
    p[0..2].copy_from_slice(&dst_index.to_le_bytes());
    p[2..6].copy_from_slice(&dst_serial.to_le_bytes());
    let nb = dst_name.as_bytes();
    let n = nb.len().min(16);
    p[6..6 + n].copy_from_slice(&nb[..n]);
    WireMessage::new(msg_type::BUDDY, 8, p)
}

/// `[31, 12]` `_buddy_add_answer_clzo` (7B: `bAccept`, `wAskerIndex`, `dwAskerSerial`).
pub fn build_buddy_add_answer_request(asker_index: u16, asker_serial: u32, accept: bool) -> WireMessage {
    let mut p = Vec::with_capacity(7);
    p.push(u8::from(accept));
    p.extend_from_slice(&asker_index.to_le_bytes());
    p.extend_from_slice(&asker_serial.to_le_bytes());
    WireMessage::new(msg_type::BUDDY, 12, p)
}

/// `[31, 15]` `_buddy_del_request_clzo` (4B).
pub fn build_buddy_del_request(buddy_serial: u32) -> WireMessage {
    WireMessage::new(msg_type::BUDDY, 15, buddy_serial.to_le_bytes().to_vec())
}

/// `[24, 3]` `_select_waited_quest_report_clzo` (5B).
pub fn build_quest_select_waited_request(select_index: u8) -> WireMessage {
    WireMessage::new(msg_type::QUEST, 3, vec![select_index])
}

/// `[24, 9]` `_quest_select_reward_repart_clzo` (3B).
pub fn build_quest_select_reward_request(quest_slot: u8, reward_item_slot: u8, link_quest_index: u8) -> WireMessage {
    WireMessage::new(msg_type::QUEST, 9, vec![quest_slot, reward_item_slot, link_quest_index])
}

/// `[24, 10]` `_npc_dialog_request_clzo` (4B).
pub fn build_quest_npc_dialog_request(store_index: u32) -> WireMessage {
    WireMessage::new(msg_type::QUEST, 10, store_index.to_le_bytes().to_vec())
}

/// `[24, 17]` `_npc_quest_request_clzo` (8B).
pub fn build_quest_npc_accept_request(store_index: u32, quest_index: u32) -> WireMessage {
    let mut p = Vec::with_capacity(8);
    p.extend_from_slice(&store_index.to_le_bytes());
    p.extend_from_slice(&quest_index.to_le_bytes());
    WireMessage::new(msg_type::QUEST, 17, p)
}

/// `[24, 49]` `_quest_give_up_request_clzo` (1B).
pub fn build_quest_giveup_request(quest_slot: u8) -> WireMessage {
    WireMessage::new(msg_type::QUEST, 49, vec![quest_slot])
}

/// `[13, 22]` `_gesture_request_clzo` (2B).
pub fn build_gesture_request(gesture_type: u8) -> WireMessage {
    WireMessage::new(msg_type::UI, 22, vec![gesture_type])
}

/// `[13, 30|31|32|35]` block flag report (1B).
pub fn build_block_flag_report(sub_type: u8, block: bool) -> WireMessage {
    WireMessage::new(msg_type::UI, sub_type, vec![u8::from(block)])
}

/// `[13, 25]` `_alter_window_info_request_clzo` (56B).
pub fn build_window_info_request(words: &[u32; 14]) -> WireMessage {
    let mut p = Vec::with_capacity(56);
    for w in words {
        p.extend_from_slice(&w.to_le_bytes());
    }
    WireMessage::new(msg_type::UI, 25, p)
}

/// Decodes `[27, 63]` `_guild_battle_score_inform_zocl` (21B).
pub fn decode_guild_battle_score(msg: &WireMessage) -> Result<GuildBattleScoreEvent, PacketError> {
    let p = &msg.payload;
    if p.len() < 21 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg.msg_type,
            sub_type: msg.sub_type,
            expected: 21,
            actual: p.len(),
        });
    }
    Ok(GuildBattleScoreEvent {
        battle_id: read_u32(p, 0),
        red_guild_serial: read_u32(p, 4),
        blue_guild_serial: read_u32(p, 8),
        red_score: read_u32(p, 12),
        blue_score: read_u32(p, 16),
        state: p[20],
    })
}

/// Decodes `[13, 23]` gesture broadcast (6B).
pub fn decode_gesture_event(msg: &WireMessage) -> Result<GestureEvent, PacketError> {
    let p = &msg.payload;
    if p.len() < 6 {
        return Err(PacketError::TruncatedPayload {
            msg_type: msg.msg_type,
            sub_type: msg.sub_type,
            expected: 6,
            actual: p.len(),
        });
    }
    Ok(GestureEvent {
        obj_serial: read_u32(p, 0),
        gesture_index: read_u16(p, 4),
    })
}

// =========================================================================
// Milestone S5: Animus, MAU, Tower, Trap, Mining, ChipWar, Patriarch, Vote,
//               DarkHole (F-DH), Siege, ReturnGate, InvenSwap & Recall
// =========================================================================

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct WorldSpecialEvent {
    pub msg_type: u8,
    pub sub_type: u8,
    pub ret_code: u8,
    pub serial: u32,
    pub extra: u32,
}

/// `[22, 1]` `_animus_recall_request_clzo` (8B).
pub fn build_animus_recall_request(item_serial: u32, client_hp: u16, client_fp: u16) -> WireMessage {
    let mut p = Vec::with_capacity(8);
    p.extend_from_slice(&item_serial.to_le_bytes());
    p.extend_from_slice(&client_hp.to_le_bytes());
    p.extend_from_slice(&client_fp.to_le_bytes());
    WireMessage::new(msg_type::ANIMUS, 1, p)
}

/// `[22, 3]` `_animus_return_request_clzo` (0B).
pub fn build_animus_return_request() -> WireMessage {
    WireMessage::new(msg_type::ANIMUS, 3, Vec::new())
}

/// `[22, 5]` `_animus_command_request_clzo` (1B: 0=Follow, 1=Attack, 2=Guard).
pub fn build_animus_command_request(command_code: u8) -> WireMessage {
    WireMessage::new(msg_type::ANIMUS, 5, vec![command_code])
}

/// `[22, 7]` `_animus_target_request_clzo` (7B).
pub fn build_animus_target_request(obj_id: u8, obj_index: u16, obj_serial: u32) -> WireMessage {
    let mut p = Vec::with_capacity(7);
    p.push(obj_id);
    p.extend_from_slice(&obj_index.to_le_bytes());
    p.extend_from_slice(&obj_serial.to_le_bytes());
    WireMessage::new(msg_type::ANIMUS, 7, p)
}

/// `[23, 1]` `_unit_frame_buy_request_clzo` (5B).
pub fn build_unit_frame_buy_request(frame_code: u8, use_npc_link: bool) -> WireMessage {
    let mut p = Vec::with_capacity(5);
    p.push(frame_code);
    p.extend_from_slice(&i32::from(use_npc_link).to_le_bytes());
    WireMessage::new(msg_type::UNIT, 1, p)
}

/// `[23, 3]` `_unit_sell_request_clzo` (5B).
pub fn build_unit_sell_request(slot_index: u8, use_npc_link: bool) -> WireMessage {
    let mut p = Vec::with_capacity(5);
    p.push(slot_index);
    p.extend_from_slice(&i32::from(use_npc_link).to_le_bytes());
    WireMessage::new(msg_type::UNIT, 3, p)
}

/// `[23, 7]` `_unit_frame_repair_request_clzo` (9B).
pub fn build_unit_repair_request(slot_index: u8, use_npc_link: bool, repair_out: bool) -> WireMessage {
    let mut p = Vec::with_capacity(9);
    p.push(slot_index);
    p.extend_from_slice(&i32::from(use_npc_link).to_le_bytes());
    p.extend_from_slice(&i32::from(repair_out).to_le_bytes());
    WireMessage::new(msg_type::UNIT, 7, p)
}

/// `[23, 13]` `_unit_delivery_request_clzo` (15B).
pub fn build_unit_delivery_request(
    slot_index: u8,
    store_index: u32,
    unit_pos: [i16; 3],
    use_npc_link: bool,
) -> WireMessage {
    let mut p = Vec::with_capacity(15);
    p.push(slot_index);
    p.extend_from_slice(&store_index.to_le_bytes());
    for c in unit_pos {
        p.extend_from_slice(&c.to_le_bytes());
    }
    p.extend_from_slice(&i32::from(use_npc_link).to_le_bytes());
    WireMessage::new(msg_type::UNIT, 13, p)
}

/// `[23, 19]` `_unit_leave_request_clzo` (6B).
pub fn build_unit_leave_request(player_pos: [i16; 3]) -> WireMessage {
    let mut p = Vec::with_capacity(6);
    for c in player_pos {
        p.extend_from_slice(&c.to_le_bytes());
    }
    WireMessage::new(msg_type::UNIT, 19, p)
}

/// `[17, 18]` `_make_tower_request_clzo` (17B + 4*N).
pub fn build_make_tower_request(
    skill_index: u16,
    pos: [i16; 3],
    tower_item_serial: u16,
    materials: &[(u16, u8, u8)],
) -> WireMessage {
    let count = materials.len().min(30);
    let mut p = Vec::with_capacity(17 + count * 4);
    p.extend_from_slice(&skill_index.to_le_bytes());
    for c in pos {
        p.extend_from_slice(&c.to_le_bytes());
    }
    p.extend_from_slice(&tower_item_serial.to_le_bytes());
    for _ in 0..3 {
        p.extend_from_slice(&0xFFFFu16.to_le_bytes());
    }
    p.push(count as u8);
    for &(item_serial, slot_idx, amount) in materials.iter().take(count) {
        p.extend_from_slice(&item_serial.to_le_bytes());
        p.push(slot_idx);
        p.push(amount);
    }
    WireMessage::new(msg_type::ASSIST, 18, p)
}

/// `[17, 20]` `_back_tower_request_clzo` (4B).
pub fn build_back_tower_request(tower_serial: u32) -> WireMessage {
    WireMessage::new(msg_type::ASSIST, 20, tower_serial.to_le_bytes().to_vec())
}

/// `[17, 27]` `_make_trap_request_clzo` (16B).
pub fn build_make_trap_request(skill_index: u16, pos: [i16; 3], trap_item_serial: u16) -> WireMessage {
    let mut p = Vec::with_capacity(16);
    p.extend_from_slice(&skill_index.to_le_bytes());
    for c in pos {
        p.extend_from_slice(&c.to_le_bytes());
    }
    p.extend_from_slice(&trap_item_serial.to_le_bytes());
    for _ in 0..3 {
        p.extend_from_slice(&0xFFFFu16.to_le_bytes());
    }
    WireMessage::new(msg_type::ASSIST, 27, p)
}

/// `[17, 38]` `_back_trap_request_clzo` (6B).
pub fn build_back_trap_request(trap_serial: u32, add_serial: u16) -> WireMessage {
    let mut p = Vec::with_capacity(6);
    p.extend_from_slice(&trap_serial.to_le_bytes());
    p.extend_from_slice(&add_serial.to_le_bytes());
    WireMessage::new(msg_type::ASSIST, 38, p)
}

/// `[14, 1]` `_mine_start_request_clzo` (4B).
pub fn build_mine_start_request(mine_index: u8, ore_index: u8, battery_serial: u16) -> WireMessage {
    let mut p = Vec::with_capacity(4);
    p.push(mine_index);
    p.push(ore_index);
    p.extend_from_slice(&battery_serial.to_le_bytes());
    WireMessage::new(msg_type::MINING, 1, p)
}

/// `[14, 3]` `_mine_cancle_request_clzo` (1B).
pub fn build_mine_cancel_request() -> WireMessage {
    WireMessage::new(msg_type::MINING, 3, vec![0])
}

/// `[14, 9]` `_ore_cutting_request_clzo` (4B).
pub fn build_ore_cutting_request(cutting_house: u8, ore_serial: u16, process_num: u8) -> WireMessage {
    let mut p = Vec::with_capacity(4);
    p.push(cutting_house);
    p.extend_from_slice(&ore_serial.to_le_bytes());
    p.push(process_num);
    WireMessage::new(msg_type::MINING, 9, p)
}

/// `[14, 11]` `_ore_into_bag_request_clzo` (5B).
pub fn build_ore_into_bag_request(res_index: u16, serial: u16, amount: u8) -> WireMessage {
    let mut p = Vec::with_capacity(5);
    p.extend_from_slice(&res_index.to_le_bytes());
    p.extend_from_slice(&serial.to_le_bytes());
    p.push(amount);
    WireMessage::new(msg_type::MINING, 11, p)
}

/// `[25, 24]` `_move_to_own_stone_map_request_clzo` (0B).
pub fn build_move_to_own_stone_map_request() -> WireMessage {
    WireMessage::new(msg_type::HOLY_STONE, 24, Vec::new())
}

/// `[26, 1]` `_propose_vote_request_clzo` (`3 + content_len` B).
pub fn build_propose_vote_request(lim_grade: u8, content: &str) -> WireMessage {
    let bytes = content.as_bytes();
    let n = bytes.len().min(1279);
    let mut p = Vec::with_capacity(3 + n);
    p.push(lim_grade);
    p.extend_from_slice(&(n as u16).to_le_bytes());
    p.extend_from_slice(&bytes[..n]);
    WireMessage::new(msg_type::VOTE, 1, p)
}

fn push_fixed_cstr(out: &mut Vec<u8>, s: &str, width: usize) {
    let start = out.len();
    out.resize(start + width, 0);
    let bytes = s.as_bytes();
    let max_copy = width.saturating_sub(1);
    let n = bytes.len().min(max_copy);
    out[start..start + n].copy_from_slice(&bytes[..n]);
}

/// `[26, 5]` `_vote_request_clzo` (5B).
pub fn build_cast_vote_request(vote_serial: i32, vote_code: u8) -> WireMessage {
    let mut p = Vec::with_capacity(5);
    p.extend_from_slice(&vote_serial.to_le_bytes());
    p.push(vote_code);
    WireMessage::new(msg_type::VOTE, 5, p)
}

/// `[56, 4]` `_pt_request_vote_clzo` (18B).
pub fn build_patriarch_vote_request(rank: u8, candidate_name: &str) -> WireMessage {
    let mut p = Vec::with_capacity(18);
    p.push(rank);
    push_fixed_cstr(&mut p, candidate_name, 17);
    WireMessage::new(msg_type::PATRIARCH, 4, p)
}

/// `[13, 120]` `_pt_request_change_tax_rate_clzo` (1B).
pub fn build_patriarch_tax_change_request(next_tax: u8) -> WireMessage {
    WireMessage::new(msg_type::UI, 120, vec![next_tax])
}

/// `[13, 115]` `_pt_request_punishment_clzo` (`20 + content_len` B).
pub fn build_patriarch_punishment_request(punish_type: u8, char_name: &str, content: &str) -> WireMessage {
    let bytes = content.as_bytes();
    let n = bytes.len().min(1279);
    let mut p = Vec::with_capacity(20 + n);
    p.push(punish_type);
    p.extend_from_slice(&(n as u16).to_le_bytes());
    push_fixed_cstr(&mut p, char_name, 17);
    p.extend_from_slice(&bytes[..n]);
    WireMessage::new(msg_type::UI, 115, p)
}

/// `[35, 201]` `_darkhole_open_request_clzo` (4B).
pub fn build_darkhole_open_request(item_serial: u32) -> WireMessage {
    WireMessage::new(msg_type::DARK_HOLE, 201, item_serial.to_le_bytes().to_vec())
}

/// `[35, 203]` `_darkhole_enter_request_clzo` (6B).
pub fn build_darkhole_enter_request(hole_index: u16, hole_serial: u32) -> WireMessage {
    let mut p = Vec::with_capacity(6);
    p.extend_from_slice(&hole_index.to_le_bytes());
    p.extend_from_slice(&hole_serial.to_le_bytes());
    WireMessage::new(msg_type::DARK_HOLE, 203, p)
}

/// `[35, 205]` `_darkhole_exit_request_clzo` (0B).
pub fn build_darkhole_exit_request() -> WireMessage {
    WireMessage::new(msg_type::DARK_HOLE, 205, Vec::new())
}

/// `[35, 210]` `_darkhole_answer_reenter_request_clzo` (7B).
pub fn build_darkhole_reenter_answer_request(enter: bool, channel_index: u16, channel_serial: u32) -> WireMessage {
    let mut p = Vec::with_capacity(7);
    p.push(u8::from(enter));
    p.extend_from_slice(&channel_index.to_le_bytes());
    p.extend_from_slice(&channel_serial.to_le_bytes());
    WireMessage::new(msg_type::DARK_HOLE, 210, p)
}

/// `[28, 1]` `_transform_siege_mode_request_clzo` (2B).
pub fn build_siege_transform_request(item_serial: u16) -> WireMessage {
    WireMessage::new(msg_type::SIEGE, 1, item_serial.to_le_bytes().to_vec())
}

/// `[28, 4]` `_release_siege_mode_request_clzo` (1B).
pub fn build_siege_release_request() -> WireMessage {
    WireMessage::new(msg_type::SIEGE, 4, vec![0])
}

/// `[8, 9]` `_enter_return_gate_request_clzo` (2B).
pub fn build_enter_return_gate_request(gate_index: u16) -> WireMessage {
    WireMessage::new(msg_type::MAP, 9, gate_index.to_le_bytes().to_vec())
}

/// `[13, 2]` Force / `[13, 4]` Animus inventory swap request (6B).
pub fn build_storage_inven_change_request(
    sub_type: u8,
    storage_code: u8,
    item_serial: u16,
    num: u8,
    replace_serial: u16,
) -> WireMessage {
    let mut p = Vec::with_capacity(6);
    p.push(storage_code);
    p.extend_from_slice(&item_serial.to_le_bytes());
    p.push(num);
    p.extend_from_slice(&replace_serial.to_le_bytes());
    WireMessage::new(msg_type::UI, sub_type, p)
}

/// `[17, 40|41|42]` Recall teleport request (25B).
pub fn build_recall_teleport_request(
    sub_type: u8,
    index_or_serial: u16,
    recall_name: &str,
    consume_serials: [u16; 3],
) -> WireMessage {
    let mut p = Vec::with_capacity(25);
    p.extend_from_slice(&index_or_serial.to_le_bytes());
    push_fixed_cstr(&mut p, recall_name, 17);
    for s in consume_serials {
        p.extend_from_slice(&s.to_le_bytes());
    }
    WireMessage::new(msg_type::ASSIST, sub_type, p)
}

/// `[17, 34]` `_decide_recall_request_clzo` (3B).
pub fn build_decide_recall_request(request_id: u16, agree: bool) -> WireMessage {
    let mut p = Vec::with_capacity(3);
    p.extend_from_slice(&request_id.to_le_bytes());
    p.push(u8::from(!agree)); // 0 = yes, 1 = no
    WireMessage::new(msg_type::ASSIST, 34, p)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn enter_world_request_is_58_bytes_with_calc_code_key() {
        let msg = build_enter_world_request(
            1234,
            &[1, 2, 3, 4],
            true,
            ZONE_PROTOCOL_VER_DEFAULT,
            NATIVE_VER_CHECK_KEY,
        );
        assert_eq!(msg.msg_type, 1);
        assert_eq!(msg.sub_type, 1);
        assert_eq!(msg.payload.len(), 58);
        assert_eq!(read_u32(&msg.payload, 0), 1234);
        assert_eq!(msg.payload[20], 1);
        assert_eq!(read_u32(&msg.payload, 21), ZONE_PROTOCOL_VER_DEFAULT);
        assert_eq!(read_cstr(&msg.payload[25..58]), NATIVE_VER_CHECK_KEY);
    }

    #[test]
    fn move_request_obfuscation_roundtrips_26_bytes() {
        let msg = build_move_request(1, [120.5, 14.0, -340.25], 7, [130, -320], 1, 0.0, 9, 0x04A2);
        assert_eq!(msg.payload.len(), 26);
        let (mt, cur, ser, tar, dir) =
            decode_move_request_loopback(&msg.payload, 9, 0x04A2).unwrap();
        assert_eq!(mt, 1);
        assert_eq!(cur, [120.5, 14.0, -340.25]);
        assert_eq!(ser, 7);
        assert_eq!(tar, [130, -320]);
        assert_eq!(dir, 1);
    }

    #[test]
    fn login_result_treats_0_and_6_as_accepted() {
        let mut p = vec![0u8; 52];
        p[0] = 6;
        p[1..5].copy_from_slice(&99u32.to_le_bytes());
        let out = decode_login_account_result(&WireMessage::new(21, 4, p)).unwrap();
        assert!(out.accepted);
        assert_eq!(out.account_serial, 99);
    }

    #[test]
    fn combat_requests_match_zoneserver_aop415_byte_sizes() {
        let gen_req = build_attack_gen_request(1, 42, 0, 0xFFFF, 0xFFFF);
        assert_eq!((gen_req.msg_type, gen_req.sub_type, gen_req.payload.len()), (5, 1, 8));

        let skill_req = build_attack_skill_request(1, 42, 0, 12, 0xFFFF, [100, -250], [0xFFFF; 3], 0xFFFF);
        assert_eq!((skill_req.msg_type, skill_req.sub_type, skill_req.payload.len()), (5, 2, 20));

        let force_req = build_attack_force_request(1, 42, [100, -250], 7, [0xFFFF; 3], 0xFFFF);
        assert_eq!((force_req.msg_type, force_req.sub_type, force_req.payload.len()), (5, 3, 17));
    }

    #[test]
    fn combat_results_decode_vanilla_10b_and_stat_uncap_14b_damage_lists() {
        let mut p_van = vec![0u8; 11 + 10];
        p_van[0] = 0;
        p_van[1..5].copy_from_slice(&1001u32.to_le_bytes());
        p_van[8] = 1; // critical
        p_van[10] = 1; // 1 target
        p_van[11] = 1; // monster
        p_van[12..16].copy_from_slice(&5005u32.to_le_bytes());
        p_van[16..18].copy_from_slice(&4321u16.to_le_bytes());
        let res_v = decode_combat_attack_result(&WireMessage::new(5, 7, p_van), WireMode::Vanilla415).unwrap();
        assert!(res_v.critical);
        assert_eq!(res_v.targets[0].damage, 4321);

        let mut p_uncap = vec![0u8; 11 + 14];
        p_uncap[1..5].copy_from_slice(&1001u32.to_le_bytes());
        p_uncap[10] = 1;
        p_uncap[12..16].copy_from_slice(&5005u32.to_le_bytes());
        p_uncap[16..20].copy_from_slice(&250_000u32.to_le_bytes());
        let res_u = decode_combat_attack_result(&WireMessage::new(5, 7, p_uncap), WireMode::StatUncap32).unwrap();
        assert_eq!(res_u.targets[0].damage, 250_000);
    }

    #[test]
    fn chat_and_assist_and_party_codecs_roundtrip() {
        let chat_req = build_chat_text_request(7, "%bot spawn all 500");
        assert_eq!((chat_req.msg_type, chat_req.sub_type, chat_req.payload.len()), (2, 7, 257));
        assert_eq!(chat_req.payload[0], 19);

        let mut receipt = vec![0u8; 26 + 6];
        receipt[0] = 0;
        receipt[1..5].copy_from_slice(&77u32.to_le_bytes());
        receipt[5..8].copy_from_slice(b"Nyx");
        receipt[25] = 6;
        receipt[26..32].copy_from_slice(b"Hello\0");
        let dec_chat = decode_chat_receipt(&WireMessage::new(2, 10, receipt)).unwrap();
        assert_eq!(dec_chat.sender_name, "Nyx");
        assert_eq!(dec_chat.text, "Hello");

        let mut buff_p = vec![0u8; 25];
        buff_p[0] = 2;
        buff_p[1..3].copy_from_slice(&15u16.to_le_bytes());
        buff_p[3..5].copy_from_slice(&120u16.to_le_bytes());
        buff_p[9..15].copy_from_slice(b"Archon");
        let buff = decode_assist_insert(&WireMessage::new(17, 10, buff_p), 900).unwrap();
        assert!(buff.active);
        assert_eq!(buff.effect_index, 15);
        assert_eq!(buff.left_time_sec, 120);
        assert_eq!(buff.caster_name, "Archon");

        let mut pty_p = vec![0u8; 17];
        pty_p[0..4].copy_from_slice(&901u32.to_le_bytes());
        pty_p[4..6].copy_from_slice(&7500u16.to_le_bytes());
        pty_p[10] = 65;
        let pty = decode_party_member_update(&WireMessage::new(16, 19, pty_p)).unwrap();
        assert_eq!(pty.serial, 901);
        assert_eq!(pty.level, 65);
        assert!((pty.hp_ratio - 0.75).abs() < 1e-4);
    }

    #[test]
    fn portal_move_request_and_result_roundtrip() {
        let req = build_move_portal_request(2, [0xFFFF, 0xFFFF, 0xFFFF]);
        assert_eq!((req.msg_type, req.sub_type, req.payload.len()), (8, 1, 7));
        assert_eq!(req.payload[0], 2);

        let mut resp = vec![0u8; 14];
        resp[0] = 0;
        resp[1] = 5; // Sette Desert
        resp[2..6].copy_from_slice(&3454.0f32.to_le_bytes());
        resp[6..10].copy_from_slice(&312.0f32.to_le_bytes());
        resp[10..14].copy_from_slice(&3335.0f32.to_le_bytes());
        let dec = decode_move_portal_result(&WireMessage::new(8, 2, resp)).unwrap();
        assert_eq!(dec.err_code, 0);
        assert_eq!(dec.map_index, 5);
        assert_eq!(dec.target_pos, [3454.0, 312.0, 3335.0]);
    }

    #[test]
    fn atmosphere_sync_packets_roundtrip_and_reject_malformed() {
        let wt = WorldTimeSync {
            version: ATMOSPHERE_CONTRACT_VERSION,
            day_fraction: 0.375,
            day_length_sec: 6000.0,
            slew: true,
            server_unix_ms: Some(1_735_000_000_000),
        };
        let wt_msg = build_world_time_sync(&wt);
        assert_eq!((wt_msg.msg_type, wt_msg.sub_type, wt_msg.payload.len()), (251, 1, 18));
        assert_eq!(decode_world_time_sync(&wt_msg).unwrap(), wt);

        let ws = WeatherStateSync {
            version: ATMOSPHERE_CONTRACT_VERSION,
            state_id: "storm".into(),
            intensity: 0.85,
            transition_sec: 15.0,
            seed: Some(0xDEAD_BEEF),
            map_id: Some("mountain_beast".into()),
        };
        let ws_msg = build_weather_state_sync(&ws);
        assert_eq!(decode_weather_state_sync(&ws_msg).unwrap(), ws);

        let cw = ChipWarPhaseSync {
            version: ATMOSPHERE_CONTRACT_VERSION,
            phase: 3,
            progress: 0.625,
            winner_faction: 1,
            map_id: Some("crag_mine".into()),
        };
        let cw_msg = build_chip_war_phase_sync(&cw);
        assert_eq!(decode_chip_war_phase_sync(&cw_msg).unwrap(), cw);

        let snap = AtmosphereSnapshot {
            version: ATMOSPHERE_CONTRACT_VERSION,
            server_unix_ms: Some(1_735_000_123_456),
            day_fraction: Some(0.5),
            day_length_s: Some(6000.0),
            map_id: Some("crag_mine".into()),
            weather_id: Some("thunder".into()),
            intensity: Some(0.9),
            transition_s: Some(12.0),
            seed: Some(42_4242),
            war_phase: Some(2),
            war_progress: Some(0.5),
            war_winner: Some(-1),
        };
        let snap_msg = build_atmosphere_snapshot(&snap);
        assert_eq!(decode_atmosphere_snapshot(&snap_msg).unwrap(), snap);

        let req = build_atmosphere_sync_request("crag_mine");
        assert_eq!((req.msg_type, req.sub_type), (251, 10));
        assert_eq!(req.payload[0], ATMOSPHERE_CONTRACT_VERSION);
        assert_eq!(req.payload[1], 9);

        // Truncated & unsupported version rejection
        assert!(matches!(
            decode_world_time_sync(&WireMessage::new(251, 1, vec![1, 0, 0])),
            Err(PacketError::TruncatedPayload { .. })
        ));
        let mut bad_ver = wt_msg.clone();
        bad_ver.payload[0] = 99;
        assert!(matches!(
            decode_world_time_sync(&bad_ver),
            Err(PacketError::UnsupportedVersion { actual: 99, .. })
        ));
        assert!(matches!(
            decode_atmosphere_snapshot(&WireMessage::new(251, 4, vec![1, 0x01, 0x00, 0x00])),
            Err(PacketError::TruncatedPayload { .. })
        ));
    }

    #[test]
    fn s1_golden_hex_fixtures_match_zoneserver_contract() {
        // [251, 11] ServerCapabilities golden hex: 01 00 08 04 00 24 89 01 00
        let cap_golden: [u8; 9] = [0x01, 0x00, 0x08, 0x04, 0x00, 0x24, 0x89, 0x01, 0x00];
        let cap = ServerCapabilities {
            contract_version: ATMOSPHERE_CONTRACT_VERSION,
            wire_mode: 0,
            max_party_size: 8,
            flags: CAP_FLAG_ATMOSPHERE_SYNC,
            protocol_version: ZONE_PROTOCOL_VER_NATIVE_CLIENT_415,
        };
        let cap_msg = build_server_capabilities(&cap);
        assert_eq!(cap_msg.payload.as_slice(), &cap_golden);
        let decoded_cap = decode_server_capabilities(&cap_msg).unwrap();
        assert_eq!(decoded_cap, cap);
        assert!(!decoded_cap.stat_uncap32());
        assert!(!decoded_cap.relic_collection());
        assert!(decoded_cap.atmosphere_sync());

        // [1, 10] _add_char_request_zone (28B)
        let add_req = build_create_char_request(0, "SynBot", 0, "BWB0", 0x0102_0304);
        assert_eq!((add_req.msg_type, add_req.sub_type, add_req.payload.len()), (1, 10, 28));
        assert_eq!(add_req.payload[0], 0);
        assert_eq!(read_cstr(&add_req.payload[1..18]), "SynBot");
        assert_eq!(add_req.payload[18], 0);
        assert_eq!(read_cstr(&add_req.payload[19..24]), "BWB0");
        assert_eq!(read_u32(&add_req.payload, 24), 0x0102_0304);

        // [1, 11], [1, 13], [1, 7] lobby results
        let add_res = decode_create_char_result(&WireMessage::new(1, 11, vec![0, 2])).unwrap();
        assert_eq!(add_res, CreateCharOutcome { ret_code: 0, slot_index: 2 });
        let del_res = decode_delete_char_result(&WireMessage::new(1, 13, vec![0, 2])).unwrap();
        assert_eq!(del_res, DeleteCharOutcome { ret_code: 0, slot_index: 2 });
        assert_eq!(decode_move_lobby_result(&WireMessage::new(1, 7, vec![0])).unwrap(), 0);

        // [3, 6] _inven_download_result_zocl (3 + 21B = 24B)
        let mut inv_p = vec![0u8; 24];
        inv_p[0] = 0; // ret_code
        inv_p[1] = 5; // bag_num
        inv_p[2] = 1; // count
        inv_p[3] = 6; // weapon table
        inv_p[4..6].copy_from_slice(&42u16.to_le_bytes());
        inv_p[6..14].copy_from_slice(&100u64.to_le_bytes());
        inv_p[14] = 3; // client_index
        let inv = decode_inven_download_result(&WireMessage::new(3, 6, inv_p)).unwrap();
        assert_eq!(inv.ret_code, 0);
        assert_eq!(inv.bag_num, 5);
        assert_eq!(inv.items.len(), 1);
        assert_eq!(inv.items[0].table_code, 6);
        assert_eq!(inv.items[0].item_index, 42);
        assert_eq!(inv.items[0].dur_point, 100);

        // [3, 20] _itembox_create_zocl (25B) + [3, 28] destroy (2B) + [3, 22] player destroy (7B)
        let mut box_p = vec![0u8; 25];
        box_p[0] = 20; // loot
        box_p[1..3].copy_from_slice(&7u16.to_le_bytes());
        box_p[3] = 5;
        box_p[4..6].copy_from_slice(&99u16.to_le_bytes());
        box_p[6..10].copy_from_slice(&1234u32.to_le_bytes());
        box_p[18..20].copy_from_slice(&(-120i16).to_le_bytes());
        box_p[20..22].copy_from_slice(&45i16.to_le_bytes());
        box_p[22..24].copy_from_slice(&310i16.to_le_bytes());
        let ib = decode_itembox_create(&WireMessage::new(3, 20, box_p)).unwrap();
        assert_eq!(ib.box_index, 99);
        assert_eq!(ib.pos, [-120.0, 45.0, 310.0]);
        assert_eq!(decode_itembox_destroy(&WireMessage::new(3, 28, 99u16.to_le_bytes().to_vec())).unwrap(), 99);

        let mut pd_p = vec![0u8; 7];
        pd_p[0..2].copy_from_slice(&12u16.to_le_bytes());
        pd_p[2..6].copy_from_slice(&888u32.to_le_bytes());
        pd_p[6] = 1;
        let pg = decode_player_destroy(&WireMessage::new(3, 22, pd_p)).unwrap();
        assert_eq!(pg, PlayerGone { net_index: 12, serial: 888, state: 1 });

        // [8, 1] _move_potal_request_clzo golden hex: 02 ff ff ff ff ff ff
        let portal_req = build_move_portal_request(2, [0xFFFF; 3]);
        assert_eq!(portal_req.payload.as_slice(), &[0x02, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF]);

        // [8, 2] _move_potal_result_zocl golden hex: 00 04 00 00 c8 42 00 00 20 41 00 00 48 c3
        let portal_res_golden: [u8; 14] = [
            0x00, 0x04, 0x00, 0x00, 0xC8, 0x42, 0x00, 0x00, 0x20, 0x41, 0x00, 0x00, 0x48, 0xC3,
        ];
        let pr = decode_move_portal_result(&WireMessage::new(8, 2, portal_res_golden.to_vec())).unwrap();
        assert_eq!(pr.err_code, 0);
        assert_eq!(pr.map_index, 4);
        assert_eq!(pr.target_pos, [100.0, 10.0, -200.0]);
    }

    #[test]
    fn s2_golden_hex_fixtures_match_zoneserver_contract() {
        // [17, 1] _force_request_clzo (16B): force_serial=12, dst=(0, 0, 1001), att=0, consume=[0xFFFF; 3]
        let f_req = build_force_buff_request(12, 0, 0, 1001);
        let f_golden: [u8; 16] = [
            0x0C, 0x00, 0x00, 0x00, 0x00, 0xE9, 0x03, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF,
            0xFF, 0xFF,
        ];
        assert_eq!((f_req.msg_type, f_req.sub_type), (17, 1));
        assert_eq!(f_req.payload.as_slice(), &f_golden);

        // [7, 2] _itembox_take_request_clzo (4B): box_index=5, add_serial=0xFFFF
        let take_req = build_itembox_take_request(5, 0xFFFF);
        assert_eq!((take_req.msg_type, take_req.sub_type), (7, 2));
        assert_eq!(take_req.payload.as_slice(), &[0x05, 0x00, 0xFF, 0xFF]);

        // [11, 1] _level_up_zocl (5B): serial=1001, level=31
        let lv = decode_level_up(&WireMessage::new(11, 1, vec![0xE9, 0x03, 0x00, 0x00, 0x1F])).unwrap();
        assert_eq!(lv, PlayerLevelUp { serial: 1001, level: 31 });

        // [11, 4] _exp_alter_zocl (4B): 25.00 % of the level
        let exp = decode_alter_exp(&WireMessage::new(11, 4, 25_000_000u32.to_le_bytes().to_vec())).unwrap();
        assert_eq!(exp, 25_000_000);

        // [5, 6] _attack_error_result_zocl (1B): -2 (OUT_OF_RANGE)
        assert_eq!(decode_attack_error(&WireMessage::new(5, 6, vec![0xFE])).unwrap(), -2);

        // [7, 3] _itembox_take_new_result_zocl error (1B): 11 (BAG_FULL)
        let bag_full = decode_itembox_take_new_result(&WireMessage::new(7, 3, vec![11])).unwrap();
        assert_eq!(bag_full.error_code, 11);
    }

    #[test]
    fn s3_golden_hex_fixtures_match_zoneserver_contract() {
        // [12, 11] _exchange_gold_for_dalant_request_clzo (4B): gold=100
        let ex = build_exchange_gold_for_dalant_request(100);
        assert_eq!((ex.msg_type, ex.sub_type), (12, 11));
        assert_eq!(ex.payload.as_slice(), &[0x64, 0x00, 0x00, 0x00]);

        // [34, 14] _trunk_io_move_request_clzo (5B): inven->trunk, serial=10, slot=0
        let tm = build_trunk_io_move_request(0, 1, 10, 0);
        assert_eq!((tm.msg_type, tm.sub_type), (34, 14));
        assert_eq!(tm.payload.as_slice(), &[0x00, 0x01, 0x0A, 0x00, 0x00]);

        // [18, 19] _d_trade_bet_request_clzo (5B): dalant=0, amount=5000
        let dt_bet = build_dtrade_bet_request(0, 5000);
        assert_eq!((dt_bet.msg_type, dt_bet.sub_type), (18, 19));
        assert_eq!(dt_bet.payload.as_slice(), &[0x00, 0x88, 0x13, 0x00, 0x00]);

        // [58, 9] _post_serial_request_clzo (4B): post_serial=1
        let post_claim = build_post_serial_request(9, 1);
        assert_eq!((post_claim.msg_type, post_claim.sub_type), (58, 9));
        assert_eq!(post_claim.payload.as_slice(), &[0x01, 0x00, 0x00, 0x00]);
    }

    #[test]
    fn s4_golden_hex_fixtures_match_zoneserver_contract() {
        // [2, 3] ChatFarRequest whisper (21B): dst="Alice", text="Hi"
        let wh = build_chat_whisper_request("Alice", "Hi");
        assert_eq!((wh.msg_type, wh.sub_type), (2, 3));
        let mut expected_wh = vec![0u8; 21];
        expected_wh[0..5].copy_from_slice(b"Alice");
        expected_wh[17] = 3;
        expected_wh[18..20].copy_from_slice(b"Hi");
        assert_eq!(wh.payload, expected_wh);

        // [16, 28] _alter_party_loot_share_request_clzo (1B): mode=2
        let pls = build_party_loot_share_request(2);
        assert_eq!((pls.msg_type, pls.sub_type), (16, 28));
        assert_eq!(pls.payload.as_slice(), &[0x02]);

        // [27, 1] _guild_establish_request_clzo (17B): "Vanguard"
        let ge = build_guild_establish_request("Vanguard");
        assert_eq!((ge.msg_type, ge.sub_type), (27, 1));
        let mut expected_ge = vec![0u8; 17];
        expected_ge[0..8].copy_from_slice(b"Vanguard");
        assert_eq!(ge.payload, expected_ge);

        // [31, 12] _buddy_add_answer_clzo (7B): accept=true, asker_idx=0, asker_serial=1001
        let ba = build_buddy_add_answer_request(0, 1001, true);
        assert_eq!((ba.msg_type, ba.sub_type), (31, 12));
        assert_eq!(ba.payload.as_slice(), &[0x01, 0x00, 0x00, 0xE9, 0x03, 0x00, 0x00]);

        // [24, 17] _npc_quest_request_clzo (8B): store=1, quest=10
        let nq = build_quest_npc_accept_request(1, 10);
        assert_eq!((nq.msg_type, nq.sub_type), (24, 17));
        assert_eq!(nq.payload.as_slice(), &[0x01, 0x00, 0x00, 0x00, 0x0A, 0x00, 0x00, 0x00]);
    }

    #[test]
    fn s5_golden_hex_fixtures_match_zoneserver_contract() {
        // 1. [35, 201] _darkhole_open_request_clzo (4B): item_serial=100
        let dh_open = build_darkhole_open_request(100);
        assert_eq!((dh_open.msg_type, dh_open.sub_type), (35, 201));
        assert_eq!(dh_open.payload.as_slice(), &[0x64, 0x00, 0x00, 0x00]);

        // 2. [35, 203] _darkhole_enter_request_clzo (6B): hole_index=1, hole_serial=500
        let dh_enter = build_darkhole_enter_request(1, 500);
        assert_eq!((dh_enter.msg_type, dh_enter.sub_type), (35, 203));
        assert_eq!(dh_enter.payload.as_slice(), &[0x01, 0x00, 0xF4, 0x01, 0x00, 0x00]);

        // 3. [28, 1] _transform_siege_mode_request_clzo (2B): item_serial=42
        let siege = build_siege_transform_request(42);
        assert_eq!((siege.msg_type, siege.sub_type), (28, 1));
        assert_eq!(siege.payload.as_slice(), &[0x2A, 0x00]);

        // 4. [26, 5] _vote_request_clzo (5B): vote_serial=7, code=1
        let vote = build_cast_vote_request(7, 1);
        assert_eq!((vote.msg_type, vote.sub_type), (26, 5));
        assert_eq!(vote.payload.as_slice(), &[0x07, 0x00, 0x00, 0x00, 0x01]);

        // 5. [8, 9] _enter_return_gate_request_clzo (2B): gate_index=3
        let rg = build_enter_return_gate_request(3);
        assert_eq!((rg.msg_type, rg.sub_type), (8, 9));
        assert_eq!(rg.payload.as_slice(), &[0x03, 0x00]);

        // 6. [13, 2] _force_inven_change_request_clzo (6B): storage=0, serial=10, num=1, replace=20
        let fc = build_storage_inven_change_request(2, 0, 10, 1, 20);
        assert_eq!((fc.msg_type, fc.sub_type), (13, 2));
        assert_eq!(fc.payload.as_slice(), &[0x00, 0x0A, 0x00, 0x01, 0x14, 0x00]);

        // Atmosphere Sync cross-check: [251, 10] AtmosphereSyncRequest("resources")
        let atmo_req = build_atmosphere_sync_request("resources");
        assert_eq!((atmo_req.msg_type, atmo_req.sub_type), (251, 10));
        assert_eq!(atmo_req.payload.as_slice(), b"\x01\x09resources");
    }
}

#[cfg(test)]
mod chat_2a_tests {
    use super::*;

    #[test]
    fn requests_have_the_server_layout() {
        let line = build_chat_text_request(5, "hi");
        assert_eq!((line.sub_type, line.payload.len(), line.payload[0]), (5, 257, 3));
        let trade = build_chat_text_request(20, "hi");
        assert_eq!((trade.sub_type, trade.payload.len()), (20, 258));
        assert_eq!(&trade.payload[..4], &[0, 3, b'h', b'i']);
        // 127 two-byte characters are 254 bytes: the last one does not fit.
        let long = build_chat_text_request(2, &"\u{e9}".repeat(127));
        assert_eq!((long.payload[0], long.payload.len()), (253, 257));
        assert_eq!(build_chat_guild_request(0, &"a".repeat(400)).payload[4], 254);
    }

    #[test]
    fn announcements_and_notices_are_read() {
        let mut p = vec![0u8; 26];
        p[0] = 7;
        p[1] = 1;
        p[2..6].copy_from_slice(&42u32.to_le_bytes());
        p[6..9].copy_from_slice(b"Ann");
        p[25] = 3;
        p.extend_from_slice(b"yo\0");
        let chat = decode_chat_receipt(&WireMessage::new(2, 11, p.clone())).unwrap();
        assert_eq!((chat.message_type, chat.sender_serial, chat.race_code), (7, 42, 1));
        assert_eq!((chat.sender_name.as_str(), chat.text.as_str()), ("Ann", "yo"));
        p.truncate(27);
        assert!(decode_chat_receipt(&WireMessage::new(2, 11, p)).is_err());
        let refused = decode_chat_receipt(&WireMessage::new(2, 100, vec![1])).unwrap();
        assert_eq!(refused.message_type, 255);
        let mut other_race = vec![0u8; 27];
        other_race[23] = 1;
        other_race[25] = 1;
        let hidden = decode_chat_receipt(&WireMessage::new(2, 10, other_race)).unwrap();
        assert!(hidden.text.is_empty());
    }
}
