//! Public Login Port (`10001`) wire packets: `type0 = 21 (0x15)`.
//!
//! Verified against `Synaptix Launcher` (`crates/synaptix-core/src/network/*.rs`),
//! `Client/03. Rebuild/src/net/LoginClient.cpp`, and `Synaptix-LoginServerSD`.

use crate::frame::RfFrame;
use crate::{write_cstr, ProtoError};

pub const TYPE_LOGIN: u8 = 21; // 0x15

pub mod sub {
    pub const JOIN_REQ: u8 = 1;
    pub const JOIN_RES: u8 = 2;
    pub const LOGIN_REQ: u8 = 3;
    pub const LOGIN_RES: u8 = 4;
    pub const WORLD_LIST_REQ: u8 = 5;
    pub const WORLD_LIST_RES: u8 = 6;
    pub const SELECT_WORLD_REQ: u8 = 7;
    pub const SELECT_WORLD_RES: u8 = 8;
    pub const PUSH_CLOSE_REQ: u8 = 9;
    pub const PUSH_CLOSE_RES: u8 = 10;
    pub const SERVER_NOTIFY: u8 = 11;
    pub const CRYPT_KEY_REQ: u8 = 12;
    pub const CRYPT_KEY_RES: u8 = 13;
    pub const MANAGE_AUTH_INFO: u8 = 19;
    pub const MANAGE_AUTH_REQ: u8 = 20;
    pub const MANAGE_AUTH_RES: u8 = 21;
}

