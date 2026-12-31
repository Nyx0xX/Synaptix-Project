//! RF Online AoP 4.15 wire framing, `AesEnvelopeHeader`, `CalcCodeKey`, Login `CryptKey`,
//! and `sub_553EB0` movement obfuscation.
//!
//! Citations:
//! - Inner `_MSG_HEADER` (4B): `sub_8953C0` (`RF_Online_415.bin.c:709575-709609`)
//! - Encrypted `AesEnvelopeHeader` (3B): `sub_8953C0` (`C:709592-709624`), receive `sub_897B40` (`C:711374-711404`)
//! - `CalcCodeKey` (`0x12AB34CC`): `sub_896220` (`PacketCrypt.h:29`, `auth-crypto/src/code_key.rs`)
//! - Login `CryptKey`: `[21,13]` (`auth-crypto/src/crypt_key.rs`)
//! - Movement obfuscation (`[4,1]`, `[4,2]`, `[4,19]`): `sub_553EB0` (`C:321209-321223`) & `ZoneServer` `DeCrypt_Move` (`ZS C:195841`)

use thiserror::Error;

use crate::vc_aes::{VcAes, AES_BLOCK_SIZE};

pub const MSG_HEADER_LEN: usize = 4;
pub const AES_ENVELOPE_HEADER_LEN: usize = 3;
pub const MAX_WIRE_FRAME_BYTES: usize = 32_768;
pub const MAX_STREAM_BUFFER_BYTES: usize = 262_144;
pub const CALC_CODE_KEY_MULT: u32 = 0x12AB_34CC;
pub const LOGIN_FIELD_LEN: usize = 13;

/// NetLib idle keepalive frame `[5, 0, 101, 0, 0]` (`sub_8957C0`, sent after `> 2500 ms` idle).
pub const HEARTBEAT_PLAIN_FRAME: [u8; 5] = [0x05, 0x00, 101, 0x00, 0x00];

#[derive(Debug, Error, Clone, PartialEq, Eq)]
pub enum FrameError {
    #[error("plain frame size {0} out of valid bounds 4..={MAX_WIRE_FRAME_BYTES}")]
    InvalidPlainSize(u16),
    #[error("encrypted envelope size {0} is invalid or not 16-byte block aligned")]
    InvalidEncryptedSize(u16),
    #[error("encrypted envelope padding {0} >= 16")]
    InvalidPadding(u8),
    #[error("AES-192-CBC decryption failed")]
    AesDecryptFailed,
    #[error("decrypted inner header size {inner} exceeds unpadded length {available}")]
    DecryptedInnerSizeMismatch { inner: u16, available: usize },
    #[error("stream buffer exceeded {MAX_STREAM_BUFFER_BYTES} bytes")]
    StreamBufferOverflow,
}

/// Decoded inner RF Online message (`_MSG_HEADER` + payload).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct WireMessage {
    pub msg_type: u8,
    pub sub_type: u8,
    pub payload: Vec<u8>,
}

impl WireMessage {
    pub fn new(msg_type: u8, sub_type: u8, payload: Vec<u8>) -> Self {
        Self {
            msg_type,
            sub_type,
            payload,
        }
    }

    pub fn heartbeat() -> Self {
        Self {
            msg_type: 101,
            sub_type: 0,
            payload: vec![0],
        }
    }

    #[inline]
    pub fn msg_id(&self) -> u16 {
        u16::from(self.msg_type) | (u16::from(self.sub_type) << 8)
    }
}

/// Builds a plain 4-byte `_MSG_HEADER` frame (used on LoginServer TCP `:10001`).
pub fn encode_plain_frame(msg_type: u8, sub_type: u8, payload: &[u8]) -> Result<Vec<u8>, FrameError> {
    let total = MSG_HEADER_LEN.saturating_add(payload.len());
    if total > MAX_WIRE_FRAME_BYTES {
        return Err(FrameError::InvalidPlainSize(u16::MAX));
    }
    let mut out = Vec::with_capacity(total);
    out.extend_from_slice(&(total as u16).to_le_bytes());
    out.push(msg_type);
    out.push(sub_type);
    out.extend_from_slice(payload);
    Ok(out)
}

