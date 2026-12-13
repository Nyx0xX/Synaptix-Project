//! RF Online Login `CryptKey` field obfuscation (`[21, 13]` & `[21, 3]`).

use rand::Rng;

/// Wire width of an account ID or password field on the Login TCP protocol.
pub const FIELD_LEN: usize = 13;

/// Session obfuscation key sent in `[21, 13]` (`_crypty_key_inform_locl`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct CryptKey {
    pub plus: u8,
    pub xor: u16,
}

impl CryptKey {
    /// Generates a fresh random `CryptKey` within the legacy server's bounds (`plus: 0..5`, `xor: 0..1024`).
    pub fn random() -> Self {
        let mut rng = rand::rngs::OsRng;
        Self {
            plus: rng.gen_range(0..5),
            xor: rng.gen_range(0..1024),
        }
    }

    #[inline]
    pub fn effective_add(self) -> u8 {
        self.plus.wrapping_add(1)
    }

    #[inline]
    pub fn effective_mask(self) -> u8 {
        ((u32::from(self.xor) + 3) & 0xFF) as u8
    }

    /// Encrypts a 13-byte zero-padded field using the client formula `(b + (plus + 1)) ^ ((xor + 3) & 0xFF)`.
    pub fn encrypt_field(self, plain: &[u8; FIELD_LEN]) -> [u8; FIELD_LEN] {
        let add = self.effective_add();
        let mask = self.effective_mask();
        plain.map(|b| b.wrapping_add(add) ^ mask)
    }

    /// Decrypts a 13-byte obfuscated field using `(b ^ ((xor + 3) & 0xFF)) - (plus + 1)`.
    pub fn decrypt_field(self, encrypted: &[u8; FIELD_LEN]) -> [u8; FIELD_LEN] {
        let add = self.effective_add();
        let mask = self.effective_mask();
        encrypted.map(|b| (b ^ mask).wrapping_sub(add))
    }
}

/// Encodes an ASCII string into a zero-padded 13-byte field.
pub fn encode_plain_field(text: &str) -> [u8; FIELD_LEN] {
    let mut out = [0u8; FIELD_LEN];
    for (slot, unit) in out.iter_mut().zip(text.encode_utf16()) {
        *slot = if unit < 0x80 { unit as u8 } else { b'?' };
    }
    out
}

/// Decodes a decrypted 13-byte C-string field up to the first NUL byte.
/// Returns `None` if non-ASCII control characters are present before NUL.
pub fn decode_cstr_field(decrypted: &[u8; FIELD_LEN]) -> Option<String> {
    let end = decrypted.iter().position(|&b| b == 0).unwrap_or(FIELD_LEN);
    let slice = &decrypted[..end];
    if slice.iter().any(|&b| b < 0x20 || b >= 0x7F) {
        return None;
    }
    Some(String::from_utf8_lossy(slice).into_owned())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn round_trip_matches_synaptix_launcher_vectors() {
        let key = CryptKey {
            plus: 0x10,
            xor: 0x1234,
        };
        let plain = encode_plain_field("user");
        let enc = key.encrypt_field(&plain);
        assert_eq!(enc[0], (b'u'.wrapping_add(0x11)) ^ 0x37);
        assert_eq!(enc[4], 0x11 ^ 0x37);
        let dec = key.decrypt_field(&enc);
        assert_eq!(dec, plain);
        assert_eq!(decode_cstr_field(&dec).as_deref(), Some("user"));
    }

    #[test]
    fn wraparound_edge_case_matches_launcher() {
        let key = CryptKey {
            plus: 0xFF,
            xor: 0xFFFF,
        };
        let plain = encode_plain_field("Z");
        let enc = key.encrypt_field(&plain);
        assert_eq!(enc[0], b'Z' ^ 2);
        let dec = key.decrypt_field(&enc);
        assert_eq!(decode_cstr_field(&dec).as_deref(), Some("Z"));
    }

    #[test]
    fn rejects_control_characters() {
        let mut bad = [0u8; FIELD_LEN];
        bad[0] = b'a';
        bad[1] = 0x01;
        assert_eq!(decode_cstr_field(&bad), None);
    }
}
