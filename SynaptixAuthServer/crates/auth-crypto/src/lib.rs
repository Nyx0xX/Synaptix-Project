//! Pure-Rust cryptographic primitives for `Synaptix-AuthServer`.
//!
//! Covers:
//! - RF Online Login `CryptKey` (`[21, 13]` / `[21, 3]`) field obfuscation
//! - World handover `CalcCodeKey` (`0x12AB34CC`) and CSPRNG master key generation
//! - `AccountSystem.bin` AES-128-CBC decryption, SHA-256 `HASH_VERIFY` check, and `secp256k1` public key extraction
//! - Crypto++ 5.x wire-compatible `ECIES<secp256k1>` (`NoCofactorMultiplication`, `DHAES_MODE = false`)
//! - Ed25519 detached signing for `Synaptix Launcher` `remote.json` + `.sig`

pub mod account_key;
pub mod code_key;
pub mod crypt_key;
pub mod ecies;
pub mod ed25519_sign;
pub mod password;
pub mod totp;

use subtle::ConstantTimeEq;
use thiserror::Error;

#[derive(Debug, Error)]
pub enum CryptoError {
    #[error("AES decryption or PKCS#7 padding failed")]
    AesDecryptFailed,
    #[error("AccountSystem.bin public key SHA-256 did not match HASH_VERIFY")]
    PublicKeyHashMismatch,
    #[error("Invalid DER / SEC1 secp256k1 public key encoding")]
    InvalidPublicKey,
    #[error("Invalid ECIES ciphertext length or HMAC-SHA1 tag")]
    InvalidCiphertext,
    #[error("Invalid Ed25519 key or signature")]
    InvalidEd25519,
    #[error("Argon2id password hashing failed")]
    PasswordHash,
    #[error("I/O error: {0}")]
    Io(#[from] std::io::Error),
}

/// Constant-time equality comparison for secrets, digests, and keys.
#[inline]
pub fn constant_time_eq(a: &[u8], b: &[u8]) -> bool {
    if a.len() != b.len() {
        return false;
    }
    a.ct_eq(b).into()
}