/// Builds a 3-byte `AesEnvelopeHeader` + `VCAES` AES-192-CBC frame (used on ZoneServer TCP `:27780`).
pub fn encode_encrypted_frame(
    aes: &VcAes,
    msg_type: u8,
    sub_type: u8,
    payload: &[u8],
) -> Result<Vec<u8>, FrameError> {
    let inner = encode_plain_frame(msg_type, sub_type, payload)?;
    let rem = inner.len() % AES_BLOCK_SIZE;
    let pad = if rem != 0 {
        (AES_BLOCK_SIZE - rem) as u8
    } else {
        0
    };
    let cipher = aes.encrypt_cbc_zero_iv(&inner);
    let enc_total = AES_ENVELOPE_HEADER_LEN.saturating_add(cipher.len());
    if cipher.is_empty() || enc_total > MAX_WIRE_FRAME_BYTES {
        return Err(FrameError::InvalidEncryptedSize(enc_total as u16));
    }
    let mut frame = Vec::with_capacity(enc_total);
    frame.extend_from_slice(&(enc_total as u16).to_le_bytes());
    frame.push(pad);
    frame.extend_from_slice(&cipher);
    Ok(frame)
}

/// Streaming TCP frame reassembler supporting both plain (`LoginServer`) and `VCAES`-encrypted (`ZoneServer`) channels.
pub struct FrameStreamDecoder {
    encrypted: bool,
    aes: Option<VcAes>,
    buf: Vec<u8>,
    read_pos: usize,
    overflowed: bool,
}

impl FrameStreamDecoder {
    pub fn new_plain() -> Self {
        Self {
            encrypted: false,
            aes: None,
            buf: Vec::with_capacity(8192),
            read_pos: 0,
            overflowed: false,
        }
    }

    pub fn new_encrypted(aes: VcAes) -> Self {
        Self {
            encrypted: true,
            aes: Some(aes),
            buf: Vec::with_capacity(32_768),
            read_pos: 0,
            overflowed: false,
        }
    }

    #[inline]
    fn unread(&self) -> &[u8] {
        &self.buf[self.read_pos..]
    }

    fn compact_if_needed(&mut self) {
        if self.read_pos > 0 && (self.read_pos >= 8192 || self.read_pos == self.buf.len()) {
            self.buf.drain(..self.read_pos);
            self.read_pos = 0;
        }
    }

    pub fn push_bytes(&mut self, bytes: &[u8]) -> Result<(), FrameError> {
        if self.overflowed {
            return Err(FrameError::StreamBufferOverflow);
        }
        self.compact_if_needed();
        if self.unread().len().saturating_add(bytes.len()) > MAX_STREAM_BUFFER_BYTES {
            self.overflowed = true;
            self.buf.clear();
            self.read_pos = 0;
            return Err(FrameError::StreamBufferOverflow);
        }
        self.buf.extend_from_slice(bytes);
        Ok(())
    }

