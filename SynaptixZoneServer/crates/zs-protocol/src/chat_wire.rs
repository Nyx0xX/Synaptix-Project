//! Milestone 3 (`M3`) Multi-Channel Chat (`[2, x]`), Whisper (`_chat_far_request_clzo`),
//! Cheat/GM Commands (`_chat_cheat_request_clzo`), and GM Notice (`_trans_gm_msg_inform_zocl`) codecs.
//!
//! Supports both native 4.15 `RF_Online_415.bin` (`ClientLineAnalysis` @ `0x14016EE90`)
//! and Track 7 `SynaptixClient` (`packets.rs` `build_chat_text_request` / `build_chat_whisper_request`).

#![allow(non_snake_case, non_camel_case_types)]

use bytes::{BufMut, BytesMut};

use crate::frame::RfFrame;
use crate::{check_exact_len, check_min_len, read_fixed_cstr, write_fixed_cstr, ProtocolError};

/// Decodes a `1B bySize + wszChatData` C→S chat request (`_chat_circle_request_clzo` `[2, 2]`,
/// `_chat_party_request_clzo` `[2, 5]`, `_chat_race_request_clzo` `[2, 6]`,
/// `_chat_cheat_request_clzo` `[2, 7]`, `_chat_map_request_clzo` `[2, 11]`,
/// `_chat_all_request_clzo` `[2, 16]`, `_chat_guild_request_clzo` `[2, 99]`,
/// `_chat_gm_notice_request_clzo` `[2, 105]`, and `_chat_operator_request_clzo` `[2, 1]`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _chat_circle_request_clzo {
    pub wszChatData: String,
}

impl _chat_circle_request_clzo {
    pub fn decode_with_sub(sub_type: u8, p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(2, sub_type, p, 1)?;
        let by_size = usize::from(p[0]);
        if by_size >= 255 {
            return Err(ProtocolError::TruncatedPayload {
                type0: 2,
                type1: sub_type,
                expected: 255,
                actual: p.len(),
            });
        }
        let end = (1 + by_size).min(p.len());
        Ok(Self {
            wszChatData: read_fixed_cstr(&p[1..end]),
        })
    }

    pub fn encode_with_sub(&self, sub_type: u8) -> RfFrame {
        let bytes = self.wszChatData.as_bytes();
        let take = bytes.len().min(254);
        let mut buf = vec![0u8; 257];
        buf[0] = (take + 1) as u8;
        buf[1..1 + take].copy_from_slice(&bytes[..take]);
        RfFrame::new(2, sub_type, buf)
    }
}

/// Native: `struct _chat_trade_request_clzo` (`[2, 20]` C→S: `bySubType: u8`, `bySize: u8`, `wszChatData[256]`)
/// @ `.h:33661-33668` (also supports `SynaptixClient` `[2, 13]` 1-byte `bySize` layout).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _chat_trade_request_clzo {
    pub bySubType: u8,
    pub wszChatData: String,
}

impl _chat_trade_request_clzo {
    pub fn decode(sub_opcode: u8, p: &[u8]) -> Result<Self, ProtocolError> {
        if sub_opcode == 13 {
            let inner = _chat_circle_request_clzo::decode_with_sub(13, p)?;
            return Ok(Self {
                bySubType: 0,
                wszChatData: inner.wszChatData,
            });
        }
        check_min_len(2, 20, p, 2)?;
        let by_sub = p[0];
        let sz = usize::from(p[1]).min(254);
        let end = (2 + sz).min(p.len());
        Ok(Self {
            bySubType: by_sub,
            wszChatData: read_fixed_cstr(&p[2..end]),
        })
    }
}

/// Native: `struct _chat_far_request_clzo` (`[2, 3]` C→S native / `[2, 5]` `SynaptixClient`)
/// @ `.h:41716-41723` (`char wszName[17]`, `u8 bySize`, `char wszChatData[256]`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _chat_far_request_clzo {
    pub wszName: String,
    pub wszChatData: String,
}

impl _chat_far_request_clzo {
    pub fn decode(sub_opcode: u8, p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(2, sub_opcode, p, 18)?;
        let by_size = usize::from(p[17]);
        if by_size >= 255 {
            return Err(ProtocolError::TruncatedPayload {
                type0: 2,
                type1: sub_opcode,
                expected: 255,
                actual: p.len(),
            });
        }
        let end = (18 + by_size).min(p.len());
        Ok(Self {
            wszName: read_fixed_cstr(&p[0..17]),
            wszChatData: read_fixed_cstr(&p[18..end]),
        })
    }

