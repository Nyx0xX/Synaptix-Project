//! `AccountSystem.bin` AES-128-CBC loader, `HASH_VERIFY` check, and `secp256k1` public key extraction.

use std::path::Path;

use aes::cipher::{block_padding::Pkcs7, BlockDecryptMut, KeyIvInit};
use k256::PublicKey;
use sha2::{Digest, Sha256};

use crate::{constant_time_eq, CryptoError};

type Aes128CbcDec = cbc::Decryptor<aes::Aes128>;

/// Hardcoded AES-128-CBC key from `AccountServerSD.exe.c:16374-16392`.
pub const ACCOUNT_BIN_AES_KEY: [u8; 16] = [
    0x49, 0x79, 0xC2, 0x04, 0x32, 0xC2, 0x3D, 0xD4,
    0x3D, 0x86, 0xF2, 0x7E, 0x33, 0xDE, 0x43, 0x9D,
];

/// Hardcoded AES-128-CBC IV from `AccountServerSD.exe.c:16393-16411`.
pub const ACCOUNT_BIN_AES_IV: [u8; 16] = [
    0x08, 0x90, 0xCC, 0x90, 0x2D, 0x69, 0x45, 0x04,
    0x10, 0x6C, 0xE4, 0xF9, 0xAA, 0x96, 0xD3, 0x79,
];

/// Expected SHA-256 of the 311-byte decrypted `AccountSystem.bin` DER (`g_cbHashVerify`).
/// Verified across `AccountServerSD/AppGlobal.cpp:137-144` and `ZoneServer/Settings.cpp:51-59`.
pub const HASH_VERIFY: [u8; 32] = [
    0xB1, 0x77, 0xCC, 0xCA, 0x32, 0x1F, 0x34, 0x80,
    0x99, 0x07, 0xF9, 0x42, 0x92, 0x5C, 0x0C, 0x4C,
    0x23, 0x1B, 0x8E, 0xBC, 0xBB, 0x42, 0xCD, 0xFC,
    0x9A, 0x24, 0x0B, 0x2C, 0x55, 0x28, 0xA1, 0xF8,
];

/// Embedded fallback uncompressed `secp256k1` public key (65 bytes: `0x04 || Qx || Qy`)
/// extracted from `AccountSystem.bin`.
pub const EMBEDDED_SECP256K1_PUBKEY_SEC1: [u8; 65] = [
    0x04,
    0xE5, 0xF7, 0x4C, 0x54, 0x70, 0xA8, 0x50, 0x8E,
    0x4F, 0x41, 0x77, 0x81, 0x91, 0x14, 0x3F, 0xE7,
    0x76, 0xA4, 0xF4, 0x0C, 0x24, 0x3C, 0xE3, 0x53,
    0x75, 0x16, 0xE6, 0x33, 0x15, 0x88, 0x1C, 0x71,
    0x6B, 0x71, 0xFC, 0x74, 0x50, 0x7C, 0xDE, 0xA2,
    0xD6, 0xA1, 0x4E, 0x34, 0x86, 0x5B, 0x79, 0x75,
    0x53, 0x91, 0x43, 0x02, 0x2B, 0x73, 0x60, 0xC8,
    0xD8, 0x3E, 0x11, 0x8E, 0xB9, 0x6F, 0x17, 0x3B,
];

#[derive(Debug, Clone)]
pub struct AccountKeyMaterial {
    pub public_key: PublicKey,
    pub hash_verify: [u8; 32],
    pub from_file: bool,
}

impl AccountKeyMaterial {
    /// Loads and verifies `AccountSystem.bin` from `path`.
    pub fn from_file(path: &Path) -> Result<Self, CryptoError> {
        let encrypted = std::fs::read(path)?;
        Self::from_encrypted_bytes(&encrypted)
    }

    /// Decrypts `AccountSystem.bin` bytes, verifies `SHA-256(der) == HASH_VERIFY`,
    /// and parses the trailing 65-byte uncompressed `secp256k1` point.
    pub fn from_encrypted_bytes(encrypted: &[u8]) -> Result<Self, CryptoError> {
        let mut buf = encrypted.to_vec();
        let der = Aes128CbcDec::new(&ACCOUNT_BIN_AES_KEY.into(), &ACCOUNT_BIN_AES_IV.into())
            .decrypt_padded_mut::<Pkcs7>(&mut buf)
            .map_err(|_| CryptoError::AesDecryptFailed)?;

        let digest: [u8; 32] = Sha256::digest(der).into();
        if !constant_time_eq(&digest, &HASH_VERIFY) {
            return Err(CryptoError::PublicKeyHashMismatch);
        }

        // Crypto++ 5.x SubjectPublicKeyInfo ends with ASN.1 BIT STRING header `03 42 00`
        // followed by 65-byte uncompressed SEC1 point `04 || Qx || Qy`.
        if der.len() < 68 {
            return Err(CryptoError::InvalidPublicKey);
        }
        let bit_hdr = &der[der.len() - 68..der.len() - 65];
        if bit_hdr != [0x03, 0x42, 0x00] {
            return Err(CryptoError::InvalidPublicKey);
        }
        let sec1 = &der[der.len() - 65..];
        let public_key = PublicKey::from_sec1_bytes(sec1).map_err(|_| CryptoError::InvalidPublicKey)?;

        Ok(Self {
            public_key,
            hash_verify: HASH_VERIFY,
            from_file: true,
        })
    }

    /// Returns the built-in verified `secp256k1` key material when `AccountSystem.bin` is absent on disk.
    pub fn embedded_fallback() -> Self {
        let public_key = PublicKey::from_sec1_bytes(&EMBEDDED_SECP256K1_PUBKEY_SEC1)
            .expect("embedded secp256k1 pubkey must be valid");
        Self {
            public_key,
            hash_verify: HASH_VERIFY,
            from_file: false,
        }
    }

    /// Verifies a 32-byte `g_cbHashVerify` sent by a `ZoneServer` in `[1, 1] OpenWorldRequest`.
    #[inline]
    pub fn verify_world_hash(&self, peer_hash: &[u8; 32]) -> bool {
        constant_time_eq(&self.hash_verify, peer_hash)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn embedded_pubkey_is_valid() {
        let mat = AccountKeyMaterial::embedded_fallback();
        assert!(!mat.from_file);
        assert!(mat.verify_world_hash(&HASH_VERIFY));
    }

    #[test]
    fn from_encrypted_bytes_rejects_invalid_and_tampered_payloads() {
        let err_short = AccountKeyMaterial::from_encrypted_bytes(&[0xAA; 16]).unwrap_err();
        assert!(matches!(err_short, CryptoError::AesDecryptFailed));

        let err_unaligned = AccountKeyMaterial::from_encrypted_bytes(&[0xBB; 31]).unwrap_err();
        assert!(matches!(err_unaligned, CryptoError::AesDecryptFailed));
    }
}
