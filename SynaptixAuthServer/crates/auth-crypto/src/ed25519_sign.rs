//! Ed25519 detached keygen & signing compatible with `Synaptix Launcher` (`remote.json` + `.sig`).

use ed25519_dalek::{Signature, Signer, SigningKey, VerifyingKey};
use rand::RngCore;
use zeroize::Zeroize;

use crate::CryptoError;

/// Generates a fresh random 32-byte Ed25519 secret seed and returns `(secret_hex_64, public_hex_64)`.
pub fn generate_keypair_hex() -> (String, String) {
    let mut seed = [0u8; 32];
    rand::rngs::OsRng.fill_bytes(&mut seed);
    let sk = SigningKey::from_bytes(&seed);
    let pk_hex = hex::encode(sk.verifying_key().to_bytes());
    let sk_hex = hex::encode(seed);
    seed.zeroize();
    (sk_hex, pk_hex)
}

/// Derives the 64-char lowercase hex public key from a 64-char hex secret seed.
pub fn public_key_hex_from_secret_hex(secret_hex: &str) -> Result<String, CryptoError> {
    let seed = decode_32(secret_hex)?;
    let sk = SigningKey::from_bytes(&seed);
    Ok(hex::encode(sk.verifying_key().to_bytes()))
}

/// Signs `payload` with `secret_hex` and returns the 128-char lowercase hex Ed25519 signature.
pub fn sign_hex(secret_hex: &str, payload: &[u8]) -> Result<String, CryptoError> {
    let seed = decode_32(secret_hex)?;
    let sk = SigningKey::from_bytes(&seed);
    let sig = sk.sign(payload);
    Ok(hex::encode(sig.to_bytes()))
}

/// Strictly verifies a 128-char hex Ed25519 signature against a 64-char hex public key.
pub fn verify_hex(payload: &[u8], signature_hex: &str, public_key_hex: &str) -> Result<(), CryptoError> {
    let pk_bytes = decode_32(public_key_hex)?;
    let sig_bytes = decode_64(signature_hex)?;
    let vk = VerifyingKey::from_bytes(&pk_bytes).map_err(|_| CryptoError::InvalidEd25519)?;
    let sig = Signature::from_slice(&sig_bytes).map_err(|_| CryptoError::InvalidEd25519)?;
    vk.verify_strict(payload, &sig)
        .map_err(|_| CryptoError::InvalidEd25519)
}

fn decode_32(s: &str) -> Result<[u8; 32], CryptoError> {
    let bytes = hex::decode(s.trim()).map_err(|_| CryptoError::InvalidEd25519)?;
    bytes
        .try_into()
        .map_err(|_| CryptoError::InvalidEd25519)
}

fn decode_64(s: &str) -> Result<[u8; 64], CryptoError> {
    let bytes = hex::decode(s.trim()).map_err(|_| CryptoError::InvalidEd25519)?;
    bytes
        .try_into()
        .map_err(|_| CryptoError::InvalidEd25519)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn ed25519_sign_and_verify_round_trip() {
        let (sk, pk) = generate_keypair_hex();
        assert_eq!(sk.len(), 64);
        assert_eq!(pk.len(), 64);
        let doc = br#"{"theme":"ether-of-heaven","gates":[]}"#;
        let sig = sign_hex(&sk, doc).unwrap();
        assert_eq!(sig.len(), 128);
        assert!(verify_hex(doc, &sig, &pk).is_ok());
        assert!(verify_hex(b"tampered", &sig, &pk).is_err());
    }
}
