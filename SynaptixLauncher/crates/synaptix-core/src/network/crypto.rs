//! Credential field obfuscation used by the legacy LoginServer (not real encryption).

/// Width of a username/password field on the wire.
pub const FIELD_LEN: usize = 13;

/// Keys delivered by the crypt-key response.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct CryptKey {
    pub plus: u8,
    pub xor: u16,
}

/// ASCII-encodes `text` into a zero-padded 13-byte field. Non-ASCII UTF-16 units become `?`,
/// input beyond 13 units is cut, matching `Encoding.ASCII.GetBytes`.
pub fn plain_field(text: &str) -> [u8; FIELD_LEN] {
    let mut out = [0u8; FIELD_LEN];
    for (slot, unit) in out.iter_mut().zip(text.encode_utf16()) {
        *slot = if unit < 0x80 { unit as u8 } else { b'?' };
    }
    out
}

/// `(byte + (plus + 1)) ^ ((xor + 3) & 0xFF)` on every byte, padding included.
pub fn encrypt_field(plain: &[u8; FIELD_LEN], key: CryptKey) -> [u8; FIELD_LEN] {
    let add = (i32::from(key.plus) + 1) as u8;
    let mask = ((i32::from(key.xor) + 3) & 0xFF) as u8;
    plain.map(|b| b.wrapping_add(add) ^ mask)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn plain_field_pads_and_truncates() {
        assert_eq!(&plain_field("abc")[..], b"abc\0\0\0\0\0\0\0\0\0\0");
        assert_eq!(&plain_field("0123456789ABCDEF")[..], b"0123456789ABC");
    }

    #[test]
    fn plain_field_replaces_non_ascii() {
        assert_eq!(&plain_field("aé")[..3], b"a?\0");
    }

    #[test]
    fn encrypt_matches_legacy_formula() {
        // plus=0x10 -> add 0x11; xor=0x1234 -> mask (0x1237 & 0xFF)=0x37
        let key = CryptKey { plus: 0x10, xor: 0x1234 };
        let enc = encrypt_field(&plain_field("A"), key);
        assert_eq!(enc[0], (0x41 + 0x11) ^ 0x37);
        assert_eq!(enc[1], 0x11 ^ 0x37);
    }

    #[test]
    fn encrypt_wraps_like_a_byte() {
        let key = CryptKey { plus: 0xFF, xor: 0xFFFF };
        // add = 256 -> 0 as byte; mask = (0x10002 & 0xFF) = 2
        assert_eq!(encrypt_field(&plain_field("Z"), key)[0], b'Z' ^ 2);
    }
}
