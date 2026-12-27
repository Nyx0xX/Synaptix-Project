//! Plain `_MSG_HEADER` (`:29000` AccountLine) and `VCAES` 3-byte outer encrypted envelope
//! (`:27780` ClientLine) codecs, plus NetLib Keepalive `[101, 0]` and Anti-SpeedHack `[102, 2..3]`.

#![allow(non_snake_case, non_camel_case_types)]

use bytes::{BufMut, Bytes, BytesMut};
use tokio_util::codec::{Decoder, Encoder};
use zs_crypto::{CalcCodeKey, VCAES, AES_BLOCK_SIZE};

use crate::{check_exact_len, ProtocolError, _MSG_HEADER};

pub const MSG_HEADER_LEN: usize = _MSG_HEADER::SIZE;
pub const AES_ENVELOPE_HEADER_LEN: usize = 3;
pub const MAX_WIRE_FRAME_SIZE: usize = 32_768;

/// NetLib idle keepalive interval (`0x9C4 = 2500 ms`).
pub const NETLIB_KEEPALIVE_INTERVAL_MS: u64 = 2_500;

/// SpeedHack `[102, 3]` kick threshold (`< 4500 ms` -> immediate disconnect `SH: XX`).
pub const SPEEDHACK_KICK_THRESHOLD_MS: u64 = 4_500;

/// Answers from here on are normal (`0x1388`, `.c:522095`); between the two limits only a few pass.
pub const SPEEDHACK_WARN_THRESHOLD_MS: u64 = 5_000;

/// Plain 5-byte NetLib heartbeat frame (`[0x05, 0x00, 101, 0, 0]`).
pub const HEARTBEAT_PLAIN_BYTES: [u8; 5] = [0x05, 0x00, 101, 0x00, 0x00];

/// Decoded inner RF Online binary frame (`_MSG_HEADER` + payload).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct RfFrame {
    pub type0: u8,
    pub type1: u8,
    pub payload: Bytes,
}

impl RfFrame {
    #[inline]
    pub fn new(type0: u8, type1: u8, payload: impl Into<Bytes>) -> Self {
        Self {
            type0,
            type1,
            payload: payload.into(),
        }
    }

    #[inline]
    pub fn heartbeat() -> Self {
        Self {
            type0: 101,
            type1: 0,
            payload: Bytes::from_static(&[0x00]),
        }
    }

    #[inline]
    pub fn is_keepalive(&self) -> bool {
        self.type0 == 101 || (self.type0 == 40 && self.type1 == 1)
    }

    #[inline]
    pub fn inner_wire_len(&self) -> usize {
        MSG_HEADER_LEN + self.payload.len()
    }

    /// Serializes this frame into a plain `_MSG_HEADER` byte buffer (`4 + payload.len()` bytes).
    pub fn encode_plain(&self) -> Result<Bytes, ProtocolError> {
        let total = self.inner_wire_len();
        if !(MSG_HEADER_LEN..=MAX_WIRE_FRAME_SIZE).contains(&total) {
            return Err(ProtocolError::InvalidPlainLength(total as u16));
        }
        let mut out = BytesMut::with_capacity(total);
        out.put_u16_le(total as u16);
        out.put_u8(self.type0);
        out.put_u8(self.type1);
        out.put_slice(&self.payload);
        Ok(out.freeze())
    }

    /// Encrypts this frame once into a `VCAES` outer envelope (`3 + 16k` bytes) ready for
    /// zero-copy `Bytes::clone` broadcast fan-out across `CGameObject::CircleReport` recipients!
    ///
    /// Native: `CNetProcess::LoadSendMsg` @ `0x1403CACB0` + `VCAES::Encrypt` @ `0x1403D1B50`.
    pub fn encode_encrypted(&self, aes: &VCAES) -> Result<Bytes, ProtocolError> {
        let plain = self.encode_plain()?;
        let rem = plain.len() % AES_BLOCK_SIZE;
        let pad = if rem != 0 {
            (AES_BLOCK_SIZE - rem) as u8
        } else {
            0
        };
        let cipher = aes.Encrypt(&plain)?;
        let enc_total = AES_ENVELOPE_HEADER_LEN + cipher.len();
        if enc_total > MAX_WIRE_FRAME_SIZE {
            return Err(ProtocolError::InvalidEncryptedLength(enc_total as u16));
        }
        let mut out = BytesMut::with_capacity(enc_total);
        out.put_u16_le(enc_total as u16);
        out.put_u8(pad);
        out.put_slice(&cipher);
        Ok(out.freeze())
    }
}

