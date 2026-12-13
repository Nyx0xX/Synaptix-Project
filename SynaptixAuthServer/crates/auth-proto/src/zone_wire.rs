//! Private ZoneServer <-> AccountServer wire packets (`29000`):
//! `type0 = 1`, `type0 = 20` (ping), `type0 = 50` (control/status).
//!
//! Verified 1:1 against `Synaptix-ZoneServer/src/GlobalHeader.h:447-693, 7856-7865`
//! and `00.OriginalSource (IDA)/AccountServerSD.exe.h`.

use crate::frame::RfFrame;
use crate::{read_cstr, write_cstr, ClId, GlbId, ProtoError, WinSystemTime};

pub const TYPE_ACCOUNT: u8 = 1;
pub const TYPE_PING: u8 = 20;
pub const TYPE_CONTROL: u8 = 50;

pub mod acct_sub {
    pub const OPEN_WORLD_REQ: u8 = 1;
    pub const OPEN_WORLD_OK: u8 = 2;
    pub const START_WORLD_REQ: u8 = 3;
    pub const STOP_WORLD_REQ: u8 = 4;
    pub const LOGOUT_REQ: u8 = 5;
    pub const FORCE_CLOSE_CMD: u8 = 7;
    pub const TRANS_ACCOUNT_INFORM: u8 = 8;
    pub const TRANS_ACCOUNT_REPORT: u8 = 9;
    pub const ENTER_WORLD_REQ: u8 = 10;
    pub const ENTER_WORLD_RES: u8 = 11;
    pub const SELECT_AVATOR_REPORT: u8 = 12;
    pub const ENTER_LOBBY_REPORT: u8 = 13;
    pub const FIREGUARD_BLOCK_REQ: u8 = 14;
    pub const UILOCK_INIT_REQ: u8 = 15;
    pub const UILOCK_INIT_RES: u8 = 16;
    pub const UILOCK_UPDATE_REQ: u8 = 17;
    pub const UILOCK_UPDATE_RES: u8 = 18;
    pub const UILOCK_REFRESH_REQ: u8 = 19;
    pub const UILOCK_REFRESH_RES: u8 = 20;
    pub const OPEN_WORLD_FAIL: u8 = 22;
    pub const FIREGUARD_DIV_BLOCK_REQ: u8 = 22;
    pub const APEX_BLOCK_REQ: u8 = 28;
    pub const CASHDB_SETTING_REQ: u8 = 31;
    pub const CASHDB_SETTING_RES: u8 = 32;
}

