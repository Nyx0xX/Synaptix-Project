//! Crypto++ 5.x wire-compatible `ECIES<secp256k1, NoCofactorMultiplication, DHAES_MODE = false>`.
//!
//! Layout for `N` plaintext bytes (`N + 85` total bytes):
//! `[65B uncompressed ephemeral SEC1 point] || [N bytes XORed with KDF2-SHA1] || [20B HMAC-SHA1]`
//!
//! For a 64-byte ManageAuth challenge, output is `65 + 64 + 20 = 149` bytes, matching
//! `_notify_manage_account_auth_info_aclo::byKey[149]`.

use hmac::{Hmac, Mac};
use k256::{
    ecdh::diffie_hellman,
    elliptic_curve::sec1::ToEncodedPoint,
    PublicKey, SecretKey,
};
use rand::rngs::OsRng;
use sha1::{Digest as _, Sha1};

use crate::{constant_time_eq, CryptoError};

type HmacSha1 = Hmac<Sha1>;

pub const EPHEMERAL_PUB_LEN: usize = 65;
pub const MAC_LEN: usize = 20;
pub const OVERHEAD_LEN: usize = EPHEMERAL_PUB_LEN + MAC_LEN; // 85 bytes

/// IEEE P1363 KDF2 using SHA-1 (`counter = 1, 2, ...` big-endian u32).
fn p1363_kdf2_sha1(shared_secret: &[u8], out_len: usize) -> Vec<u8> {
    let mut out = Vec::with_capacity(out_len);
    let mut counter: u32 = 1;
    while out.len() < out_len {
        let mut hasher = Sha1::new();
        hasher.update(shared_secret);
        hasher.update(counter.to_be_bytes());
        let block = hasher.finalize();
        let take = (out_len - out.len()).min(block.len());
        out.extend_from_slice(&block[..take]);
        counter += 1;
    }
    out
}

/// Encrypts `plaintext` under `recipient_pk` using Crypto++ 5.x legacy `ECIES<ECP>`.
pub fn ecies_encrypt(recipient_pk: &PublicKey, plaintext: &[u8]) -> Result<Vec<u8>, CryptoError> {
    let eph_sk = SecretKey::random(&mut OsRng);
    let eph_pk = eph_sk.public_key();
    let eph_encoded = eph_pk.to_encoded_point(false);
    let eph_bytes = eph_encoded.as_bytes();
    if eph_bytes.len() != EPHEMERAL_PUB_LEN {
        return Err(CryptoError::InvalidPublicKey);
    }

    let shared = diffie_hellman(eph_sk.to_nonzero_scalar(), recipient_pk.as_affine());
    let kdf = p1363_kdf2_sha1(shared.raw_secret_bytes().as_slice(), plaintext.len() + MAC_LEN);
    let (k_enc, k_mac) = kdf.split_at(plaintext.len());

    let mut cipher_body = vec![0u8; plaintext.len()];
    for i in 0..plaintext.len() {
        cipher_body[i] = plaintext[i] ^ k_enc[i];
    }

    let mut mac = <HmacSha1 as Mac>::new_from_slice(k_mac).map_err(|_| CryptoError::InvalidCiphertext)?;
    mac.update(&cipher_body);
    let tag = mac.finalize().into_bytes();

    let mut out = Vec::with_capacity(OVERHEAD_LEN + plaintext.len());
    out.extend_from_slice(eph_bytes);
    out.extend_from_slice(&cipher_body);
    out.extend_from_slice(&tag);
    Ok(out)
}

/// Decrypts a Crypto++ 5.x legacy `ECIES<ECP>` ciphertext using `recipient_sk`.
pub fn ecies_decrypt(recipient_sk: &SecretKey, ciphertext: &[u8]) -> Result<Vec<u8>, CryptoError> {
    if ciphertext.len() < OVERHEAD_LEN {
        return Err(CryptoError::InvalidCiphertext);
    }
    let eph_bytes = &ciphertext[..EPHEMERAL_PUB_LEN];
    let body_and_tag = &ciphertext[EPHEMERAL_PUB_LEN..];
    let body_len = body_and_tag.len() - MAC_LEN;
    let (cipher_body, tag) = body_and_tag.split_at(body_len);

    let eph_pk = PublicKey::from_sec1_bytes(eph_bytes).map_err(|_| CryptoError::InvalidCiphertext)?;
    let shared = diffie_hellman(recipient_sk.to_nonzero_scalar(), eph_pk.as_affine());
    let kdf = p1363_kdf2_sha1(shared.raw_secret_bytes().as_slice(), body_len + MAC_LEN);
    let (k_enc, k_mac) = kdf.split_at(body_len);

    let mut mac = <HmacSha1 as Mac>::new_from_slice(k_mac).map_err(|_| CryptoError::InvalidCiphertext)?;
    mac.update(cipher_body);
    let expected_tag = mac.finalize().into_bytes();
    if !constant_time_eq(&expected_tag, tag) {
        return Err(CryptoError::InvalidCiphertext);
    }

    let mut plain = vec![0u8; body_len];
    for i in 0..body_len {
        plain[i] = cipher_body[i] ^ k_enc[i];
    }
    Ok(plain)
}

#[cfg(test)]
mod tests {
    use super::*;
    use rand::RngCore;

    #[test]
    fn ecies_64_byte_challenge_produces_149_bytes_and_round_trips() {
        let sk = SecretKey::random(&mut OsRng);
        let pk = sk.public_key();

        let mut challenge = [0u8; 64];
        OsRng.fill_bytes(&mut challenge);

        let ct = ecies_encrypt(&pk, &challenge).expect("encrypt");
        assert_eq!(ct.len(), 149);

        let pt = ecies_decrypt(&sk, &ct).expect("decrypt");
        assert_eq!(pt.as_slice(), &challenge[..]);
    }

    #[test]
    fn tampered_mac_is_rejected() {
        let sk = SecretKey::random(&mut OsRng);
        let pk = sk.public_key();
        let mut ct = ecies_encrypt(&pk, b"hello-manage-auth").unwrap();
        let last = ct.len() - 1;
        ct[last] ^= 0xFF;
        assert!(matches!(ecies_decrypt(&sk, &ct), Err(CryptoError::InvalidCiphertext)));
    }
}