    pub fn encode(&self, sub_opcode: u8) -> RfFrame {
        let txt = self.wszChatData.as_bytes();
        let take = txt.len().min(254);
        let mut buf = BytesMut::with_capacity(18 + take + 1);
        buf.put_slice(&write_fixed_cstr::<17>(&self.wszName));
        buf.put_u8((take + 1) as u8);
        buf.put_slice(&txt[..take]);
        buf.put_u8(0);
        RfFrame::new(2, sub_opcode, buf.freeze())
    }
}

/// Native: `struct _chat_far_failure_zocl` (`[2, 4]` S→C, `1B`) @ `.h:107061-107066`
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _chat_far_failure_zocl {
    pub bBlock: bool,
}

impl _chat_far_failure_zocl {
    pub const TYPE0: u8 = 2;
    pub const TYPE1: u8 = 4;

    pub fn encode(self) -> RfFrame {
        RfFrame::new(Self::TYPE0, Self::TYPE1, vec![u8::from(self.bBlock)])
    }
}

/// Native: `struct _party_req_block_report_clzo` (`[13, 30]` C→S, `1B`)
/// Dispatched in `ClientLineAnalysis` (`case 12` => `type0 = 13`, `v48 -= 2` `case 28` => `type1 = 30`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _party_req_block_report_clzo {
    pub bBlock: bool,
}

impl _party_req_block_report_clzo {
    pub const TYPE0: u8 = 13;
    pub const TYPE1: u8 = 30;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, 1)?;
        Ok(Self { bBlock: p[0] != 0 })
    }

    pub fn encode(self) -> RfFrame {
        RfFrame::new(Self::TYPE0, Self::TYPE1, vec![u8::from(self.bBlock)])
    }
}

/// Native: `struct _whisper_block_report_clzo` (`[13, 31]` C→S, `1B`)
/// Dispatched in `ClientLineAnalysis` (`case 12` => `type0 = 13`, `v48 -= 2` `case 29` => `type1 = 31`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _whisper_block_report_clzo {
    pub bBlock: bool,
}

impl _whisper_block_report_clzo {
    pub const TYPE0: u8 = 13;
    pub const TYPE1: u8 = 31;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, 1)?;
        Ok(Self { bBlock: p[0] != 0 })
    }

    pub fn encode(self) -> RfFrame {
        RfFrame::new(Self::TYPE0, Self::TYPE1, vec![u8::from(self.bBlock)])
    }
}

/// Native: `struct _trade_block_report_clzo` (`[13, 32]` C→S, `1B`)
/// Dispatched in `ClientLineAnalysis` (`case 12` => `type0 = 13`, `v48 -= 2` `case 30` => `type1 = 32`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _trade_block_report_clzo {
    pub bBlock: bool,
}

impl _trade_block_report_clzo {
    pub const TYPE0: u8 = 13;
    pub const TYPE1: u8 = 32;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, 1)?;
        Ok(Self { bBlock: p[0] != 0 })
    }

    pub fn encode(self) -> RfFrame {
        RfFrame::new(Self::TYPE0, Self::TYPE1, vec![u8::from(self.bBlock)])
    }
}

/// Native: `struct _guild_battle_block_report_clzo` (`[13, 35]` C→S, `1B`)
/// Dispatched in `ClientLineAnalysis` (`case 12` => `type0 = 13`, `v48 -= 2` `case 33` => `type1 = 35`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _guild_battle_block_report_clzo {
    pub bBlock: bool,
}

impl _guild_battle_block_report_clzo {
    pub const TYPE0: u8 = 13;
    pub const TYPE1: u8 = 35;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, 1)?;
        Ok(Self { bBlock: p[0] != 0 })
    }

    pub fn encode(self) -> RfFrame {
        RfFrame::new(Self::TYPE0, Self::TYPE1, vec![u8::from(self.bBlock)])
    }
}

/// Native: `struct _chat_message_receipt_udp` (`[2, 10]` S→C, `26 + bySize` B)
/// Sent by `CPlayer::SendData_ChatTrans` @ `0x1400A03B0` (`.c:105256-105304`)
/// and `CPlayer::pc_ChatCircleRequest` @ `0x140060850` (`.c:76720-76830`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _chat_message_receipt_udp {
    pub byMessageType: u8,
    pub dwSenderSerial: u32,
    pub wszSenderName: String,
    pub byRaceCode: u8,
    pub bFiltering: bool,
    pub byPvpGrade: u8,
    pub wszChatData: String,
}