/// Tokio `Decoder` + `Encoder` for plain `_MSG_HEADER` streams (used on `:29000` `AccountLine`).
#[derive(Debug, Clone)]
pub struct PlainRfCodec {
    max_frame_size: usize,
}

impl Default for PlainRfCodec {
    fn default() -> Self {
        Self {
            max_frame_size: MAX_WIRE_FRAME_SIZE,
        }
    }
}

impl PlainRfCodec {
    pub fn new(max_frame_size: usize) -> Self {
        Self { max_frame_size }
    }
}

impl Decoder for PlainRfCodec {
    type Item = RfFrame;
    type Error = ProtocolError;

    fn decode(&mut self, src: &mut BytesMut) -> Result<Option<Self::Item>, Self::Error> {
        if src.len() < MSG_HEADER_LEN {
            return Ok(None);
        }
        let total_u16 = u16::from_le_bytes([src[0], src[1]]);
        let total = usize::from(total_u16);
        if total < MSG_HEADER_LEN || total > self.max_frame_size {
            return Err(ProtocolError::InvalidPlainLength(total_u16));
        }
        if src.len() < total {
            src.reserve(total - src.len());
            return Ok(None);
        }
        let mut raw = src.split_to(total);
        let type0 = raw[2];
        let type1 = raw[3];
        let _ = raw.split_to(MSG_HEADER_LEN);
        Ok(Some(RfFrame {
            type0,
            type1,
            payload: raw.freeze(),
        }))
    }
}

impl Encoder<RfFrame> for PlainRfCodec {
    type Error = ProtocolError;

    fn encode(&mut self, item: RfFrame, dst: &mut BytesMut) -> Result<(), Self::Error> {
        let total = item.inner_wire_len();
        if total > self.max_frame_size || total > u16::MAX as usize {
            return Err(ProtocolError::InvalidPlainLength(total as u16));
        }
        dst.reserve(total);
        dst.put_u16_le(total as u16);
        dst.put_u8(item.type0);
        dst.put_u8(item.type1);
        dst.put_slice(&item.payload);
        Ok(())
    }
}

/// Tokio `Decoder` + `Encoder` for `VCAES`-encrypted `:27780` `ClientLine` streams.
/// Supports both encoding fresh `RfFrame`s and writing pre-encrypted `Bytes` buffers (`CircleReport`).
#[derive(Debug, Clone)]
pub struct EncryptedZoneCodec {
    aes: VCAES,
    max_frame_size: usize,
}

impl Default for EncryptedZoneCodec {
    fn default() -> Self {
        Self::new_server()
    }
}

impl EncryptedZoneCodec {
    pub fn new_server() -> Self {
        Self {
            aes: VCAES::new_server(),
            max_frame_size: MAX_WIRE_FRAME_SIZE,
        }
    }

    pub fn with_aes(aes: VCAES, max_frame_size: usize) -> Self {
        Self {
            aes,
            max_frame_size,
        }
    }

    pub fn aes(&self) -> &VCAES {
        &self.aes
    }
}

impl Decoder for EncryptedZoneCodec {
    type Item = RfFrame;
    type Error = ProtocolError;