    pub fn next_message(&mut self) -> Result<Option<WireMessage>, FrameError> {
        if self.overflowed {
            return Err(FrameError::StreamBufferOverflow);
        }
        let avail = self.unread();
        if !self.encrypted {
            if avail.len() < MSG_HEADER_LEN {
                return Ok(None);
            }
            let total = u16::from_le_bytes([avail[0], avail[1]]);
            let total_usize = usize::from(total);
            if !(MSG_HEADER_LEN..=MAX_WIRE_FRAME_BYTES).contains(&total_usize) {
                return Err(FrameError::InvalidPlainSize(total));
            }
            if avail.len() < total_usize {
                return Ok(None);
            }
            let msg_type = avail[2];
            let sub_type = avail[3];
            let payload = avail[MSG_HEADER_LEN..total_usize].to_vec();
            self.read_pos += total_usize;
            self.compact_if_needed();
            return Ok(Some(WireMessage {
                msg_type,
                sub_type,
                payload,
            }));
        }

        let aes = self.aes.as_ref().ok_or(FrameError::AesDecryptFailed)?;
        if avail.len() < AES_ENVELOPE_HEADER_LEN {
            return Ok(None);
        }
        let enc_size = u16::from_le_bytes([avail[0], avail[1]]);
        let pad_bytes = avail[2];
        let enc_usize = usize::from(enc_size);
        if enc_usize <= AES_ENVELOPE_HEADER_LEN
            || enc_usize > MAX_WIRE_FRAME_BYTES
            || (enc_usize - AES_ENVELOPE_HEADER_LEN) % AES_BLOCK_SIZE != 0
        {
            return Err(FrameError::InvalidEncryptedSize(enc_size));
        }
        if usize::from(pad_bytes) >= AES_BLOCK_SIZE {
            return Err(FrameError::InvalidPadding(pad_bytes));
        }
        if avail.len() < enc_usize {
            return Ok(None);
        }

        let cipher = &avail[AES_ENVELOPE_HEADER_LEN..enc_usize];
        let plain = aes
            .decrypt_cbc_zero_iv(cipher)
            .ok_or(FrameError::AesDecryptFailed)?;
        let pad_usize = usize::from(pad_bytes);
        if plain.len() < pad_usize + MSG_HEADER_LEN {
            return Err(FrameError::DecryptedInnerSizeMismatch {
                inner: 0,
                available: plain.len().saturating_sub(pad_usize),
            });
        }
        let inner_avail = plain.len() - pad_usize;
        let inner_size = u16::from_le_bytes([plain[0], plain[1]]);
        let inner_usize = usize::from(inner_size);
        if inner_usize < MSG_HEADER_LEN || inner_usize > inner_avail {
            return Err(FrameError::DecryptedInnerSizeMismatch {
                inner: inner_size,
                available: inner_avail,
            });
        }

        let msg_type = plain[2];
        let sub_type = plain[3];
        let payload = plain[MSG_HEADER_LEN..inner_usize].to_vec();
        self.read_pos += enc_usize;
        self.compact_if_needed();
        Ok(Some(WireMessage {
            msg_type,
            sub_type,
            payload,
        }))
    }
}

/// Transforms raw 128-bit `master_key` / SpeedHack challenge key via `sub_896220` (`0x12AB34CC`).
#[inline]
pub fn calc_code_key(k: &[u32; 4]) -> [u32; 4] {
    let v1 = k[0]
        .wrapping_add(k[2])
        .wrapping_sub(k[1])
        .wrapping_sub(k[3])
        .wrapping_mul(CALC_CODE_KEY_MULT);
    [k[0] ^ v1, k[1] ^ v1, k[2] ^ v1, k[3] ^ v1]
}

/// Login `[21, 13]` session field obfuscation key (`(b + (plus + 1)) ^ ((xor + 3) & 0xFF)`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct LoginCryptKey {
    pub plus: u8,
    pub xor: u16,
}

impl LoginCryptKey {
    #[inline]
    pub fn encrypt_field(self, plain: &[u8; LOGIN_FIELD_LEN]) -> [u8; LOGIN_FIELD_LEN] {
        let add = self.plus.wrapping_add(1);
        let mask = ((u32::from(self.xor) + 3) & 0xFF) as u8;
        plain.map(|b| b.wrapping_add(add) ^ mask)
    }

    #[inline]
    pub fn decrypt_field(self, encrypted: &[u8; LOGIN_FIELD_LEN]) -> [u8; LOGIN_FIELD_LEN] {
        let add = self.plus.wrapping_add(1);
        let mask = ((u32::from(self.xor) + 3) & 0xFF) as u8;
        encrypted.map(|b| (b ^ mask).wrapping_sub(add))
    }
}

