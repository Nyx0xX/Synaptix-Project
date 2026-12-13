//! Argon2id password hashing and verification (PHC string format).

use argon2::password_hash::rand_core::OsRng;
use argon2::password_hash::{PasswordHash, PasswordHasher, PasswordVerifier, SaltString};
use argon2::Argon2;

use crate::CryptoError;

/// Hashes a plaintext password using Argon2id with a CSPRNG salt.
pub fn hash_password(plain: &str) -> Result<String, CryptoError> {
    let salt = SaltString::generate(&mut OsRng);
    let argon2 = Argon2::default();
    let hash = argon2
        .hash_password(plain.as_bytes(), &salt)
        .map_err(|_| CryptoError::PasswordHash)?;
    Ok(hash.to_string())
}

/// Burns one Argon2id verification against a fixed hash so that a lookup for an
/// unknown account costs the same time as a wrong password for a real one.
pub fn dummy_verify(plain: &str) {
    static DUMMY: std::sync::OnceLock<String> = std::sync::OnceLock::new();
    let hash = DUMMY.get_or_init(|| hash_password("synaptix-dummy-password").unwrap_or_default());
    let _ = verify_password(plain, hash);
}

/// Verifies a plaintext password against an Argon2id PHC string hash in constant time.
pub fn verify_password(plain: &str, phc_hash: &str) -> bool {
    let Ok(parsed) = PasswordHash::new(phc_hash) else {
        return false;
    };
    Argon2::default()
        .verify_password(plain.as_bytes(), &parsed)
        .is_ok()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn argon2id_round_trip_and_rejects_wrong_password() {
        let h = hash_password("S3cretPass!2026").expect("hash");
        assert!(h.starts_with("$argon2id$"));
        assert!(verify_password("S3cretPass!2026", &h));
        assert!(!verify_password("wrong", &h));
        assert!(!verify_password("S3cretPass!2026", "not-a-valid-hash"));
    }
}
