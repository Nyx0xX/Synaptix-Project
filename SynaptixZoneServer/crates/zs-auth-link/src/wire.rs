//! Complete `:29000` `wrac` (Zone→Auth) & `acwr` (Auth→Zone) binary packet codecs (`[1, x]`, `[20, 1]`, `[50, x]`).

#![allow(non_snake_case, non_camel_case_types)]

use bytes::{BufMut, BytesMut};
use zs_protocol::frame::RfFrame;
use zs_protocol::{
    check_min_len, read_fixed_cstr, write_fixed_cstr, ProtocolError, _CLID, _GLBID, _SYSTEMTIME,
};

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
    pub const UILOCK_INIT_REQ: u8 = 15;
    pub const UILOCK_INIT_RES: u8 = 16;
    pub const UILOCK_UPDATE_REQ: u8 = 17;
    pub const UILOCK_UPDATE_RES: u8 = 18;
    pub const UILOCK_REFRESH_REQ: u8 = 19;
    pub const UILOCK_REFRESH_RES: u8 = 20;
    pub const OPEN_WORLD_FAIL: u8 = 22;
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

// ============================================================================
// Zone -> Auth (`*_wrac`) Outbound Structs
// ============================================================================

/// Native: `struct _open_world_request_wrac` (`[1, 1]` Zone→Auth, `70B` payload / `74B` frame) @ `.h:88376-88382`
/// Sent by `CMainThread::AccountServerLogin` @ `0x14018CC50` (`.c:214773-214805`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _open_world_request_wrac {
    pub szWorldName: String,
    pub byRunMode: u8,
    pub dwWorldServerIP: [u8; 4],
    pub byHash: [u8; 32],
}

impl _open_world_request_wrac {
    pub const PAYLOAD_LEN: usize = 70;

    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_slice(&write_fixed_cstr::<33>(&self.szWorldName));
        buf.put_u8(self.byRunMode);
        buf.put_slice(&self.dwWorldServerIP);
        buf.put_slice(&self.byHash);
        RfFrame::new(TYPE_ACCOUNT, acct_sub::OPEN_WORLD_REQ, buf.freeze())
    }
}

/// Native: `struct _start_world_request_wrac` (`[1, 3]` Zone→Auth, `6B` payload / `10B` frame) @ `.h:88292-88296`
/// Sent by `CMainThread::SerivceSelfStart` @ `0x14018CDB0` (`.c:214806-214838`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _start_world_request_wrac {
    pub dwGateIP: [u8; 4],
    pub wGatePort: u16,
}

impl _start_world_request_wrac {
    pub const PAYLOAD_LEN: usize = 6;

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_slice(&self.dwGateIP);
        buf.put_u16_le(self.wGatePort);
        RfFrame::new(TYPE_ACCOUNT, acct_sub::START_WORLD_REQ, buf.freeze())
    }
}

/// Native: `struct _stop_world_request_wrac` (`[1, 4]` Zone→Auth, `1B` C++ empty-struct payload / `5B` frame) @ `.h:88491-88495`
/// Sent by `CMainThread::SerivceSelfStop` @ `0x14018CF10` (`.c:214839-214864`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _stop_world_request_wrac;

impl _stop_world_request_wrac {
    pub fn encode(self) -> RfFrame {
        RfFrame::new(TYPE_ACCOUNT, acct_sub::STOP_WORLD_REQ, vec![0u8])
    }
}

/// Native: `struct _logout_account_request_wrac` (`[1, 5]` Zone→Auth, `8B` payload / `12B` frame) @ `.h:88305-88310`
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _logout_account_request_wrac {
    pub gidGlobal: _GLBID,
}

impl _logout_account_request_wrac {
    pub fn encode(self) -> RfFrame {
        RfFrame::new(
            TYPE_ACCOUNT,
            acct_sub::LOGOUT_REQ,
            self.gidGlobal.to_bytes().to_vec(),
        )
    }
}

