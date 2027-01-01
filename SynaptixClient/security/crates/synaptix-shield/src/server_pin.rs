//! Phase S3 — Ed25519 Server Identity Pinning (Anti-Client-Hijack).
//!
//! Stops rival RF Online private server operators from hex-editing our 4K Godot client
//! (`ReforgedFaithOnline.exe` / `DefaultSet.tmp`) to point at their own unofficial ZoneServer.
//!
//! Protocol:
//! 1. Client generates a fresh 32-byte random `client_nonce`.
//! 2. Server signs `SYNAPTIX-SERVER-ID-V1\n || client_nonce || server_id || timestamp_le`
//!    using its official Ed25519 server identity private key (never shipped to clients).
//! 3. Client verifies the signature against its pinned `TrustedKeyRing` and rejects replay
//!    timestamps outside `MAX_CLOCK_SKEW_SEC`.

use ed25519_dalek::{Signature, Signer, SigningKey, Verifier};
use serde::{Deserialize, Serialize};

use crate::integrity::TrustedKeyRing;
use crate::{fill_random, ShieldError};

const SERVER_ID_DOMAIN_SEP: &[u8] = b"SYNAPTIX-SERVER-ID-V1\n";
pub const MAX_CLOCK_SKEW_SEC: u64 = 300;

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct ServerIdentityChallenge {
    pub client_nonce: [u8; 32],
}

impl ServerIdentityChallenge {
    pub fn generate() -> Result<Self, ShieldError> {
        let mut client_nonce = [0u8; 32];
        fill_random(&mut client_nonce)?;
        Ok(Self { client_nonce })
    }
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct ServerIdentityProof {
    pub kid: String,
    pub server_id: String,
    pub server_unix_sec: u64,
    pub signature_hex: String,
}

fn canonical_server_pin_message(
    client_nonce: &[u8; 32],
    server_id: &str,
    server_unix_sec: u64,
) -> Vec<u8> {
    let id_bytes = server_id.as_bytes();
    let mut msg = Vec::with_capacity(SERVER_ID_DOMAIN_SEP.len() + 32 + 2 + id_bytes.len() + 8);
    msg.extend_from_slice(SERVER_ID_DOMAIN_SEP);
    msg.extend_from_slice(client_nonce);
    msg.extend_from_slice(&(id_bytes.len() as u16).to_le_bytes());
    msg.extend_from_slice(id_bytes);
    msg.extend_from_slice(&server_unix_sec.to_le_bytes());
    msg
}

/// Server-side helper (or test helper): sign a client's fresh nonce with the official server key.
pub fn sign_server_identity(
    challenge: &ServerIdentityChallenge,
    kid: impl Into<String>,
    server_id: impl Into<String>,
    server_unix_sec: u64,
    server_signing_key: &SigningKey,
) -> ServerIdentityProof {
    let server_id = server_id.into();
    let msg = canonical_server_pin_message(&challenge.client_nonce, &server_id, server_unix_sec);
    let sig = server_signing_key.sign(&msg);
    ServerIdentityProof {
        kid: kid.into(),
        server_id,
        server_unix_sec,
        signature_hex: hex::encode(sig.to_bytes()),
    }
}

/// Client-side verification: fails closed if the server is not signed by a pinned official key.
pub fn verify_server_identity(
    challenge: &ServerIdentityChallenge,
    proof: &ServerIdentityProof,
    expected_server_id: Option<&str>,
    client_now_unix_sec: u64,
    keyring: &TrustedKeyRing,
) -> Result<(), ShieldError> {
    if proof.server_id.is_empty() || proof.server_id.len() > 128 {
        return Err(ShieldError::ServerPinFailed("invalid server_id length".to_string()));
    }
    if let Some(expected) = expected_server_id {
        if proof.server_id != expected {
            return Err(ShieldError::ServerPinFailed(format!(
                "server_id mismatch: expected '{expected}', got '{}'",
                proof.server_id
            )));
        }
    }
    let skew = client_now_unix_sec.abs_diff(proof.server_unix_sec);
    if skew > MAX_CLOCK_SKEW_SEC {
        return Err(ShieldError::ServerPinFailed(format!(
            "server proof timestamp skew {skew}s exceeds {MAX_CLOCK_SKEW_SEC}s"
        )));
    }
    let vk = keyring
        .get(&proof.kid)
        .ok_or_else(|| ShieldError::UntrustedKeyId(proof.kid.clone()))?;

    let sig_bytes = hex::decode(proof.signature_hex.trim())?;
    let sig_arr: [u8; 64] = sig_bytes.try_into().map_err(|_| {
        ShieldError::ServerPinFailed("signature must be 64 bytes".to_string())
    })?;
    let sig = Signature::from_bytes(&sig_arr);
    let msg = canonical_server_pin_message(
        &challenge.client_nonce,
        &proof.server_id,
        proof.server_unix_sec,
    );
    vk.verify(&msg, &sig).map_err(|_| {
        ShieldError::ServerPinFailed("unofficial or tampered server signature".to_string())
    })?;
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn accepts_official_server_and_rejects_rival_server_or_replay() {
        let mut official_seed = [0u8; 32];
        let mut rival_seed = [0u8; 32];
        fill_random(&mut official_seed).unwrap();
        fill_random(&mut rival_seed).unwrap();
        let official_sk = SigningKey::from_bytes(&official_seed);
        let rival_sk = SigningKey::from_bytes(&rival_seed);

        let mut ring = TrustedKeyRing::new();
        ring.insert("srv-2027", official_sk.verifying_key());

        let ch = ServerIdentityChallenge::generate().unwrap();
        let now = 1_800_000_000u64;
        let valid = sign_server_identity(&ch, "srv-2027", "synaptix-main-01", now, &official_sk);
        verify_server_identity(&ch, &valid, Some("synaptix-main-01"), now + 3, &ring).unwrap();

        // Rival server signs with its own key -> rejected
        let rival = sign_server_identity(&ch, "srv-2027", "synaptix-main-01", now, &rival_sk);
        assert!(verify_server_identity(&ch, &rival, None, now, &ring).is_err());

        // Replayed proof against a different nonce -> rejected
        let ch2 = ServerIdentityChallenge::generate().unwrap();
        assert!(verify_server_identity(&ch2, &valid, None, now, &ring).is_err());

        // Stale timestamp (> 300s) -> rejected
        assert!(verify_server_identity(&ch, &valid, None, now + 600, &ring).is_err());
    }
}