    /// Native: `CNetProcess::_PopRecvMsg` @ `0x1403CA2A0` (RVA `0x3CA2A0`, `.c:521187-521340`)
    /// Also intercepts raw plaintext 8-byte `Synaptix.dll` ping frames
    /// (`[0x08, 0x00, 0xF8, 0xFF, tick_ms: u32_le]`, `SynaptixGuard/src/client/mods/Ping.cpp:28-42`)
    /// before VCAES envelope validation so the ping probe does not trip `InvalidEncryptedLength(8)`.
    fn decode(&mut self, src: &mut BytesMut) -> Result<Option<Self::Item>, Self::Error> {
        if src.len() < AES_ENVELOPE_HEADER_LEN {
            return Ok(None);
        }
        // Synaptix.dll raw plaintext ping: `[len: u16_le = 8][opcode: u16_le = 0xFFF8][tick_ms: u32_le]`
        if src[0] == 0x08 && src[1] == 0x00 && src[2] == 0xF8 {
            if src.len() < 4 {
                return Ok(None);
            }
            if src[3] == 0xFF {
                if src.len() < 8 {
                    src.reserve(8 - src.len());
                    return Ok(None);
                }
                let raw = src.split_to(8);
                return Ok(Some(RfFrame {
                    type0: 0xF8,
                    type1: 0xFF,
                    payload: Bytes::copy_from_slice(&raw[4..8]),
                }));
            }
        }
        let enc_size_u16 = u16::from_le_bytes([src[0], src[1]]);
        let pad = src[2];
        let enc_size = usize::from(enc_size_u16);

        if enc_size <= AES_ENVELOPE_HEADER_LEN
            || enc_size > self.max_frame_size
            || (enc_size - AES_ENVELOPE_HEADER_LEN) % AES_BLOCK_SIZE != 0
        {
            return Err(ProtocolError::InvalidEncryptedLength(enc_size_u16));
        }
        if usize::from(pad) >= AES_BLOCK_SIZE {
            return Err(ProtocolError::InvalidEnvelopePadding(pad));
        }
        if src.len() < enc_size {
            src.reserve(enc_size - src.len());
            return Ok(None);
        }

        let envelope = src.split_to(enc_size);
        let cipher = &envelope[AES_ENVELOPE_HEADER_LEN..];
        let decrypted = self.aes.Decrypt(cipher)?;
        let unpadded_len = decrypted.len() - usize::from(pad);
        if unpadded_len < MSG_HEADER_LEN {
            return Err(ProtocolError::InnerSizeMismatch {
                inner: 0,
                available: unpadded_len,
            });
        }

        let inner_size = u16::from_le_bytes([decrypted[0], decrypted[1]]);
        let inner_usize = usize::from(inner_size);
        if inner_usize < MSG_HEADER_LEN || inner_usize > unpadded_len {
            return Err(ProtocolError::InnerSizeMismatch {
                inner: inner_size,
                available: unpadded_len,
            });
        }

        let type0 = decrypted[2];
        let type1 = decrypted[3];
        let payload = Bytes::copy_from_slice(&decrypted[MSG_HEADER_LEN..inner_usize]);
        Ok(Some(RfFrame {
            type0,
            type1,
            payload,
        }))
    }
}

impl Encoder<RfFrame> for EncryptedZoneCodec {
    type Error = ProtocolError;

    fn encode(&mut self, item: RfFrame, dst: &mut BytesMut) -> Result<(), Self::Error> {
        let encrypted = item.encode_encrypted(&self.aes)?;
        dst.extend_from_slice(&encrypted);
        Ok(())
    }
}

/// Native: `struct _check_speed_hack_ask` (`[102, 2]` S→C, `16B`) @ `.h:35508-35513`
/// Sent by `CNetProcess::_SendSpeedHackCheckMsg` @ `0x1403CCB30` (`.c:522340-522377`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _check_speed_hack_ask {
    pub dwKey: [u32; 4],
}

impl _check_speed_hack_ask {
    pub const TYPE0: u8 = 102;
    pub const TYPE1: u8 = 2;
    pub const PAYLOAD_LEN: usize = 16;

    pub fn to_frame(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        for w in self.dwKey {
            buf.put_u32_le(w);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }

    pub fn from_payload(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            dwKey: [
                u32::from_le_bytes([p[0], p[1], p[2], p[3]]),
                u32::from_le_bytes([p[4], p[5], p[6], p[7]]),
                u32::from_le_bytes([p[8], p[9], p[10], p[11]]),
                u32::from_le_bytes([p[12], p[13], p[14], p[15]]),
            ],
        })
    }
}

/// Native: `struct _check_speed_hack_ans` (`[102, 3]` C→S, `16B`) @ `.h:41855-41860`
/// Verified by `CNetProcess::_InternalPacketProcess` @ `0x1403CC040` (`.c:522019-522112`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _check_speed_hack_ans {
    pub dwKey: [u32; 4],
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum SpeedHackVerdict {
    Valid,
    WarnFastResponse { elapsed_ms: u64 },
    KickKeyMismatch,
    KickTooFast { elapsed_ms: u64 },
}

impl _check_speed_hack_ans {
    pub const TYPE0: u8 = 102;
    pub const TYPE1: u8 = 3;
    pub const PAYLOAD_LEN: usize = 16;