/// Native: `struct _trans_account_report_wrac` (`[1, 9]` Zone→Auth, `9B` payload / `13B` frame) @ `.h:88275-88279`
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _trans_account_report_wrac {
    pub gidGlobal: _GLBID,
    pub byRetCode: u8,
}

impl _trans_account_report_wrac {
    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(9);
        buf.put_slice(&self.gidGlobal.to_bytes());
        buf.put_u8(self.byRetCode);
        RfFrame::new(TYPE_ACCOUNT, acct_sub::TRANS_ACCOUNT_REPORT, buf.freeze())
    }
}

/// Native: `struct _enter_world_request_wrac` (`[1, 10]` Zone→Auth, `18B` payload / `22B` frame) @ `.h:88579-88584`
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _enter_world_request_wrac {
    pub gidGlobal: _GLBID,
    pub idLocal: _CLID,
    pub ulConnectIP: [u8; 4],
}

impl _enter_world_request_wrac {
    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(18);
        buf.put_slice(&self.gidGlobal.to_bytes());
        buf.put_slice(&self.idLocal.to_bytes());
        buf.put_slice(&self.ulConnectIP);
        RfFrame::new(TYPE_ACCOUNT, acct_sub::ENTER_WORLD_REQ, buf.freeze())
    }
}

/// Native: `struct _select_avator_report_wrac` (`[1, 12]` Zone→Auth, `30B` payload / `34B` frame) @ `.h:88358-88364`
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _select_avator_report_wrac {
    pub gidGlobal: _GLBID,
    pub wszCharName: String,
    pub dwAvatorSerial: u32,
    pub byLevel: u8,
}

impl _select_avator_report_wrac {
    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(30);
        buf.put_slice(&self.gidGlobal.to_bytes());
        buf.put_slice(&write_fixed_cstr::<17>(&self.wszCharName));
        buf.put_u32_le(self.dwAvatorSerial);
        buf.put_u8(self.byLevel);
        RfFrame::new(TYPE_ACCOUNT, acct_sub::SELECT_AVATOR_REPORT, buf.freeze())
    }
}

/// Native: `struct _enter_lobby_report_wrac` (`[1, 13]` Zone→Auth, `8B` payload / `12B` frame) @ `.h:88512-88517`
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _enter_lobby_report_wrac {
    pub gidGlobal: _GLBID,
}

impl _enter_lobby_report_wrac {
    pub fn encode(self) -> RfFrame {
        RfFrame::new(
            TYPE_ACCOUNT,
            acct_sub::ENTER_LOBBY_REPORT,
            self.gidGlobal.to_bytes().to_vec(),
        )
    }
}

/// Native: `struct _world_account_ping_wrac` (`[20, 1]` Zone→Auth, `1B` C++ empty-struct payload / `5B` frame) @ `.h:88518-88522`
/// Sent by `CMainThread::PingToAccount` @ `0x14018CFE0` (`.c:214871-214895`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _world_account_ping_wrac;

impl _world_account_ping_wrac {
    pub fn encode(self) -> RfFrame {
        RfFrame::new(TYPE_PING, 1, vec![0u8])
    }
}

/// Native: `struct _user_num_report_wrac` (`[50, 100]` Zone→Auth, `37B` payload / `41B` frame) @ `.h:88553-88559`
/// Sent by `CMainThread::CheckConnNumLog` @ `0x14018B2C0` (`.c:214189-214401`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _user_num_report_wrac {
    pub dwAveragePerHour: u32,
    pub dwMaxPerHour: u32,
    pub dwPlayerPerRace: [u32; 3], // [Bellato, Cora, Accretia]
    pub szLogDate: String,
}

impl _user_num_report_wrac {
    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(37);
        buf.put_u32_le(self.dwAveragePerHour);
        buf.put_u32_le(self.dwMaxPerHour);
        for r in self.dwPlayerPerRace {
            buf.put_u32_le(r);
        }
        buf.put_slice(&write_fixed_cstr::<17>(&self.szLogDate));
        RfFrame::new(TYPE_CONTROL, ctrl_sub::USER_NUM_REPORT, buf.freeze())
    }
}