impl _chat_message_receipt_udp {
    pub const TYPE0: u8 = 2;
    pub const TYPE1: u8 = 10;

    pub fn encode(&self) -> RfFrame {
        let txt_bytes = if self.bFiltering {
            &[][..]
        } else {
            self.wszChatData.as_bytes()
        };
        let take = txt_bytes.len().min(254);
        let by_size = (take + 1) as u8;
        let mut buf = BytesMut::with_capacity(26 + usize::from(by_size));
        buf.put_u8(self.byMessageType);
        buf.put_u32_le(self.dwSenderSerial);
        buf.put_slice(&write_fixed_cstr::<17>(&self.wszSenderName));
        buf.put_u8(self.byRaceCode);
        buf.put_u8(u8::from(self.bFiltering));
        buf.put_u8(self.byPvpGrade);
        buf.put_u8(by_size);
        buf.put_slice(&txt_bytes[..take]);
        buf.put_u8(0);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, 26)?;
        let by_size = usize::from(p[25]);
        check_min_len(Self::TYPE0, Self::TYPE1, p, 26 + by_size)?;
        Ok(Self {
            byMessageType: p[0],
            dwSenderSerial: u32::from_le_bytes([p[1], p[2], p[3], p[4]]),
            wszSenderName: read_fixed_cstr(&p[5..22]),
            byRaceCode: p[22],
            bFiltering: p[23] != 0,
            byPvpGrade: p[24],
            wszChatData: read_fixed_cstr(&p[26..26 + by_size]),
        })
    }
}

/// Native: `struct _trans_gm_msg_inform_zocl` (`[2, 14]` S→C, `2 + wMsgSize` B)
/// Broadcast by `CMainThread::pc_AllUserGMNoticeInform` @ `0x14018AB50` (`.c:213941-213971`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct _trans_gm_msg_inform_zocl {
    pub wszChatData: String,
}

impl _trans_gm_msg_inform_zocl {
    pub const TYPE0: u8 = 2;
    pub const TYPE1: u8 = 14;

    pub fn encode(&self) -> RfFrame {
        let bytes = self.wszChatData.as_bytes();
        let take = bytes.len().min(0x4FF);
        let w_size = (take + 1) as u16;
        let mut buf = BytesMut::with_capacity(2 + usize::from(w_size));
        buf.put_u16_le(w_size);
        buf.put_slice(&bytes[..take]);
        buf.put_u8(0);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_min_len(Self::TYPE0, Self::TYPE1, p, 2)?;
        let w_size = usize::from(u16::from_le_bytes([p[0], p[1]]));
        let end = (2 + w_size).min(p.len());
        Ok(Self {
            wszChatData: read_fixed_cstr(&p[2..end]),
        })
    }
}

/// Heuristic dual-client discriminator for `[2, 3]` and `[2, 5]`:
/// - Native 4.15 uses `[2, 3]` = Whisper (`wszName[17] + bySize + text`) and `[2, 5]` = Party (`bySize + text[256]`).
/// - Track 7 `SynaptixClient` uses `[2, 5]` = Whisper (`18 + txt_len + 1` B) and `[2, 3]` = Party (`257B` zero-padded).
pub fn is_whisper_layout(sub_opcode: u8, p: &[u8]) -> bool {
    if p.len() < 18 {
        return false;
    }
    if sub_opcode == 5 {
        if p.len() != 257 {
            return true;
        }
        let sz0 = usize::from(p[0]);
        if sz0 == 0 || sz0 > 255 || p.get(sz0) != Some(&0) {
            return true;
        }
        return !p[1 + sz0..].iter().all(|&b| b == 0);
    }
    if sub_opcode == 3 {
        if p.len() == 257 {
            let sz0 = usize::from(p[0]);
            if (1..=255).contains(&sz0)
                && p[17] == 0
                && p.get(sz0) == Some(&0)
                && p[1 + sz0..].iter().all(|&b| b == 0)
            {
                return false;
            }
        }
        return true;
    }
    false
}

/// Native: `struct _alter_window_info_request_clzo` (`[13, 25]` C→S, `56B`, `CNetworkEX::AlterWindowInfoRequest` @ `.c:200593`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _alter_window_info_request_clzo {
    pub dwSkill: [u32; 2],
    pub dwForce: [u32; 2],
    pub dwCharacter: [u32; 2],
    pub dwAnimus: [u32; 2],
    pub dwInven: u32,
    pub dwInvenBag: [u32; 5],
}