    pub fn from_payload(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            dwKey: [
                u32::from_le_bytes([p[0], p[1], p[2], p[3]]),
                u32::from_le_bytes([p[4], p[5], p[6], p[7]]),
                u32::from_le_bytes([p[8], p[9], p[10], p[11]]),
                u32::from_le_bytes([p[12], p[13], p[14], p[15]]),
            ],
        })
    }

    pub fn to_frame(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        for w in self.dwKey {
            buf.put_u32_le(w);
        }
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }

    /// Evaluates a `[102, 3]` response against the issued `[102, 2]` `challenge_key` and elapsed RTT.
    pub fn verify(&self, challenge_key: &[u32; 4], elapsed_ms: u64) -> SpeedHackVerdict {
        if self.dwKey != CalcCodeKey(challenge_key) {
            return SpeedHackVerdict::KickKeyMismatch;
        }
        if elapsed_ms < SPEEDHACK_KICK_THRESHOLD_MS {
            SpeedHackVerdict::KickTooFast { elapsed_ms }
        } else if elapsed_ms < SPEEDHACK_WARN_THRESHOLD_MS {
            SpeedHackVerdict::WarnFastResponse { elapsed_ms }
        } else {
            SpeedHackVerdict::Valid
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn encrypted_zone_codec_roundtrips_between_client_and_server() {
        let mut client_codec =
            EncryptedZoneCodec::with_aes(VCAES::new_client_counterpart(), MAX_WIRE_FRAME_SIZE);
        let mut server_codec = EncryptedZoneCodec::new_server();

        // Client -> Server
        let mut wire = BytesMut::new();
        let req = RfFrame::new(1, 1, vec![0xAA; 58]);
        client_codec.encode(req.clone(), &mut wire).unwrap();
        assert_eq!((wire.len() - 3) % 16, 0);
        let decoded = server_codec.decode(&mut wire).unwrap().unwrap();
        assert_eq!(decoded, req);

        // Server -> Client (274B _base_download_result_zocl)
        let resp = RfFrame::new(3, 4, vec![0x5C; 274]);
        server_codec.encode(resp.clone(), &mut wire).unwrap();
        let client_dec = client_codec.decode(&mut wire).unwrap().unwrap();
        assert_eq!(client_dec, resp);
    }

    #[test]
    fn speedhack_challenge_enforces_4500ms_and_5000ms_thresholds() {
        let ask = _check_speed_hack_ask {
            dwKey: [0x1020_3040, 0x5060_7080, 0x90A0_B0C0, 0xD0E0_F001],
        };
        let ans = _check_speed_hack_ans {
            dwKey: CalcCodeKey(&ask.dwKey),
        };
        assert_eq!(
            ans.verify(&ask.dwKey, 4_499),
            SpeedHackVerdict::KickTooFast { elapsed_ms: 4_499 }
        );
        assert_eq!(
            ans.verify(&ask.dwKey, 4_600),
            SpeedHackVerdict::WarnFastResponse { elapsed_ms: 4_600 }
        );
        assert_eq!(ans.verify(&ask.dwKey, 5_050), SpeedHackVerdict::Valid);
    }

    #[test]
    fn encrypted_zone_codec_decodes_plaintext_synaptix_ping_without_desync() {
        let mut client_codec =
            EncryptedZoneCodec::with_aes(VCAES::new_client_counterpart(), MAX_WIRE_FRAME_SIZE);
        let mut server_codec = EncryptedZoneCodec::new_server();

        let mut wire = BytesMut::new();
        // Raw 8-byte plaintext Synaptix.dll ping: [len=8][0xF8, 0xFF][tick_ms=0x12345678]
        let tick_bytes = 0x1234_5678u32.to_le_bytes();
        wire.extend_from_slice(&[0x08, 0x00, 0xF8, 0xFF]);
        wire.extend_from_slice(&tick_bytes);

        // Immediately followed by a normal VCAES-encrypted RF frame
        let normal_req = RfFrame::new(1, 1, vec![0xBB; 32]);
        client_codec.encode(normal_req.clone(), &mut wire).unwrap();

        let ping_frame = server_codec.decode(&mut wire).unwrap().unwrap();
        assert_eq!(ping_frame.type0, 0xF8);
        assert_eq!(ping_frame.type1, 0xFF);
        assert_eq!(ping_frame.payload.as_ref(), &tick_bytes);

        let decoded_normal = server_codec.decode(&mut wire).unwrap().unwrap();
        assert_eq!(decoded_normal, normal_req);
    }
}