/// `[50, 2]` World service state change report (`2B` payload: `before`, `after`).
pub fn encode_world_service_report_wrac(before: bool, after: bool) -> RfFrame {
    RfFrame::new(
        TYPE_CONTROL,
        ctrl_sub::WORLD_SERVICE_REPORT,
        vec![u8::from(before), u8::from(after)],
    )
}

/// `[1, 15]` / `[1, 17]` UILock init/update request (`37B` payload).
pub fn encode_uilock_write_request_wrac(
    sub_opcode: u8,
    user_index: u16,
    account_serial: u32,
    uilock_pw: &str,
    hint_index: u8,
    hint_answer: &str,
) -> RfFrame {
    let mut buf = BytesMut::with_capacity(37);
    buf.put_u16_le(user_index);
    buf.put_u32_le(account_serial);
    buf.put_slice(&write_fixed_cstr::<13>(uilock_pw));
    buf.put_u8(hint_index);
    buf.put_slice(&write_fixed_cstr::<17>(hint_answer));
    RfFrame::new(TYPE_ACCOUNT, sub_opcode, buf.freeze())
}

/// `[1, 19]` UILock failure counter refresh (`14B` payload).
pub fn encode_uilock_refresh_request_wrac(
    account_serial: u32,
    fail_cnt: u8,
    find_pass_fail_cnt: u8,
    gid_global: _GLBID,
) -> RfFrame {
    let mut buf = BytesMut::with_capacity(14);
    buf.put_u32_le(account_serial);
    buf.put_u8(fail_cnt);
    buf.put_u8(find_pass_fail_cnt);
    buf.put_slice(&gid_global.to_bytes());
    RfFrame::new(TYPE_ACCOUNT, acct_sub::UILOCK_REFRESH_REQ, buf.freeze())
}

/// What `_user_block_request_wrac::byBlockType` asks for.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum BlockType {
    Login = 0,
    Chat = 1,
}

/// `[50, 110]` `_user_block_request_wrac` (87B, `.h:88425`): blocks an account for a number of
/// hours, 999 for ever.
pub fn encode_user_block_request_wrac(
    block: BlockType,
    hours: i32,
    target: _GLBID,
    gm: _CLID,
    (reason, writer): (&str, &str),
    account_serial: u32,
) -> RfFrame {
    let mut buf = BytesMut::with_capacity(87);
    buf.put_u8(block as u8);
    buf.put_i32_le(hours);
    buf.put_slice(&target.to_bytes());
    buf.put_slice(&gm.to_bytes());
    buf.put_slice(&write_fixed_cstr::<32>(reason));
    buf.put_slice(&write_fixed_cstr::<32>(writer));
    buf.put_u32_le(account_serial);
    RfFrame::new(TYPE_CONTROL, ctrl_sub::USER_BLOCK_REQ, buf.freeze())
}

// ============================================================================
// Auth -> Zone (`*_acwr`) Inbound Structs & Decoder
// ============================================================================

/// Native: `struct _open_world_success_acwr` (`[1, 2]` Auth→Zone, `51B` payload / `55B` frame) @ `.h:88523-88531`
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _open_world_success_acwr {
    pub byWorldCode: u8,
    pub szDBName: String,
    pub szDBIP: String,
    pub m_byWorldType: u8,
}

/// Native: `struct _open_world_failure_acwr` (`[1, 22]` Auth→Zone, `64B` payload / `68B` frame) @ `.h:88506-88511`
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _open_world_failure_acwr {
    pub szErrCode: String,
}

/// Native: `struct _force_close_command_acwr` (`[1, 7]` Auth→Zone, `12B` payload / `16B` frame) @ `.h:88384-88392`
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _force_close_command_acwr {
    pub idLocal: _CLID,
    pub bDirectly: bool,
    pub byKickType: u8,
    pub dwPushIP: [u8; 4],
}