pub mod ctrl_sub {
    pub const WORLD_SERVICE_INFORM: u8 = 1;
    pub const WORLD_SERVICE_REPORT: u8 = 2;
    pub const WORLD_EXIT_INFORM: u8 = 3;
    pub const WORLD_MSG_INFORM: u8 = 5;
    pub const CHAT_LOCK_CMD: u8 = 7;
    pub const USER_NUM_REPORT: u8 = 100;
    pub const HOLY_QUEST_REPORT: u8 = 101;
    pub const HOLY_QUEST_NOW_REPORT: u8 = 102;
    pub const USER_BLOCK_REQ: u8 = 110;
    pub const USER_BLOCK_RES: u8 = 111;
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum ZoneInbound {
    Ping,
    OpenWorldRequest {
        world_name: String,
        run_mode: u8,
        world_server_ip: [u8; 4],
        hash: [u8; 32],
    },
    StartWorldRequest {
        gate_ip: [u8; 4],
        gate_port: u16,
    },
    StopWorldRequest,
    LogoutAccountRequest {
        gid_global: GlbId,
    },
    TransAccountReport {
        gid_global: GlbId,
        ret_code: u8,
    },
    EnterWorldRequest {
        gid_global: GlbId,
        id_local: ClId,
        connect_ip: [u8; 4],
    },
    SelectAvatorReport {
        gid_global: GlbId,
        char_name: String,
        avator_serial: u32,
        level: u8,
    },
    EnterLobbyReport {
        gid_global: GlbId,
    },
    FireguardBlockRequest {
        account_id: String,
    },
    FireguardDivideBlockRequest {
        account_id: String,
        account_serial: u32,
        ip: [u8; 4],
    },
    ApexBlockRequest {
        account_id: String,
        account_serial: u32,
        ip: [u8; 4],
    },
    UILockInitRequest {
        user_index: u16,
        account_serial: u32,
        uilock_pw: String,
        hint_index: u8,
        hint_answer: String,
    },
    UILockUpdateRequest {
        user_index: u16,
        account_serial: u32,
        uilock_pw: String,
        hint_index: u8,
        hint_answer: String,
    },
    UILockRefreshRequest {
        account_serial: u32,
        fail_cnt: u8,
        find_pass_fail_cnt: u8,
        gid_global: GlbId,
    },
    CashDbSettingRequest,
    WorldServiceReport {
        before: bool,
        after: bool,
    },
    UserNumReport {
        avg: u32,
        max: u32,
        bellato: u32,
        cora: u32,
        accretia: u32,
        log_date: String,
    },
    HolyQuestReport {
        race: u8,
        dst_race: u8,
        char_name: String,
    },
    HolyQuestNowReport {
        master_race: u8,
    },
    UserBlockRequest {
        block_type: u8,
        period: i32,
        gid_target: GlbId,
        cid_gm: ClId,
        reason: String,
        writer: String,
        account_serial: u32,
    },
    Unknown {
        type0: u8,
        type1: u8,
    },
}

fn check_len(type0: u8, type1: u8, payload: &[u8], expected: usize) -> Result<(), ProtoError> {
    if payload.len() < expected {
        return Err(ProtoError::TruncatedPayload {
            type0,
            type1,
            expected,
            actual: payload.len(),
        });
    }
    Ok(())
}

pub fn decode_zone_inbound(frame: &RfFrame) -> Result<ZoneInbound, ProtoError> {
    let p = &frame.payload;
    match (frame.type0, frame.type1) {
        (TYPE_PING, 1) => Ok(ZoneInbound::Ping),
        (TYPE_ACCOUNT, acct_sub::OPEN_WORLD_REQ) => {
            check_len(TYPE_ACCOUNT, acct_sub::OPEN_WORLD_REQ, p, 70)?;
            Ok(ZoneInbound::OpenWorldRequest {
                world_name: read_cstr(&p[0..33]),
                run_mode: p[33],
                world_server_ip: p[34..38].try_into().unwrap(),
                hash: p[38..70].try_into().unwrap(),
            })
        }
        (TYPE_ACCOUNT, acct_sub::START_WORLD_REQ) => {
            check_len(TYPE_ACCOUNT, acct_sub::START_WORLD_REQ, p, 6)?;
            Ok(ZoneInbound::StartWorldRequest {
                gate_ip: p[0..4].try_into().unwrap(),
                gate_port: u16::from_le_bytes([p[4], p[5]]),
            })
        }
        (TYPE_ACCOUNT, acct_sub::STOP_WORLD_REQ) => Ok(ZoneInbound::StopWorldRequest),
        (TYPE_ACCOUNT, acct_sub::LOGOUT_REQ) => {
            check_len(TYPE_ACCOUNT, acct_sub::LOGOUT_REQ, p, 8)?;
            Ok(ZoneInbound::LogoutAccountRequest {
                gid_global: GlbId::from_bytes(&p[0..8]),
            })
        }
        (TYPE_ACCOUNT, acct_sub::TRANS_ACCOUNT_REPORT) => {
            check_len(TYPE_ACCOUNT, acct_sub::TRANS_ACCOUNT_REPORT, p, 9)?;
            Ok(ZoneInbound::TransAccountReport {
                gid_global: GlbId::from_bytes(&p[0..8]),
                ret_code: p[8],
            })
        }
        (TYPE_ACCOUNT, acct_sub::ENTER_WORLD_REQ) => {
            check_len(TYPE_ACCOUNT, acct_sub::ENTER_WORLD_REQ, p, 18)?;
            Ok(ZoneInbound::EnterWorldRequest {
                gid_global: GlbId::from_bytes(&p[0..8]),
                id_local: ClId::from_bytes(&p[8..14]),
                connect_ip: p[14..18].try_into().unwrap(),
            })
        }
        (TYPE_ACCOUNT, acct_sub::SELECT_AVATOR_REPORT) => {
            check_len(TYPE_ACCOUNT, acct_sub::SELECT_AVATOR_REPORT, p, 30)?;
            Ok(ZoneInbound::SelectAvatorReport {
                gid_global: GlbId::from_bytes(&p[0..8]),
                char_name: read_cstr(&p[8..25]),
                avator_serial: u32::from_le_bytes(p[25..29].try_into().unwrap()),
                level: p[29],
            })
        }
        (TYPE_ACCOUNT, acct_sub::ENTER_LOBBY_REPORT) => {
            check_len(TYPE_ACCOUNT, acct_sub::ENTER_LOBBY_REPORT, p, 8)?;
            Ok(ZoneInbound::EnterLobbyReport {
                gid_global: GlbId::from_bytes(&p[0..8]),
            })
        }
        (TYPE_ACCOUNT, acct_sub::FIREGUARD_BLOCK_REQ) => {
            check_len(TYPE_ACCOUNT, acct_sub::FIREGUARD_BLOCK_REQ, p, 13)?;
            Ok(ZoneInbound::FireguardBlockRequest {
                account_id: read_cstr(&p[0..13]),
            })
        }
        (TYPE_ACCOUNT, acct_sub::FIREGUARD_DIV_BLOCK_REQ) => {
            check_len(TYPE_ACCOUNT, acct_sub::FIREGUARD_DIV_BLOCK_REQ, p, 21)?;
            Ok(ZoneInbound::FireguardDivideBlockRequest {
                account_id: read_cstr(&p[0..13]),
                account_serial: u32::from_le_bytes(p[13..17].try_into().unwrap()),
                ip: p[17..21].try_into().unwrap(),
            })
        }
        (TYPE_ACCOUNT, acct_sub::APEX_BLOCK_REQ) => {
            check_len(TYPE_ACCOUNT, acct_sub::APEX_BLOCK_REQ, p, 21)?;
            Ok(ZoneInbound::ApexBlockRequest {
                account_id: read_cstr(&p[0..13]),
                account_serial: u32::from_le_bytes(p[13..17].try_into().unwrap()),
                ip: p[17..21].try_into().unwrap(),
            })
        }
        (TYPE_ACCOUNT, acct_sub::UILOCK_INIT_REQ) => {
            check_len(TYPE_ACCOUNT, acct_sub::UILOCK_INIT_REQ, p, 37)?;
            Ok(ZoneInbound::UILockInitRequest {
                user_index: u16::from_le_bytes([p[0], p[1]]),
                account_serial: u32::from_le_bytes(p[2..6].try_into().unwrap()),
                uilock_pw: read_cstr(&p[6..19]),
                hint_index: p[19],
                hint_answer: read_cstr(&p[20..37]),
            })
        }
        (TYPE_ACCOUNT, acct_sub::UILOCK_UPDATE_REQ) => {
            check_len(TYPE_ACCOUNT, acct_sub::UILOCK_UPDATE_REQ, p, 37)?;
            Ok(ZoneInbound::UILockUpdateRequest {
                user_index: u16::from_le_bytes([p[0], p[1]]),
                account_serial: u32::from_le_bytes(p[2..6].try_into().unwrap()),
                uilock_pw: read_cstr(&p[6..19]),
                hint_index: p[19],
                hint_answer: read_cstr(&p[20..37]),
            })
        }
        (TYPE_ACCOUNT, acct_sub::UILOCK_REFRESH_REQ) => {
            check_len(TYPE_ACCOUNT, acct_sub::UILOCK_REFRESH_REQ, p, 14)?;
            Ok(ZoneInbound::UILockRefreshRequest {
                account_serial: u32::from_le_bytes(p[0..4].try_into().unwrap()),
                fail_cnt: p[4],
                find_pass_fail_cnt: p[5],
                gid_global: GlbId::from_bytes(&p[6..14]),
            })
        }
        (TYPE_ACCOUNT, acct_sub::CASHDB_SETTING_REQ) => Ok(ZoneInbound::CashDbSettingRequest),
        (TYPE_CONTROL, ctrl_sub::WORLD_SERVICE_REPORT) => {
            check_len(TYPE_CONTROL, ctrl_sub::WORLD_SERVICE_REPORT, p, 2)?;
            Ok(ZoneInbound::WorldServiceReport {
                before: p[0] != 0,
                after: p[1] != 0,
            })
        }
        (TYPE_CONTROL, ctrl_sub::USER_NUM_REPORT) => {
            check_len(TYPE_CONTROL, ctrl_sub::USER_NUM_REPORT, p, 37)?;
            Ok(ZoneInbound::UserNumReport {
                avg: u32::from_le_bytes(p[0..4].try_into().unwrap()),
                max: u32::from_le_bytes(p[4..8].try_into().unwrap()),
                bellato: u32::from_le_bytes(p[8..12].try_into().unwrap()),
                cora: u32::from_le_bytes(p[12..16].try_into().unwrap()),
                accretia: u32::from_le_bytes(p[16..20].try_into().unwrap()),
                log_date: read_cstr(&p[20..37]),
            })
        }
        (TYPE_CONTROL, ctrl_sub::HOLY_QUEST_REPORT) => {
            check_len(TYPE_CONTROL, ctrl_sub::HOLY_QUEST_REPORT, p, 19)?;
            Ok(ZoneInbound::HolyQuestReport {
                race: p[0],
                dst_race: p[1],
                char_name: read_cstr(&p[2..19]),
            })
        }
        (TYPE_CONTROL, ctrl_sub::HOLY_QUEST_NOW_REPORT) => {
            check_len(TYPE_CONTROL, ctrl_sub::HOLY_QUEST_NOW_REPORT, p, 1)?;
            Ok(ZoneInbound::HolyQuestNowReport { master_race: p[0] })
        }
        (TYPE_CONTROL, ctrl_sub::USER_BLOCK_REQ) => {
            check_len(TYPE_CONTROL, ctrl_sub::USER_BLOCK_REQ, p, 87)?;
            Ok(ZoneInbound::UserBlockRequest {
                block_type: p[0],
                period: i32::from_le_bytes(p[1..5].try_into().unwrap()),
                gid_target: GlbId::from_bytes(&p[5..13]),
                cid_gm: ClId::from_bytes(&p[13..19]),
                reason: read_cstr(&p[19..51]),
                writer: read_cstr(&p[51..83]),
                account_serial: u32::from_le_bytes(p[83..87].try_into().unwrap()),
            })
        }
        (t0, t1) => Ok(ZoneInbound::Unknown {
            type0: t0,
            type1: t1,
        }),
    }
}

/// `[1, 2]` (`_open_world_success_acwr`, 51B payload -> 55B frame).
pub fn encode_open_world_success(
    world_code: u8,
    db_name: &str,
    db_ip: &str,
    world_type: u8,
) -> RfFrame {
    let mut buf = vec![0u8; 51];
    buf[0] = world_code;
    buf[1..33].copy_from_slice(&write_cstr::<32>(db_name));
    buf[33..50].copy_from_slice(&write_cstr::<17>(db_ip));
    buf[50] = world_type;
    RfFrame::new(TYPE_ACCOUNT, acct_sub::OPEN_WORLD_OK, buf)
}

/// `[1, 22]` (`_open_world_failure_acwr`, 64B payload -> 68B frame).
pub fn encode_open_world_failure(err: &str) -> RfFrame {
    let msg: [u8; 64] = write_cstr(err);
    RfFrame::new(TYPE_ACCOUNT, acct_sub::OPEN_WORLD_FAIL, msg.to_vec())
}

/// `[1, 7]` (`_force_close_command_acwr`, 12B payload -> 16B frame).
pub fn encode_force_close_command(
    id_local: ClId,
    directly: bool,
    kick_type: u8,
    push_ip: [u8; 4],
) -> RfFrame {
    let mut buf = vec![0u8; 12];
    buf[0..6].copy_from_slice(&id_local.to_bytes());
    buf[6] = if directly { 1 } else { 0 };
    buf[7] = kick_type;
    buf[8..12].copy_from_slice(&push_ip);
    RfFrame::new(TYPE_ACCOUNT, acct_sub::FORCE_CLOSE_CMD, buf)
}

/// `[1, 8]` (`_trans_account_inform_acwr`, EXACT 216B payload -> 220B frame).
#[derive(Debug, Clone)]
pub struct TransAccountInform {
    pub gid_global: GlbId,
    pub dw_key: [u32; 4], // MUST be calc_code_key(raw_master_key)
    pub client_ip: [u8; 4],
    pub account_serial: u32,
    pub account_id: String,
    pub jpn_usn: String,
    pub account_old_id: String,
    pub user_dgr: u8,
    pub sub_dgr: u8,
    pub chat_lock: bool,
    pub billing_type: i16, // MUST be >= 1 for normal players
    pub cms: String,
    pub remain_time: i32, // MUST be > 0 if billing_type == 2 or 5
    pub end_date: WinSystemTime,
    pub uilock: u8,
    pub uilock_failcnt: u8,
    pub uilock_pw: String,
    pub account_pw: String,
    pub uilock_hint_index: u8,
    pub uilock_hint_answer: String,
    pub uilock_find_pass_fail_cnt: u8,
    pub move_char_serials: [u32; 3],
    pub tournament_char_serials: [u32; 3],
    pub is_pc_bang: bool,
    pub n_trans: i32,
    pub age_limit: bool,
    pub bill_login: bool,
    pub payment_type: u8,
}

pub fn encode_trans_account_inform(t: &TransAccountInform) -> RfFrame {
    let mut buf = vec![0u8; 216];
    buf[0..8].copy_from_slice(&t.gid_global.to_bytes());
    buf[8..12].copy_from_slice(&t.dw_key[0].to_le_bytes());
    buf[12..16].copy_from_slice(&t.dw_key[1].to_le_bytes());
    buf[16..20].copy_from_slice(&t.dw_key[2].to_le_bytes());
    buf[20..24].copy_from_slice(&t.dw_key[3].to_le_bytes());
    buf[24..28].copy_from_slice(&t.client_ip);
    buf[28..32].copy_from_slice(&t.account_serial.to_le_bytes());
    buf[32..53].copy_from_slice(&write_cstr::<21>(&t.account_id));
    buf[53..64].copy_from_slice(&write_cstr::<11>(&t.jpn_usn));
    buf[64..85].copy_from_slice(&write_cstr::<21>(&t.account_old_id));
    buf[85] = t.user_dgr;
    buf[86] = t.sub_dgr;
    buf[87] = if t.chat_lock { 1 } else { 0 };
    buf[88..90].copy_from_slice(&t.billing_type.to_le_bytes());
    buf[90..97].copy_from_slice(&write_cstr::<7>(&t.cms));
    buf[97..101].copy_from_slice(&t.remain_time.to_le_bytes());
    buf[101..117].copy_from_slice(&t.end_date.to_bytes());
    buf[117] = t.uilock;
    buf[118] = t.uilock_failcnt;
    buf[119..132].copy_from_slice(&write_cstr::<13>(&t.uilock_pw));
    buf[132..165].copy_from_slice(&write_cstr::<33>(&t.account_pw));
    buf[165] = t.uilock_hint_index;
    buf[166..183].copy_from_slice(&write_cstr::<17>(&t.uilock_hint_answer));
    buf[183] = t.uilock_find_pass_fail_cnt;
    for (i, s) in t.move_char_serials.iter().enumerate() {
        buf[184 + i * 4..188 + i * 4].copy_from_slice(&s.to_le_bytes());
    }
    for (i, s) in t.tournament_char_serials.iter().enumerate() {
        buf[196 + i * 4..200 + i * 4].copy_from_slice(&s.to_le_bytes());
    }
    buf[208] = if t.is_pc_bang { 1 } else { 0 };
    buf[209..213].copy_from_slice(&t.n_trans.to_le_bytes());
    buf[213] = if t.age_limit { 1 } else { 0 };
    buf[214] = if t.bill_login { 1 } else { 0 };
    buf[215] = t.payment_type;
    RfFrame::new(TYPE_ACCOUNT, acct_sub::TRANS_ACCOUNT_INFORM, buf)
}

/// `[1, 11]` (`_enter_world_result_acwr`, 7B payload -> 11B frame).
pub fn encode_enter_world_result(id_local: ClId, ret_code: u8) -> RfFrame {
    let mut buf = vec![0u8; 7];
    buf[0..6].copy_from_slice(&id_local.to_bytes());
    buf[6] = ret_code;
    RfFrame::new(TYPE_ACCOUNT, acct_sub::ENTER_WORLD_RES, buf)
}

/// `[1, 16]` / `[1, 18]` (`_uilock_init_result_acwr` / `_uilock_update_result_acwr`, 34B payload).
pub fn encode_uilock_result(
    sub_opcode: u8,
    ret: u8,
    user_index: u16,
    pw: &str,
    hint_index: u8,
    hint_answer: &str,
) -> RfFrame {
    let mut buf = vec![0u8; 34];
    buf[0] = ret;
    buf[1..3].copy_from_slice(&user_index.to_le_bytes());
    buf[3..16].copy_from_slice(&write_cstr::<13>(pw));
    buf[16] = hint_index;
    buf[17..34].copy_from_slice(&write_cstr::<17>(hint_answer));
    RfFrame::new(TYPE_ACCOUNT, sub_opcode, buf)
}

/// `[1, 20]` (`_uilock_user_refresh_info_result_acwr`, 5B payload).
pub fn encode_uilock_refresh_result(account_serial: u32, result: u8) -> RfFrame {
    let mut buf = vec![0u8; 5];
    buf[0..4].copy_from_slice(&account_serial.to_le_bytes());
    buf[4] = result;
    RfFrame::new(TYPE_ACCOUNT, acct_sub::UILOCK_REFRESH_RES, buf)
}

/// `[1, 32]` (`_cashdb_setting_result_acwr`, 148B payload -> 152B frame).
pub fn encode_cashdb_setting_result(
    ip: &str,
    dsn: &str,
    db_name: &str,
    account: &str,
    password: &str,
    port: u32,
) -> RfFrame {
    let mut buf = vec![0u8; 148];
    buf[0..16].copy_from_slice(&write_cstr::<16>(ip));
    buf[16..48].copy_from_slice(&write_cstr::<32>(dsn));
    buf[48..80].copy_from_slice(&write_cstr::<32>(db_name));
    buf[80..112].copy_from_slice(&write_cstr::<32>(account));
    buf[112..144].copy_from_slice(&write_cstr::<32>(password));
    buf[144..148].copy_from_slice(&port.to_le_bytes());
    RfFrame::new(TYPE_ACCOUNT, acct_sub::CASHDB_SETTING_RES, buf)
}

/// `[50, 1]` (`_world_service_inform_acwr`, 1B payload -> 5B frame).
pub fn encode_world_service_inform(service: bool) -> RfFrame {
    RfFrame::new(
        TYPE_CONTROL,
        ctrl_sub::WORLD_SERVICE_INFORM,
        vec![if service { 1 } else { 0 }],
    )
}

/// `[50, 3]` (`_world_exit_inform_acwr`, 1B payload -> 5B frame).
pub fn encode_world_exit_inform() -> RfFrame {
    RfFrame::new(TYPE_CONTROL, ctrl_sub::WORLD_EXIT_INFORM, vec![0])
}

/// `[50, 5]` (`_world_msg_inform_acwr`, 1283B payload -> 1287B frame).
pub fn encode_world_msg_inform(msg: &str) -> RfFrame {
    let mut buf = vec![0u8; 1283];
    let bytes = msg.as_bytes();
    let take = bytes.len().min(0x4FF); // < 0x500 checked by ZoneServer WorldLine.cpp:520
    buf[0..2].copy_from_slice(&(take as u16).to_le_bytes());
    buf[2..2 + take].copy_from_slice(&bytes[..take]);
    RfFrame::new(TYPE_CONTROL, ctrl_sub::WORLD_MSG_INFORM, buf)
}

/// `[50, 7]` (`_chat_lock_command_acwr`, 8B payload -> 12B frame).
pub fn encode_chat_lock_command(id_local: ClId, block_time_h: u16) -> RfFrame {
    let mut buf = vec![0u8; 8];
    buf[0..6].copy_from_slice(&id_local.to_bytes());
    buf[6..8].copy_from_slice(&block_time_h.to_le_bytes());
    RfFrame::new(TYPE_CONTROL, ctrl_sub::CHAT_LOCK_CMD, buf)
}

/// `[50, 111]` (`_user_block_result_acwr`, 21B payload -> 25B frame).
pub fn encode_user_block_result(
    result: u8,
    id_target: ClId,
    id_gm: ClId,
    account_serial: u32,
    b_login: i32,
) -> RfFrame {
    let mut buf = vec![0u8; 21];
    buf[0] = result;
    buf[1..7].copy_from_slice(&id_target.to_bytes());
    buf[7..13].copy_from_slice(&id_gm.to_bytes());
    buf[13..17].copy_from_slice(&account_serial.to_le_bytes());
    buf[17..21].copy_from_slice(&b_login.to_le_bytes());
    RfFrame::new(TYPE_CONTROL, ctrl_sub::USER_BLOCK_RES, buf)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn trans_account_inform_is_exact_216_bytes_with_verified_offsets() {
        let frame = encode_trans_account_inform(&TransAccountInform {
            gid_global: GlbId {
                index: 10,
                serial: 99,
            },
            dw_key: [1, 2, 3, 4],
            client_ip: [127, 0, 0, 1],
            account_serial: 77,
            account_id: "player1".into(),
            jpn_usn: String::new(),
            account_old_id: String::new(),
            user_dgr: 0,
            sub_dgr: 0,
            chat_lock: false,
            billing_type: 1,
            cms: String::new(),
            remain_time: 255,
            end_date: WinSystemTime::default(),
            uilock: 0,
            uilock_failcnt: 0,
            uilock_pw: String::new(),
            account_pw: "pw".into(),
            uilock_hint_index: 0,
            uilock_hint_answer: String::new(),
            uilock_find_pass_fail_cnt: 0,
            move_char_serials: [0; 3],
            tournament_char_serials: [0; 3],
            is_pc_bang: false,
            n_trans: 0,
            age_limit: true,
            bill_login: true,
            payment_type: 1,
        });
        assert_eq!(frame.payload.len(), 216);
        assert_eq!(frame.wire_len(), 220);
        assert_eq!(&frame.payload[32..39], b"player1");
        assert_eq!(i16::from_le_bytes([frame.payload[88], frame.payload[89]]), 1);
        assert_eq!(
            i32::from_le_bytes(frame.payload[97..101].try_into().unwrap()),
            255
        );
        assert_eq!(frame.payload[213], 1);
        assert_eq!(frame.payload[214], 1);
        assert_eq!(frame.payload[215], 1);
    }

    #[test]
    fn empty_struct_5_byte_frames_from_zoneserver_decode_cleanly() {
        let ping = RfFrame::new(TYPE_PING, 1, vec![0]);
        assert_eq!(decode_zone_inbound(&ping).unwrap(), ZoneInbound::Ping);

        let stop = RfFrame::new(TYPE_ACCOUNT, acct_sub::STOP_WORLD_REQ, vec![0]);
        assert_eq!(
            decode_zone_inbound(&stop).unwrap(),
            ZoneInbound::StopWorldRequest
        );
    }

    #[test]
    fn open_world_and_force_close_wire_sizes_match_zoneserver() {
        let ok = encode_open_world_success(0, "RF_World", "127.0.0.1", 0);
        assert_eq!(ok.wire_len(), 55);
        assert_eq!(ok.payload[50], 0);

        let fc = encode_force_close_command(ClId { index: 3, serial: 55 }, false, 1, [10, 0, 0, 2]);
        assert_eq!(fc.wire_len(), 16);
        assert_eq!(fc.type0, 1);
        assert_eq!(fc.type1, 7);
    }
}
