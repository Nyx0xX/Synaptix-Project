//! RFC 6238 TOTP (HMAC-SHA1, 6 digits, 30-second step), RFC 4648 Base32,
//! 6-digit email OTPs, backup recovery codes, and SHA-256 token digests.

use hmac::{Hmac, Mac};
use rand::RngCore;
use sha1::Sha1;
use sha2::{Digest, Sha256};

use crate::constant_time_eq;

type HmacSha1 = Hmac<Sha1>;

const BASE32_ALPHABET: &[u8; 32] = b"ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";

pub fn base32_encode(data: &[u8]) -> String {
    if data.is_empty() {
        return String::new();
    }
    let mut out = String::with_capacity((data.len() * 8).div_ceil(5));
    let mut buf: u32 = 0;
    let mut bits: u8 = 0;
    for &b in data {
        buf = (buf << 8) | u32::from(b);
        bits += 8;
        while bits >= 5 {
            bits -= 5;
            let idx = ((buf >> bits) & 0x1F) as usize;
            out.push(BASE32_ALPHABET[idx] as char);
        }
    }
    if bits > 0 {
        let idx = ((buf << (5 - bits)) & 0x1F) as usize;
        out.push(BASE32_ALPHABET[idx] as char);
    }
    out
}

pub fn base32_decode(s: &str) -> Option<Vec<u8>> {
    let mut out = Vec::with_capacity((s.len() * 5) / 8);
    let mut buf: u32 = 0;
    let mut bits: u8 = 0;
    for b in s.bytes() {
        if b == b'=' || b.is_ascii_whitespace() || b == b'-' {
            continue;
        }
        let val = match b.to_ascii_uppercase() {
            b'A'..=b'Z' => b - b'A',
            b'2'..=b'7' => 26 + (b - b'2'),
            _ => return None,
        };
        buf = (buf << 5) | u32::from(val);
        bits += 5;
        if bits >= 8 {
            bits -= 8;
            out.push(((buf >> bits) & 0xFF) as u8);
        }
    }
    Some(out)
}

pub fn generate_totp_secret() -> String {
    let mut raw = [0u8; 20];
    rand::thread_rng().fill_bytes(&mut raw);
    base32_encode(&raw)
}

pub fn totp_code_for_step(secret: &[u8], counter: u64) -> Option<String> {
    let mut mac = HmacSha1::new_from_slice(secret).ok()?;
    mac.update(&counter.to_be_bytes());
    let hash = mac.finalize().into_bytes();
    let offset = (hash[19] & 0x0F) as usize;
    let bin_code = ((u32::from(hash[offset]) & 0x7F) << 24)
        | (u32::from(hash[offset + 1]) << 16)
        | (u32::from(hash[offset + 2]) << 8)
        | u32::from(hash[offset + 3]);
    let otp = bin_code % 1_000_000;
    Some(format!("{otp:06}"))
}

pub fn totp_code(secret_b32: &str, unix_secs: u64) -> Option<String> {
    let secret = base32_decode(secret_b32)?;
    totp_code_for_step(&secret, unix_secs / 30)
}

pub fn verify_totp(secret_b32: &str, code: &str, unix_secs: u64, skew: i64) -> bool {
    verify_totp_step(secret_b32, code, unix_secs, skew).is_some()
}

/// Like [`verify_totp`], but returns the 30-second step the code belongs to so the
/// caller can reject a second use of the same code.
pub fn verify_totp_step(secret_b32: &str, code: &str, unix_secs: u64, skew: i64) -> Option<u64> {
    let trimmed = code.trim();
    if trimmed.len() != 6 || !trimmed.bytes().all(|b| b.is_ascii_digit()) {
        return None;
    }
    let secret = base32_decode(secret_b32)?;
    let step = (unix_secs / 30) as i64;
    let mut matched = None;
    for offset in -skew..=skew {
        let candidate_step = step + offset;
        if candidate_step < 0 {
            continue;
        }
        if let Some(expected) = totp_code_for_step(&secret, candidate_step as u64) {
            if constant_time_eq(expected.as_bytes(), trimmed.as_bytes()) {
                matched = Some(candidate_step as u64);
            }
        }
    }
    matched
}

pub fn otpauth_uri(issuer: &str, account_id: &str, secret_b32: &str) -> String {
    let enc_issuer = url_encode_simple(issuer);
    let enc_acct = url_encode_simple(account_id);
    format!(
        "otpauth://totp/{enc_issuer}:{enc_acct}?secret={secret_b32}&issuer={enc_issuer}&algorithm=SHA1&digits=6&period=30"
    )
}

fn url_encode_simple(s: &str) -> String {
    let mut out = String::with_capacity(s.len());
    for b in s.bytes() {
        if b.is_ascii_alphanumeric() || matches!(b, b'-' | b'_' | b'.' | b'~') {
            out.push(b as char);
        } else {
            out.push_str(&format!("%{b:02X}"));
        }
    }
    out
}

pub fn generate_otp_6digit() -> String {
    let n = rand::thread_rng().next_u32() % 1_000_000;
    format!("{n:06}")
}

pub fn generate_backup_codes(count: usize) -> Vec<String> {
    const CHARSET: &[u8] = b"ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    let mut rng = rand::thread_rng();
    (0..count)
        .map(|_| {
            let mut s = String::with_capacity(9);
            for i in 0..8 {
                if i == 4 {
                    s.push('-');
                }
                let idx = (rng.next_u32() as usize) % CHARSET.len();
                s.push(CHARSET[idx] as char);
            }
            s
        })
        .collect()
}

pub fn sha256_hex(raw: &str) -> String {
    let mut hasher = Sha256::new();
    hasher.update(raw.as_bytes());
    hex::encode(hasher.finalize())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn rfc6238_sha1_vector_matches() {
        // RFC 6238 Appendix B test secret: "12345678901234567890"
        let b32 = base32_encode(b"12345678901234567890");
        assert_eq!(totp_code(&b32, 59).as_deref(), Some("287082"));
        assert!(verify_totp(&b32, "287082", 59, 1));
        assert!(verify_totp(&b32, "287082", 89, 1));
        assert!(!verify_totp(&b32, "000000", 59, 1));
    }

    #[test]
    fn backup_codes_and_otp_format() {
        let codes = generate_backup_codes(8);
        assert_eq!(codes.len(), 8);
        assert!(codes.iter().all(|c| c.len() == 9 && c.as_bytes()[4] == b'-'));
        let otp = generate_otp_6digit();
        assert_eq!(otp.len(), 6);
        assert!(otp.bytes().all(|b| b.is_ascii_digit()));
        assert_eq!(sha256_hex("123456").len(), 64);
    }
}
