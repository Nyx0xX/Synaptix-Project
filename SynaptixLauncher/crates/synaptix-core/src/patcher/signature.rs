//! Detached ed25519 signature over the exact manifest bytes (R-B1). Verification happens
//! before the manifest is parsed or any file is touched.
use ed25519_dalek::{Signature, VerifyingKey};

use super::{hex, PatchError};

/// Verifies `signature` (64 raw bytes) over `manifest` with the launcher's embedded public key.
pub fn verify(manifest: &[u8], signature: &[u8], public_key: &[u8; 32]) -> Result<(), PatchError> {
    let key = VerifyingKey::from_bytes(public_key).map_err(|_| PatchError::Signature)?;
    let sig = Signature::from_slice(signature).map_err(|_| PatchError::Signature)?;
    key.verify_strict(manifest, &sig).map_err(|_| PatchError::Signature)
}

/// Same as [`verify`] with the signature and key as hex text (the `.sig` file format).
pub fn verify_hex(manifest: &[u8], signature_hex: &str, public_key_hex: &str) -> Result<(), PatchError> {
    let sig = hex::decode::<64>(signature_hex).ok_or(PatchError::Signature)?;
    let key = hex::decode::<32>(public_key_hex).ok_or(PatchError::Signature)?;
    verify(manifest, &sig, &key)
}

#[cfg(test)]
mod tests {
    use super::*;
    use ed25519_dalek::{Signer, SigningKey};

    fn signer(seed: u8) -> SigningKey {
        SigningKey::from_bytes(&[seed; 32])
    }

    fn hex_of(bytes: &[u8]) -> String {
        bytes.iter().map(|b| format!("{b:02x}")).collect()
    }

    #[test]
    fn valid_signature_passes() {
        let sk = signer(7);
        let msg = br#"{"schema":2,"files":[]}"#;
        let sig = sk.sign(msg).to_bytes();
        assert!(verify(msg, &sig, &sk.verifying_key().to_bytes()).is_ok());
    }

    #[test]
    fn tampered_manifest_fails() {
        let sk = signer(7);
        let sig = sk.sign(b"original").to_bytes();
        assert!(verify(b"originaL", &sig, &sk.verifying_key().to_bytes()).is_err());
    }

    #[test]
    fn wrong_key_fails() {
        let sig = signer(7).sign(b"m").to_bytes();
        assert!(verify(b"m", &sig, &signer(8).verifying_key().to_bytes()).is_err());
    }

    #[test]
    fn malformed_signature_fails() {
        let key = signer(7).verifying_key().to_bytes();
        assert!(verify(b"m", &[0u8; 10], &key).is_err());
        assert!(verify(b"m", &[0u8; 64], &key).is_err());
    }

    #[test]
    fn hex_form_round_trips_and_rejects_garbage() {
        let sk = signer(3);
        let sig = hex_of(&sk.sign(b"m").to_bytes());
        let key = hex_of(&sk.verifying_key().to_bytes());
        assert!(verify_hex(b"m", &sig, &key).is_ok());
        assert!(verify_hex(b"m", "zz", &key).is_err());
        assert!(verify_hex(b"m", &sig, "00").is_err());
    }
}