pub fn encode_login_plain_field(text: &str) -> [u8; LOGIN_FIELD_LEN] {
    let mut out = [0u8; LOGIN_FIELD_LEN];
    for (slot, unit) in out.iter_mut().zip(text.encode_utf16()) {
        *slot = if unit < 0x80 { unit as u8 } else { b'?' };
    }
    out
}

/// Native `sub_553EB0` movement payload obfuscation (`[4,1]`, `[4,2]`, `[4,19]`) using `[3,4]` `plusKey`/`xorKey`.
pub fn crypt_move_payload_in_place(bytes: &mut [u8], plus_key: u8, xor_key: u16, sub_type: u8) {
    let add_val = plus_key.wrapping_add(1).wrapping_add(23);
    let low_a4 = (xor_key.wrapping_add(u16::from(sub_type)) & 0xFF) as u8;
    let xor_val = low_a4.wrapping_add(32);
    for b in bytes {
        *b = b.wrapping_add(add_val) ^ xor_val;
    }
}

pub fn decrypt_move_payload_in_place(bytes: &mut [u8], plus_key: u8, xor_key: u16, sub_type: u8) {
    let add_val = plus_key.wrapping_add(1).wrapping_add(23);
    let low_a4 = (xor_key.wrapping_add(u16::from(sub_type)) & 0xFF) as u8;
    let xor_val = low_a4.wrapping_add(32);
    for b in bytes {
        *b = (*b ^ xor_val).wrapping_sub(add_val);
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn encrypted_frame_stream_handles_fragmented_tcp_chunks() {
        let client_aes = VcAes::native_client();
        let server_aes = VcAes::native_server();

        let f1 = encode_encrypted_frame(&client_aes, 1, 1, &[0xAA; 58]).unwrap();
        let f2 = encode_encrypted_frame(&client_aes, 4, 1, &[0x55; 26]).unwrap();

        let mut combined = Vec::new();
        combined.extend_from_slice(&f1);
        combined.extend_from_slice(&f2);

        let mut decoder = FrameStreamDecoder::new_encrypted(server_aes);
        for chunk in combined.chunks(7) {
            decoder.push_bytes(chunk).unwrap();
        }

        let m1 = decoder.next_message().unwrap().unwrap();
        assert_eq!(m1.msg_type, 1);
        assert_eq!(m1.sub_type, 1);
        assert_eq!(m1.payload, vec![0xAA; 58]);

        let m2 = decoder.next_message().unwrap().unwrap();
        assert_eq!(m2.msg_type, 4);
        assert_eq!(m2.sub_type, 1);
        assert_eq!(m2.payload, vec![0x55; 26]);

        assert!(decoder.next_message().unwrap().is_none());
    }

    #[test]
    fn calc_code_key_and_move_obfuscation_match_verified_vectors() {
        let raw: [u32; 4] = [0x1122_3344, 0x5566_7788, 0x99AA_BBCC, 0xDDEE_FF00];
        let v1 = raw[0]
            .wrapping_add(raw[2])
            .wrapping_sub(raw[1])
            .wrapping_sub(raw[3])
            .wrapping_mul(0x12AB_34CC);
        assert_eq!(
            calc_code_key(&raw),
            [raw[0] ^ v1, raw[1] ^ v1, raw[2] ^ v1, raw[3] ^ v1]
        );

        let mut move_buf = [1u8, 2, 3, 4, 250, 0, 127];
        let orig = move_buf;
        crypt_move_payload_in_place(&mut move_buf, 17, 0x1357, 1);
        assert_ne!(move_buf, orig);
        decrypt_move_payload_in_place(&mut move_buf, 17, 0x1357, 1);
        assert_eq!(move_buf, orig);
    }
}
