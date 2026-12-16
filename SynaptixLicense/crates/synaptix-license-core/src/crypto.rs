//! Cryptographic primitives, canonical LF serialization, key generation, and leak checks.
//!
//! All library functions avoid panicking so this crate is safe under `panic = "abort"`.

use ed25519_dalek::{Signature, Signer, SigningKey, VerifyingKey};
use serde::Serialize;
use sha2::{Digest, Sha256};
use thiserror::Error;
use zeroize::Zeroize;

use crate::HASH_DOMAIN;

const HEX_LOWER: &[u8; 16] = b"0123456789abcdef";
const STUDIO_KEY_CHARSET: &[u8; 32] = b"ABCDEFGHJKLMNPQRSTUVWXYZ23456789";

/// Errors returned by cryptographic and serialization utilities.
#[derive(Debug, Error)]
pub enum CryptoError {
    /// Hex string length did not match the expected byte count.
    #[error("invalid hex length: expected {expected_chars} hex characters, found {actual_chars}")]
    InvalidHexLength {
        expected_chars: usize,
        actual_chars: usize,
    },

    /// Hex string contained a non-hexadecimal byte.
    #[error("invalid hex character at byte index {index}")]
    InvalidHexChar { index: usize },

    /// The decoded 32-byte value was not a valid Ed25519 public key.
    #[error("invalid Ed25519 public key")]
    InvalidPublicKey,

    /// The Ed25519 signature did not verify against the exact payload bytes.
    #[error("Ed25519 signature verification failed")]
    SignatureVerificationFailed,

    /// OS CSPRNG failed to produce random bytes.
    #[error("random byte generation failed: {0}")]
    RandomGenerationFailed(String),