/// Native: `struct _trans_account_inform_acwr` (`[1, 8]` Auth→Zone, `216B` payload / `220B` frame) @ `.h:88458-88490`
/// Handled by `CNetworkEX::TransAccountInform` @ `0x140158CF0` -> `CMainThread::pc_TransIPKeyInform` @ `0x14018A1F0`.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _trans_account_inform_acwr {
    pub gidGlobal: _GLBID,
    pub dwKey: [u32; 4],
    pub dwClientIP: [u8; 4],
    pub dwAccountSerial: u32,
    pub szAccountID: String,
    pub szJpnUSN: String,
    pub szAccountOldID: String,
    pub byUserDgr: u8,
    pub bySubDgr: u8,
    pub bChatLock: bool,
    pub iType: i16,
    pub szCMS: String,
    pub lRemainTime: i32,
    pub stEndDate: _SYSTEMTIME,
    pub byUILock: u8,
    pub byUILock_failcnt: u8,
    pub szUILock_pw: String,
    pub szAccount_pw: String,
    pub byUILock_HintIndex: u8,
    pub uszUILock_HintAnswer: String,
    pub byUILockFindPassFailCount: u8,
    pub dwRequestMoveCharacterSerialList: [u32; 3],
    pub dwTournamentCharacterSerialList: [u32; 3],
    pub bIsPcBang: bool,
    pub nTrans: i32,
    pub bAgeLimit: bool,
    pub bBillLogin: bool,
    pub byPaymentType: u8,
}

/// Native: `struct _enter_world_result_acwr` (`[1, 11]` Auth→Zone, `7B` payload / `11B` frame) @ `.h:88299-88303`
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _enter_world_result_acwr {
    pub idLocal: _CLID,
    pub byRetCode: u8,
}

/// Decoded inbound message received by `ZoneServer` from `SynaptixAuthServer` on `:29000`.
/// Native: `CNetworkEX::AccountLineAnalysis` @ `0x14016EB50` (RVA `0x16EB50`, `.c:202270-202371`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub enum AuthToZoneMsg {
    OpenWorldSuccess(_open_world_success_acwr),
    OpenWorldFailure(_open_world_failure_acwr),
    ForceCloseCommand(_force_close_command_acwr),
    TransAccountInform(Box<_trans_account_inform_acwr>),
    EnterWorldResult(_enter_world_result_acwr),
    UILockInitResult {
        ret: u8,
        user_index: u16,
        uilock_pw: String,
        hint_index: u8,
        hint_answer: String,
    },
    UILockUpdateResult {
        ret: u8,
        user_index: u16,
        uilock_pw: String,
        hint_index: u8,
        hint_answer: String,
    },
    UILockRefreshResult {
        account_serial: u32,
        result: u8,
    },
    CashDbSettingResult {
        ip: String,
        dsn: String,
        db_name: String,
        port: u32,
    },
    WorldServiceInform {
        service: bool,
    },
    WorldExitInform,
    WorldMsgInform {
        message: String,
    },
    ChatLockCommand {
        id_local: _CLID,
        block_time_hours: u16,
    },
    UserBlockResult {
        result: u8,
        id_target: _CLID,
        id_gm: _CLID,
        account_serial: u32,
        b_login: i32,
    },
    Unknown {
        type0: u8,
        type1: u8,
    },
}