/// Verified `RET_CODE` values for `[21, 4]` `LoginAccountResult`.
///
/// CRITICAL: NEVER emit `6` on error! Both `Synaptix Launcher` (`responses.rs:52`)
/// and `Client/03. Rebuild` (`LoginClient.cpp:151`) treat `0 | 6` as SUCCESS.
pub mod login_ret {
    pub const SUCCESS: u8 = 0;
    pub const UNREGISTERED: u8 = 1;
    pub const WRONG_ACCOUNT_FORMAT: u8 = 2;
    pub const WRONG_PASSWORD: u8 = 3;
    pub const BLOCKED_OR_DENIED: u8 = 4;
    pub const ALREADY_LOGGED_IN: u8 = 5;
    pub const DATABASE_ERROR: u8 = 10;
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum LoginInbound {
    CryptKeyRequest,
    JoinAccountRequest {
        enc_id: [u8; 13],
        enc_pw: [u8; 13],
    },
    LoginAccountRequest {
        enc_id: [u8; 13],
        enc_pw: [u8; 13],
        server_type: u8,
    },
    WorldListRequest {
        client_version: u32,
    },
    SelectWorldRequest {
        world_index: u16,
    },
    PushCloseRequest {
        enc_id: [u8; 13],
        enc_pw: [u8; 13],
        account_serial: u32,
    },
    ManageAuthRequest {
        digest: [u8; 32],
    },
    Unknown {
        sub: u8,
    },
}

pub fn decode_login_inbound(frame: &RfFrame) -> Result<LoginInbound, ProtoError> {
    if frame.type0 != TYPE_LOGIN {
        return Ok(LoginInbound::Unknown { sub: frame.type1 });
    }
    let p = &frame.payload;
    match frame.type1 {
        sub::CRYPT_KEY_REQ => Ok(LoginInbound::CryptKeyRequest),
        sub::JOIN_REQ => {
            if p.len() < 26 {
                return Err(ProtoError::TruncatedPayload {
                    type0: TYPE_LOGIN,
                    type1: sub::JOIN_REQ,
                    expected: 26,
                    actual: p.len(),
                });
            }
            Ok(LoginInbound::JoinAccountRequest {
                enc_id: p[0..13].try_into().unwrap(),
                enc_pw: p[13..26].try_into().unwrap(),
            })
        }
        sub::LOGIN_REQ => {
            if p.len() == 53 {
                // Synaptix Launcher v4.15 & Client/03. Rebuild 57-byte frame:
                // payload[26..39] is plaintext user, NOT server_type!
                Ok(LoginInbound::LoginAccountRequest {
                    enc_id: p[0..13].try_into().unwrap(),
                    enc_pw: p[13..26].try_into().unwrap(),
                    server_type: 0,
                })
            } else if p.len() == 27 {
                // Legacy native RF client 31-byte frame:
                Ok(LoginInbound::LoginAccountRequest {
                    enc_id: p[0..13].try_into().unwrap(),
                    enc_pw: p[13..26].try_into().unwrap(),
                    server_type: p[26],
                })
            } else {
                Err(ProtoError::UnsupportedLoginPayload(p.len()))
            }
        }
        sub::WORLD_LIST_REQ => {
            let ver = if p.len() >= 4 {
                u32::from_le_bytes(p[0..4].try_into().unwrap())
            } else {
                0
            };
            Ok(LoginInbound::WorldListRequest {
                client_version: ver,
            })
        }
        sub::SELECT_WORLD_REQ => {
            if p.len() < 2 {
                return Err(ProtoError::TruncatedPayload {
                    type0: TYPE_LOGIN,
                    type1: sub::SELECT_WORLD_REQ,
                    expected: 2,
                    actual: p.len(),
                });
            }
            Ok(LoginInbound::SelectWorldRequest {
                world_index: u16::from_le_bytes([p[0], p[1]]),
            })
        }
        sub::PUSH_CLOSE_REQ => {
            if p.len() < 30 {
                return Err(ProtoError::TruncatedPayload {
                    type0: TYPE_LOGIN,
                    type1: sub::PUSH_CLOSE_REQ,
                    expected: 30,
                    actual: p.len(),
                });
            }
            Ok(LoginInbound::PushCloseRequest {
                enc_id: p[0..13].try_into().unwrap(),
                enc_pw: p[13..26].try_into().unwrap(),
                account_serial: u32::from_le_bytes(p[26..30].try_into().unwrap()),
            })
        }
        sub::MANAGE_AUTH_REQ => {
            if p.len() < 32 {
                return Err(ProtoError::TruncatedPayload {
                    type0: TYPE_LOGIN,
                    type1: sub::MANAGE_AUTH_REQ,
                    expected: 32,
                    actual: p.len(),
                });
            }
            Ok(LoginInbound::ManageAuthRequest {
                digest: p[0..32].try_into().unwrap(),
            })
        }
        other => Ok(LoginInbound::Unknown { sub: other }),
    }
}

/// `[21, 13]` (`_crypty_key_inform_locl`, 3B payload -> 7B frame).
/// Launcher requires total frame `>= 7` bytes (`responses.rs:40`).
pub fn encode_crypt_key_inform(plus: u8, xor: u16) -> RfFrame {
    let xor_bytes = xor.to_le_bytes();
    RfFrame::new(
        TYPE_LOGIN,
        sub::CRYPT_KEY_RES,
        vec![plus, xor_bytes[0], xor_bytes[1]],
    )
}

/// `[21, 2]` (`_join_account_result_locl`, 1B payload -> 5B frame).
pub fn encode_join_result(ret_code: u8) -> RfFrame {
    RfFrame::new(TYPE_LOGIN, sub::JOIN_RES, vec![ret_code])
}

#[derive(Debug, Clone)]
pub struct LoginResultPayload {
    pub ret_code: u8,
    pub account_serial: u32,
    pub changed_pass: u8,
    pub billing_type: u32,
    pub is_adult: bool,
    pub block_reason: String,
}

/// `[21, 4]` (`_login_account_result_locl`, ALWAYS 52B payload -> 56B frame).
pub fn encode_login_result(r: &LoginResultPayload) -> RfFrame {
    let mut buf = vec![0u8; 52];
    buf[0] = r.ret_code;
    buf[1..5].copy_from_slice(&r.account_serial.to_le_bytes());
    buf[5] = r.changed_pass;
    buf[6..10].copy_from_slice(&r.billing_type.to_le_bytes());
    buf[13] = if r.is_adult { 1 } else { 0 };
    let reason: [u8; 32] = write_cstr(&r.block_reason);
    buf[20..52].copy_from_slice(&reason);
    RfFrame::new(TYPE_LOGIN, sub::LOGIN_RES, buf)
}

#[derive(Debug, Clone)]
pub struct WorldListItem {
    pub open: bool,
    pub name: String,
    pub world_type: u8,
}

/// `[21, 6]` (`_world_list_result_locl`, `>= 4B` payload -> `>= 8B` frame).
pub fn encode_world_list_error(ret_code: u8) -> RfFrame {
    RfFrame::new(TYPE_LOGIN, sub::WORLD_LIST_RES, vec![ret_code, 0, 0, 0])
}

pub const LOGIN_MAX_FRAME_SIZE: usize = 4096;
pub const MAX_WORLD_LIST_ENTRIES: usize = u8::MAX as usize;
pub const MAX_WORLD_NAME_BYTES: usize = 32;

pub fn world_list_frame_size(names: impl IntoIterator<Item = usize>) -> usize {
    crate::frame::HEADER_LEN + 4 + names.into_iter().map(|len| len.min(MAX_WORLD_NAME_BYTES) + 4).sum::<usize>()
}

pub fn encode_world_list(worlds: &[WorldListItem]) -> RfFrame {
    let mut entries = Vec::new();
    let count = worlds.len().min(MAX_WORLD_LIST_ENTRIES) as u8;
    for w in worlds.iter().take(MAX_WORLD_LIST_ENTRIES) {
        entries.push(if w.open { 1 } else { 0 });
        let name_bytes = w.name.as_bytes();
        let take = name_bytes.len().min(MAX_WORLD_NAME_BYTES);
        let name_len = (take + 1) as u8;
        entries.push(name_len);
        entries.extend_from_slice(&name_bytes[..take]);
        entries.push(0); // NUL terminator
        entries.push(w.world_type);
    }
    let w_data_size = (1 + entries.len()) as u16;
    let mut payload = Vec::with_capacity(4 + entries.len());
    payload.push(0); // ret_code = 0 (OK)
    payload.extend_from_slice(&w_data_size.to_le_bytes());
    payload.push(count);
    payload.extend_from_slice(&entries);
    RfFrame::new(TYPE_LOGIN, sub::WORLD_LIST_RES, payload)
}

/// `[21, 8]` (`_select_world_result_locl`, 24B payload -> 28B frame).
/// Note: `master_key` MUST be the RAW (un-`CalcCodeKey`'d) 4 x `u32` keys.
pub fn encode_select_world_result(
    ret_code: u8,
    gate_ip: [u8; 4],
    gate_port: u16,
    master_key: [u32; 4],
) -> RfFrame {
    let mut buf = vec![0u8; 24];
    buf[0] = ret_code;
    buf[1..5].copy_from_slice(&gate_ip);
    buf[5..7].copy_from_slice(&gate_port.to_le_bytes());
    buf[7..11].copy_from_slice(&master_key[0].to_le_bytes());
    buf[11..15].copy_from_slice(&master_key[1].to_le_bytes());
    buf[15..19].copy_from_slice(&master_key[2].to_le_bytes());
    buf[19..23].copy_from_slice(&master_key[3].to_le_bytes());
    buf[23] = 1; // bAllowAltTab = true
    RfFrame::new(TYPE_LOGIN, sub::SELECT_WORLD_RES, buf)
}

/// `[21, 10]` (`_push_close_result_locl`, 1B payload -> 5B frame).
pub fn encode_push_close_result(ret_code: u8) -> RfFrame {
    RfFrame::new(TYPE_LOGIN, sub::PUSH_CLOSE_RES, vec![ret_code])
}

/// `[21, 11]` (`_server_notify_inform_locl`, 2B payload -> 6B frame).
pub fn encode_server_notify(msg_code: u16) -> RfFrame {
    RfFrame::new(
        TYPE_LOGIN,
        sub::SERVER_NOTIFY,
        msg_code.to_le_bytes().to_vec(),
    )
}

/// `[21, 19]` (`_notify_manage_account_auth_info_locl`, 149B payload -> 153B frame).
pub fn encode_manage_auth_info(ecies_key: &[u8; 149]) -> RfFrame {
    RfFrame::new(TYPE_LOGIN, sub::MANAGE_AUTH_INFO, ecies_key.to_vec())
}

/// `[21, 21]` (`_manage_account_auth_result_locl`, 1B payload -> 5B frame).
pub fn encode_manage_auth_result(ret: u8) -> RfFrame {
    RfFrame::new(TYPE_LOGIN, sub::MANAGE_AUTH_RES, vec![ret])
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn crypt_key_inform_is_7_byte_frame() {
        let f = encode_crypt_key_inform(0x10, 0x1234);
        assert_eq!(f.wire_len(), 7);
        assert_eq!(f.payload, vec![0x10, 0x34, 0x12]);
    }

    #[test]
    fn login_result_is_56_byte_frame_with_exact_offsets() {
        let f = encode_login_result(&LoginResultPayload {
            ret_code: 0,
            account_serial: 77,
            changed_pass: 0,
            billing_type: 2,
            is_adult: true,
            block_reason: String::new(),
        });
        assert_eq!(f.wire_len(), 56);
        assert_eq!(f.payload[0], 0);
        assert_eq!(u32::from_le_bytes(f.payload[1..5].try_into().unwrap()), 77);
        assert_eq!(u32::from_le_bytes(f.payload[6..10].try_into().unwrap()), 2);
        assert_eq!(f.payload[13], 1);
    }

    #[test]
    fn world_list_empty_is_8_byte_frame_and_populated_matches_launcher() {
        let empty = encode_world_list(&[]);
        assert_eq!(empty.wire_len(), 8);
        assert_eq!(empty.payload, vec![0, 1, 0, 0]);

        let list = encode_world_list(&[WorldListItem {
            open: true,
            name: "RF NOVUS".into(),
            world_type: 0,
        }]);
        assert_eq!(list.payload[0], 0);
        assert_eq!(list.payload[3], 1); // count
        assert_eq!(list.payload[4], 1); // open
        assert_eq!(list.payload[5], 9); // "RF NOVUS\0".len()
        assert_eq!(&list.payload[6..15], b"RF NOVUS\0");
        assert_eq!(list.payload[15], 0); // type
    }

    #[test]
    fn select_world_result_is_28_byte_frame() {
        let f = encode_select_world_result(0, [127, 0, 0, 1], 27780, [1, 2, 3, 4]);
        assert_eq!(f.wire_len(), 28);
        assert_eq!(f.payload[0], 0);
        assert_eq!(&f.payload[1..5], &[127, 0, 0, 1]);
        assert_eq!(u16::from_le_bytes([f.payload[5], f.payload[6]]), 27780);
        assert_eq!(u32::from_le_bytes(f.payload[7..11].try_into().unwrap()), 1);
        assert_eq!(u32::from_le_bytes(f.payload[19..23].try_into().unwrap()), 4);
    }

    #[test]
    fn launcher_57_byte_login_does_not_read_plain_user_as_server_type() {
        let mut payload = vec![0u8; 53];
        payload[26] = b't'; // plain_id[0]
        let frame = RfFrame::new(TYPE_LOGIN, sub::LOGIN_REQ, payload);
        match decode_login_inbound(&frame).unwrap() {
            LoginInbound::LoginAccountRequest { server_type, .. } => assert_eq!(server_type, 0),
            other => panic!("unexpected: {other:?}"),
        }
    }
}