impl _alter_window_info_request_clzo {
    pub const TYPE0: u8 = 13;
    pub const TYPE1: u8 = 25;
    pub const PAYLOAD_LEN: usize = 56;

    pub fn to_words(&self) -> [u32; 14] {
        [
            self.dwSkill[0],
            self.dwSkill[1],
            self.dwForce[0],
            self.dwForce[1],
            self.dwCharacter[0],
            self.dwCharacter[1],
            self.dwAnimus[0],
            self.dwAnimus[1],
            self.dwInven,
            self.dwInvenBag[0],
            self.dwInvenBag[1],
            self.dwInvenBag[2],
            self.dwInvenBag[3],
            self.dwInvenBag[4],
        ]
    }

    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        for w in self.to_words() {
            buf.put_u32_le(w);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        let w = |i: usize| -> u32 {
            let o = i * 4;
            u32::from_le_bytes([p[o], p[o + 1], p[o + 2], p[o + 3]])
        };
        Ok(Self {
            dwSkill: [w(0), w(1)],
            dwForce: [w(2), w(3)],
            dwCharacter: [w(4), w(5)],
            dwAnimus: [w(6), w(7)],
            dwInven: w(8),
            dwInvenBag: [w(9), w(10), w(11), w(12), w(13)],
        })
    }
}

/// Native: `struct _release_target_object_request_clzo` (`[13, 28]` C→S, `1B`, `CNetworkEX::ReleaseTargetObjectRequest` @ `.c:200648`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _release_target_object_request_clzo {
    pub sDum: i8,
}

impl _release_target_object_request_clzo {
    pub const TYPE0: u8 = 13;
    pub const TYPE1: u8 = 28;
    pub const PAYLOAD_LEN: usize = 1;

    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_i8(self.sDum);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self { sDum: p[0] as i8 })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn window_info_and_release_target_codecs_roundtrip() {
        let win = _alter_window_info_request_clzo {
            dwSkill: [1, 2],
            dwForce: [3, 4],
            dwCharacter: [5, 6],
            dwAnimus: [7, 8],
            dwInven: 9,
            dwInvenBag: [10, 11, 12, 13, 14],
        };
        let wf = win.encode();
        assert_eq!((wf.type0, wf.type1, wf.payload.len()), (13, 25, 56));
        assert_eq!(_alter_window_info_request_clzo::decode(&wf.payload).unwrap(), win);

        let rel = _release_target_object_request_clzo { sDum: 1 };
        let rf = rel.encode();
        assert_eq!((rf.type0, rf.type1, rf.payload.len()), (13, 28, 1));
        assert_eq!(_release_target_object_request_clzo::decode(&rf.payload).unwrap(), rel);
    }

    #[test]
    fn chat_receipt_and_gm_notice_roundtrip_exact_synaptix_client_offsets() {
        let msg = _chat_message_receipt_udp {
            byMessageType: 1,
            dwSenderSerial: 42,
            wszSenderName: "Nyx".to_string(),
            byRaceCode: 0,
            bFiltering: false,
            byPvpGrade: 0xFF,
            wszChatData: "For the Union!".to_string(),
        };
        let f = msg.encode();
        assert_eq!((f.type0, f.type1), (2, 10));
        assert_eq!(_chat_message_receipt_udp::decode(&f.payload).unwrap(), msg);

        let notice = _trans_gm_msg_inform_zocl {
            wszChatData: "Chip War begins in 5 minutes!".to_string(),
        };
        let fn_frame = notice.encode();
        assert_eq!((fn_frame.type0, fn_frame.type1), (2, 14));
        assert_eq!(
            _trans_gm_msg_inform_zocl::decode(&fn_frame.payload).unwrap(),
            notice
        );
    }

    #[test]
    fn dual_client_whisper_vs_party_discriminator_handles_415_and_synaptix_client() {
        let native_whisper = _chat_far_request_clzo {
            wszName: "Valkyrie".to_string(),
            wszChatData: "Meet at HQ".to_string(),
        }
        .encode(3);
        assert!(is_whisper_layout(3, &native_whisper.payload));

        let synaptix_whisper = _chat_far_request_clzo {
            wszName: "Valkyrie".to_string(),
            wszChatData: "Meet at HQ".to_string(),
        }
        .encode(5);
        assert!(is_whisper_layout(5, &synaptix_whisper.payload));

        let synaptix_party = _chat_circle_request_clzo {
            wszChatData: "Hi".to_string(),
        }
        .encode_with_sub(3);
        assert!(!is_whisper_layout(3, &synaptix_party.payload));
    }
}