/// Decodes a `:29000` `RfFrame` sent by `SynaptixAuthServer` into a typed [`AuthToZoneMsg`].
/// Native: `CNetworkEX::AccountLineAnalysis` @ `0x14016EB50` (`.c:202270-202371`).
pub fn decode_auth_to_zone(frame: &RfFrame) -> Result<AuthToZoneMsg, ProtocolError> {
    let p = &frame.payload;
    match (frame.type0, frame.type1) {
        (TYPE_ACCOUNT, acct_sub::OPEN_WORLD_OK) => {
            check_min_len(TYPE_ACCOUNT, acct_sub::OPEN_WORLD_OK, p, 51)?;
            Ok(AuthToZoneMsg::OpenWorldSuccess(_open_world_success_acwr {
                byWorldCode: p[0],
                szDBName: read_fixed_cstr(&p[1..33]),
                szDBIP: read_fixed_cstr(&p[33..50]),
                m_byWorldType: p[50],
            }))
        }
        (TYPE_ACCOUNT, acct_sub::OPEN_WORLD_FAIL) => {
            check_min_len(TYPE_ACCOUNT, acct_sub::OPEN_WORLD_FAIL, p, 64)?;
            Ok(AuthToZoneMsg::OpenWorldFailure(_open_world_failure_acwr {
                szErrCode: read_fixed_cstr(&p[0..64]),
            }))
        }
        (TYPE_ACCOUNT, acct_sub::FORCE_CLOSE_CMD) => {
            check_min_len(TYPE_ACCOUNT, acct_sub::FORCE_CLOSE_CMD, p, 12)?;
            Ok(AuthToZoneMsg::ForceCloseCommand(_force_close_command_acwr {
                idLocal: _CLID::from_bytes(&p[0..6]),
                bDirectly: p[6] != 0,
                byKickType: p[7],
                dwPushIP: [p[8], p[9], p[10], p[11]],
            }))
        }
        (TYPE_ACCOUNT, acct_sub::TRANS_ACCOUNT_INFORM) => {
            check_min_len(TYPE_ACCOUNT, acct_sub::TRANS_ACCOUNT_INFORM, p, 216)?;
            let move_list = [
                u32::from_le_bytes([p[184], p[185], p[186], p[187]]),
                u32::from_le_bytes([p[188], p[189], p[190], p[191]]),
                u32::from_le_bytes([p[192], p[193], p[194], p[195]]),
            ];
            let tourn_list = [
                u32::from_le_bytes([p[196], p[197], p[198], p[199]]),
                u32::from_le_bytes([p[200], p[201], p[202], p[203]]),
                u32::from_le_bytes([p[204], p[205], p[206], p[207]]),
            ];
            Ok(AuthToZoneMsg::TransAccountInform(Box::new(
                _trans_account_inform_acwr {
                    gidGlobal: _GLBID::from_bytes(&p[0..8]),
                    dwKey: [
                        u32::from_le_bytes([p[8], p[9], p[10], p[11]]),
                        u32::from_le_bytes([p[12], p[13], p[14], p[15]]),
                        u32::from_le_bytes([p[16], p[17], p[18], p[19]]),
                        u32::from_le_bytes([p[20], p[21], p[22], p[23]]),
                    ],
                    dwClientIP: [p[24], p[25], p[26], p[27]],
                    dwAccountSerial: u32::from_le_bytes([p[28], p[29], p[30], p[31]]),
                    szAccountID: read_fixed_cstr(&p[32..53]),
                    szJpnUSN: read_fixed_cstr(&p[53..64]),
                    szAccountOldID: read_fixed_cstr(&p[64..85]),
                    byUserDgr: p[85],
                    bySubDgr: p[86],
                    bChatLock: p[87] != 0,
                    iType: i16::from_le_bytes([p[88], p[89]]),
                    szCMS: read_fixed_cstr(&p[90..97]),
                    lRemainTime: i32::from_le_bytes([p[97], p[98], p[99], p[100]]),
                    stEndDate: _SYSTEMTIME::from_bytes(&p[101..117]),
                    byUILock: p[117],
                    byUILock_failcnt: p[118],
                    szUILock_pw: read_fixed_cstr(&p[119..132]),
                    szAccount_pw: read_fixed_cstr(&p[132..165]),
                    byUILock_HintIndex: p[165],
                    uszUILock_HintAnswer: read_fixed_cstr(&p[166..183]),
                    byUILockFindPassFailCount: p[183],
                    dwRequestMoveCharacterSerialList: move_list,
                    dwTournamentCharacterSerialList: tourn_list,
                    bIsPcBang: p[208] != 0,
                    nTrans: i32::from_le_bytes([p[209], p[210], p[211], p[212]]),
                    bAgeLimit: p[213] != 0,
                    bBillLogin: p[214] != 0,
                    byPaymentType: p[215],
                },
            )))
        }
        (TYPE_ACCOUNT, acct_sub::ENTER_WORLD_RES) => {
            check_min_len(TYPE_ACCOUNT, acct_sub::ENTER_WORLD_RES, p, 7)?;
            Ok(AuthToZoneMsg::EnterWorldResult(_enter_world_result_acwr {
                idLocal: _CLID::from_bytes(&p[0..6]),
                byRetCode: p[6],
            }))
        }
        (TYPE_ACCOUNT, acct_sub::UILOCK_INIT_RES) => {
            check_min_len(TYPE_ACCOUNT, acct_sub::UILOCK_INIT_RES, p, 34)?;
            Ok(AuthToZoneMsg::UILockInitResult {
                ret: p[0],
                user_index: u16::from_le_bytes([p[1], p[2]]),
                uilock_pw: read_fixed_cstr(&p[3..16]),
                hint_index: p[16],
                hint_answer: read_fixed_cstr(&p[17..34]),
            })
        }
        (TYPE_ACCOUNT, acct_sub::UILOCK_UPDATE_RES) => {
            check_min_len(TYPE_ACCOUNT, acct_sub::UILOCK_UPDATE_RES, p, 34)?;
            Ok(AuthToZoneMsg::UILockUpdateResult {
                ret: p[0],
                user_index: u16::from_le_bytes([p[1], p[2]]),
                uilock_pw: read_fixed_cstr(&p[3..16]),
                hint_index: p[16],
                hint_answer: read_fixed_cstr(&p[17..34]),
            })
        }
        (TYPE_ACCOUNT, acct_sub::UILOCK_REFRESH_RES) => {
            check_min_len(TYPE_ACCOUNT, acct_sub::UILOCK_REFRESH_RES, p, 5)?;
            Ok(AuthToZoneMsg::UILockRefreshResult {
                account_serial: u32::from_le_bytes([p[0], p[1], p[2], p[3]]),
                result: p[4],
            })
        }
        (TYPE_ACCOUNT, acct_sub::CASHDB_SETTING_RES) => {
            check_min_len(TYPE_ACCOUNT, acct_sub::CASHDB_SETTING_RES, p, 148)?;
            // Note: password bytes [112..144] are intentionally not retained in memory;
            // unified PostgreSQL 17 `account_billing` replaces legacy MSSQL CashDB DSNs.
            Ok(AuthToZoneMsg::CashDbSettingResult {
                ip: read_fixed_cstr(&p[0..16]),
                dsn: read_fixed_cstr(&p[16..48]),
                db_name: read_fixed_cstr(&p[48..80]),
                port: u32::from_le_bytes([p[144], p[145], p[146], p[147]]),
            })
        }
        (TYPE_CONTROL, ctrl_sub::WORLD_SERVICE_INFORM) => {
            check_min_len(TYPE_CONTROL, ctrl_sub::WORLD_SERVICE_INFORM, p, 1)?;
            Ok(AuthToZoneMsg::WorldServiceInform {
                service: p[0] != 0,
            })
        }
        (TYPE_CONTROL, ctrl_sub::WORLD_EXIT_INFORM) => Ok(AuthToZoneMsg::WorldExitInform),
        (TYPE_CONTROL, ctrl_sub::WORLD_MSG_INFORM) => {
            check_min_len(TYPE_CONTROL, ctrl_sub::WORLD_MSG_INFORM, p, 2)?;
            let len = usize::from(u16::from_le_bytes([p[0], p[1]])).min(0x4FF);
            let end = (2 + len).min(p.len());
            Ok(AuthToZoneMsg::WorldMsgInform {
                message: read_fixed_cstr(&p[2..end]),
            })
        }
        (TYPE_CONTROL, ctrl_sub::CHAT_LOCK_CMD) => {
            check_min_len(TYPE_CONTROL, ctrl_sub::CHAT_LOCK_CMD, p, 8)?;
            Ok(AuthToZoneMsg::ChatLockCommand {
                id_local: _CLID::from_bytes(&p[0..6]),
                block_time_hours: u16::from_le_bytes([p[6], p[7]]),
            })
        }
        (TYPE_CONTROL, ctrl_sub::USER_BLOCK_RES) => {
            check_min_len(TYPE_CONTROL, ctrl_sub::USER_BLOCK_RES, p, 21)?;
            Ok(AuthToZoneMsg::UserBlockResult {
                result: p[0],
                id_target: _CLID::from_bytes(&p[1..7]),
                id_gm: _CLID::from_bytes(&p[7..13]),
                account_serial: u32::from_le_bytes([p[13], p[14], p[15], p[16]]),
                b_login: i32::from_le_bytes([p[17], p[18], p[19], p[20]]),
            })
        }
        (type0, type1) => Ok(AuthToZoneMsg::Unknown { type0, type1 }),
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use zs_crypto::g_cbHashVerify;

    #[test]
    fn open_world_and_start_world_match_authserver_zone_wire_lengths() {
        let open = _open_world_request_wrac {
            szWorldName: "Novus".to_string(),
            byRunMode: 1,
            dwWorldServerIP: [127, 0, 0, 1],
            byHash: g_cbHashVerify,
        };
        let f_open = open.encode();
        assert_eq!(f_open.type0, 1);
        assert_eq!(f_open.type1, 1);
        assert_eq!(f_open.payload.len(), 70);
        assert_eq!(f_open.inner_wire_len(), 74);
        assert_eq!(&f_open.payload[38..70], &g_cbHashVerify);

        let start = _start_world_request_wrac {
            dwGateIP: [127, 0, 0, 1],
            wGatePort: 27780,
        };
        let f_start = start.encode();
        assert_eq!(f_start.payload.len(), 6);
        assert_eq!(f_start.inner_wire_len(), 10);

        let ping = _world_account_ping_wrac.encode();
        assert_eq!(ping.inner_wire_len(), 5);
    }

    #[test]
    fn trans_account_inform_216_bytes_decodes_exact_authserver_layout() {
        let mut buf = vec![0u8; 216];
        buf[0..8].copy_from_slice(&(_GLBID { dwIndex: 10, dwSerial: 99 }).to_bytes());
        buf[24..28].copy_from_slice(&[127, 0, 0, 1]);
        buf[28..32].copy_from_slice(&77u32.to_le_bytes());
        buf[32..39].copy_from_slice(b"player1");
        buf[88..90].copy_from_slice(&1i16.to_le_bytes());
        buf[97..101].copy_from_slice(&255i32.to_le_bytes());
        buf[213] = 1;
        buf[214] = 1;
        buf[215] = 1;

        let frame = RfFrame::new(TYPE_ACCOUNT, acct_sub::TRANS_ACCOUNT_INFORM, buf);
        let msg = decode_auth_to_zone(&frame).unwrap();
        match msg {
            AuthToZoneMsg::TransAccountInform(t) => {
                assert_eq!(t.gidGlobal.dwIndex, 10);
                assert_eq!(t.gidGlobal.dwSerial, 99);
                assert_eq!(t.dwAccountSerial, 77);
                assert_eq!(t.szAccountID, "player1");
                assert_eq!(t.iType, 1);
                assert_eq!(t.lRemainTime, 255);
                assert!(t.bAgeLimit);
                assert!(t.bBillLogin);
                assert_eq!(t.byPaymentType, 1);
            }
            other => panic!("unexpected variant: {other:?}"),
        }
    }
}