    /// JSON serialization failed.
    #[error("JSON serialization failed: {0}")]
    JsonSerializationFailed(#[from] serde_json::Error),

    /// Salt length must be at least 1 byte.
    #[error("salt byte length must be greater than zero")]
    InvalidSaltLength,
}

/// Encodes `bytes` as a lowercase hexadecimal string.
pub fn encode_hex(bytes: &[u8]) -> String {
    let mut out = String::with_capacity(bytes.len().saturating_mul(2));
    for &b in bytes {
        out.push(HEX_LOWER[(b >> 4) as usize] as char);
        out.push(HEX_LOWER[(b & 0x0f) as usize] as char);
    }
    out
}

fn hex_nibble(byte: u8) -> Option<u8> {
    match byte {
        b'0'..=b'9' => Some(byte - b'0'),
        b'a'..=b'f' => Some(byte - b'a' + 10),
        b'A'..=b'F' => Some(byte - b'A' + 10),
        _ => None,
    }
}

/// Decodes a hexadecimal string (leading/trailing ASCII whitespace trimmed) into a fixed-size byte array.
pub fn decode_hex<const N: usize>(input: &str) -> Result<[u8; N], CryptoError> {
    let trimmed = input.trim();
    let expected_chars = N.saturating_mul(2);
    let raw = trimmed.as_bytes();
    if raw.len() != expected_chars {
        return Err(CryptoError::InvalidHexLength {
            expected_chars,
            actual_chars: raw.len(),
        });
    }

    let mut out = [0u8; N];
    for (i, slot) in out.iter_mut().enumerate() {
        let hi_idx = i * 2;
        let lo_idx = hi_idx + 1;
        let hi = hex_nibble(raw[hi_idx]).ok_or(CryptoError::InvalidHexChar { index: hi_idx })?;
        let lo = hex_nibble(raw[lo_idx]).ok_or(CryptoError::InvalidHexChar { index: lo_idx })?;
        *slot = (hi << 4) | lo;
    }
    Ok(out)
}

/// Canonicalizes a license key or HWID prior to salted hashing (`trim().to_ascii_uppercase()`).
pub fn normalize_value(value: &str) -> String {
    value.trim().to_ascii_uppercase()
}

/// Computes `hex_lower(SHA256("SYNAPTIX-LIC-V1|" + salt + "|" + normalize_value(value)))`.
pub fn salted_hash(salt: &str, value: &str) -> String {
    let normalized = normalize_value(value);
    let mut hasher = Sha256::new();
    hasher.update(HASH_DOMAIN.as_bytes());
    hasher.update(b"|");
    hasher.update(salt.as_bytes());
    hasher.update(b"|");
    hasher.update(normalized.as_bytes());
    let digest = hasher.finalize();
    encode_hex(&digest)
}

/// Constant-time string equality comparison for fixed-length hex digests and secrets.
pub fn constant_time_eq(a: &str, b: &str) -> bool {
    let ab = a.as_bytes();
    let bb = b.as_bytes();
    if ab.len() != bb.len() {
        return false;
    }
    let mut diff: u8 = 0;
    for (&x, &y) in ab.iter().zip(bb.iter()) {
        diff |= x ^ y;
    }
    std::hint::black_box(diff) == 0
}

/// Verifies a detached lowercase-hex Ed25519 signature over the **exact raw bytes** of `raw_json`.
///
/// Uses strict Ed25519 verification (`verify_strict`) to reject malleable or small-order signatures.
pub fn verify_detached_signature(
    raw_json: &[u8],
    sig_hex: &str,
    pubkey_hex: &str,
) -> Result<(), CryptoError> {
    let sig_bytes = decode_hex::<64>(sig_hex)?;
    let pubkey_bytes = decode_hex::<32>(pubkey_hex)?;
    let verifying_key =
        VerifyingKey::from_bytes(&pubkey_bytes).map_err(|_| CryptoError::InvalidPublicKey)?;
    let signature = Signature::from_bytes(&sig_bytes);
    verifying_key
        .verify_strict(raw_json, &signature)
        .map_err(|_| CryptoError::SignatureVerificationFailed)
}

/// Signs the exact raw bytes `raw_json` using a 64-hex (32-byte) Ed25519 secret seed,
/// returning a lowercase 128-hex detached signature string.
pub fn sign_bytes(raw_json: &[u8], secret_seed_hex: &str) -> Result<String, CryptoError> {
    let mut seed = decode_hex::<32>(secret_seed_hex)?;
    let signing_key = SigningKey::from_bytes(&seed);
    seed.zeroize();
    let signature = signing_key.sign(raw_json);
    Ok(encode_hex(&signature.to_bytes()))
}

/// Derives the lowercase 64-hex Ed25519 public key from a 64-hex (32-byte) secret seed.
pub fn public_key_from_seed_hex(secret_seed_hex: &str) -> Result<String, CryptoError> {
    let mut seed = decode_hex::<32>(secret_seed_hex)?;
    let signing_key = SigningKey::from_bytes(&seed);
    seed.zeroize();
    let pubkey_bytes = signing_key.verifying_key().to_bytes();
    Ok(encode_hex(&pubkey_bytes))
}

/// Generates a fresh Ed25519 master signing keypair from the OS CSPRNG.
///
/// Returns `(secret_seed_hex, pubkey_hex)` where both are 64 lowercase hex characters.
pub fn generate_seed_hex() -> Result<(String, String), CryptoError> {
    let mut seed = [0u8; 32];
    getrandom::fill(&mut seed).map_err(|e| CryptoError::RandomGenerationFailed(e.to_string()))?;
    let signing_key = SigningKey::from_bytes(&seed);
    let seed_hex = encode_hex(&seed);
    seed.zeroize();
    let pubkey_hex = encode_hex(&signing_key.verifying_key().to_bytes());
    Ok((seed_hex, pubkey_hex))
}

/// Generates `byte_len` cryptographically random bytes encoded as lowercase hex (`byte_len * 2` chars).
pub fn generate_random_salt_hex(byte_len: usize) -> Result<String, CryptoError> {
    if byte_len == 0 {
        return Err(CryptoError::InvalidSaltLength);
    }
    let mut buf = vec![0u8; byte_len];
    getrandom::fill(&mut buf).map_err(|e| CryptoError::RandomGenerationFailed(e.to_string()))?;
    Ok(encode_hex(&buf))
}

/// Generates a Studio license key formatted as `SYN-XXXX-XXXX-XXXX-XXXX` using the
/// unambiguous 32-character uppercase alphabet `ABCDEFGHJKLMNPQRSTUVWXYZ23456789`.
pub fn generate_studio_key() -> Result<String, CryptoError> {
    let mut random_bytes = [0u8; 16];
    getrandom::fill(&mut random_bytes)
        .map_err(|e| CryptoError::RandomGenerationFailed(e.to_string()))?;

    let mut out = String::with_capacity(23);
    out.push_str("SYN");
    for (idx, &byte) in random_bytes.iter().enumerate() {
        if idx % 4 == 0 {
            out.push('-');
        }
        let ch = STUDIO_KEY_CHARSET[(byte & 0x1f) as usize] as char;
        out.push(ch);
    }
    random_bytes.zeroize();
    Ok(out)
}

/// Serializes `value` as canonical pretty-printed UTF-8 JSON with LF (`\n`) line endings
/// and a single trailing `\n` byte.
pub fn to_canonical_lf_json<T: Serialize>(value: &T) -> Result<Vec<u8>, CryptoError> {
    let pretty = serde_json::to_string_pretty(value)?;
    let mut normalized = pretty.replace("\r\n", "\n").replace('\r', "\n");
    if !normalized.ends_with('\n') {
        normalized.push('\n');
    }
    Ok(normalized.into_bytes())
}

/// Scans serialized JSON text for accidental plaintext secret leaks before publishing.
///
/// Flags:
/// - Raw Studio license keys matching `SYN-XXXX-XXXX-XXXX-XXXX`
/// - GitHub personal access tokens (`ghp_`, `github_pat_`, `gho_`, `ghu_`, `ghs_`, `ghr_`)
/// - PEM private key headers (`-----BEGIN ... PRIVATE KEY`)
/// - Forbidden plaintext secret/HWID JSON property names (`"license_key"`, `"raw_hwid"`,
///   `"server_hwids"`, `"private_key"`, `"secret_seed"`)
pub fn check_plaintext_leaks(json_text: &str) -> Vec<String> {
    let mut findings = Vec::new();

    if contains_raw_studio_key(json_text) {
        findings.push(
            "detected raw Studio license key pattern (SYN-XXXX-XXXX-XXXX-XXXX) in published JSON"
                .to_string(),
        );
    }

    for prefix in ["ghp_", "github_pat_", "gho_", "ghu_", "ghs_", "ghr_"] {
        if json_text.contains(prefix) {
            findings.push(format!(
                "detected potential GitHub token prefix '{prefix}' in published JSON"
            ));
        }
    }

    if json_text.contains("PRIVATE KEY") && json_text.contains("-----BEGIN") {
        findings.push("detected PEM private key material in published JSON".to_string());
    }

    for field in [
        "\"license_key\"",
        "\"raw_hwid\"",
        "\"server_hwids\"",
        "\"private_key\"",
        "\"secret_seed\"",
    ] {
        if json_text.contains(field) {
            findings.push(format!(
                "detected forbidden plaintext field {field} in published JSON"
            ));
        }
    }

    findings
}

fn contains_raw_studio_key(text: &str) -> bool {
    let bytes = text.as_bytes();
    // Pattern length: "SYN-XXXX-XXXX-XXXX-XXXX" = 23 ASCII bytes.
    if bytes.len() < 23 {
        return false;
    }
    for start in 0..=(bytes.len() - 23) {
        let slice = &bytes[start..start + 23];
        if !slice[0..3].eq_ignore_ascii_case(b"SYN") {
            continue;
        }
        if slice[3] != b'-' || slice[8] != b'-' || slice[13] != b'-' || slice[18] != b'-' {
            continue;
        }
        let groups_valid = [
            &slice[4..8],
            &slice[9..13],
            &slice[14..18],
            &slice[19..23],
        ]
        .iter()
        .all(|group| group.iter().all(|b| b.is_ascii_alphanumeric()));

        if groups_valid {
            return true;
        }
    }
    false
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn hex_roundtrip_and_invalid_inputs() {
        let bytes = [0x00, 0x0a, 0x7f, 0xff];
        let hex = encode_hex(&bytes);
        assert_eq!(hex, "000a7fff");
        assert_eq!(decode_hex::<4>("  000A7FFF\n").unwrap(), bytes);
        assert!(matches!(
            decode_hex::<4>("000a"),
            Err(CryptoError::InvalidHexLength {
                expected_chars: 8,
                actual_chars: 4
            })
        ));
        assert!(matches!(
            decode_hex::<4>("000a7fgf"),
            Err(CryptoError::InvalidHexChar { index: 6 })
        ));
    }

    #[test]
    fn salted_hash_is_deterministic_normalized_and_non_reversible() {
        let salt = "a1b2c3d4e5f60718";
        let raw_key = "syn-ab23-cd45-ef67-gh89";
        let h1 = salted_hash(salt, raw_key);
        let h2 = salted_hash(salt, "  SYN-AB23-CD45-EF67-GH89 \t\n");
        let h_other_salt = salted_hash("ffffffffffffffff", raw_key);

        assert_eq!(h1.len(), 64);
        assert_eq!(h1, h2);
        assert_ne!(h1, h_other_salt);
        assert!(!h1.contains("SYN"));
        assert!(!h1.contains("AB23"));
        assert!(constant_time_eq(&h1, &h2));
        assert!(!constant_time_eq(&h1, &h_other_salt));
        assert!(!constant_time_eq(&h1, "short"));
    }

    #[test]
    fn ed25519_sign_verify_tamper_and_wrong_pubkey() {
        let (seed_a, pub_a) = generate_seed_hex().unwrap();
        let (_seed_b, pub_b) = generate_seed_hex().unwrap();
        assert_eq!(public_key_from_seed_hex(&seed_a).unwrap(), pub_a);

        let payload = br#"{"schema":1,"revision":1}"#;
        let sig = sign_bytes(payload, &seed_a).unwrap();
        assert_eq!(sig.len(), 128);

        assert!(verify_detached_signature(payload, &sig, &pub_a).is_ok());

        let tampered = br#"{"schema":1,"revision":2}"#;
        assert!(matches!(
            verify_detached_signature(tampered, &sig, &pub_a),
            Err(CryptoError::SignatureVerificationFailed)
        ));

        assert!(matches!(
            verify_detached_signature(payload, &sig, &pub_b),
            Err(CryptoError::SignatureVerificationFailed)
        ));
    }

    #[test]
    fn generate_studio_key_and_salt_format() {
        let key = generate_studio_key().unwrap();
        assert_eq!(key.len(), 23);
        assert!(key.starts_with("SYN-"));
        let parts: Vec<&str> = key.split('-').collect();
        assert_eq!(parts.len(), 5);
        for part in &parts[1..] {
            assert_eq!(part.len(), 4);
            assert!(part
                .bytes()
                .all(|b| STUDIO_KEY_CHARSET.contains(&b)));
        }

        let salt = generate_random_salt_hex(16).unwrap();
        assert_eq!(salt.len(), 32);
        assert!(generate_random_salt_hex(0).is_err());
    }

    #[test]
    fn canonical_lf_json_has_no_crlf_and_ends_with_lf() {
        #[derive(Serialize)]
        struct Sample {
            a: u32,
            b: &'static str,
        }
        let bytes = to_canonical_lf_json(&Sample { a: 1, b: "ok" }).unwrap();
        assert!(!bytes.contains(&b'\r'));
        assert_eq!(bytes.last(), Some(&b'\n'));
    }

    #[test]
    fn plaintext_leak_scanner_flags_keys_pats_and_clean_json_passes() {
        let clean = r#"{"schema":1,"key_hash":"0123456789abcdef","hwid_hash":"fedcba9876543210"}"#;
        assert!(check_plaintext_leaks(clean).is_empty());

        let leaked_key = r#"{"label":"SYN-ABCD-EFGH-JKLM-2345"}"#;
        assert!(!check_plaintext_leaks(leaked_key).is_empty());

        let leaked_pat = r#"{"message":"ghp_1234567890abcdef"}"#;
        assert!(!check_plaintext_leaks(leaked_pat).is_empty());

        let leaked_fine_pat = r#"{"message":"github_pat_11ABC"}"#;
        assert!(!check_plaintext_leaks(leaked_fine_pat).is_empty());

        let leaked_field = r#"{"server_hwids":["MB-1234"]}"#;
        assert!(!check_plaintext_leaks(leaked_field).is_empty());
    }
}
