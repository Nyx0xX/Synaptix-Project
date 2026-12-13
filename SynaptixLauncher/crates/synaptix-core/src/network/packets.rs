//! Client → server packet builders. Byte layouts mirror the legacy `AuthService.cs`.
use super::crypto::{encrypt_field, plain_field, CryptKey, FIELD_LEN};

pub const OP_CRYPT_KEY_REQUEST: [u8; 5] = [0x05, 0x00, 0x15, 0x0C, 0x00];
pub const OP_SELECT_WORLD: [u8; 8] = [0x08, 0x00, 0x15, 0x05, 0, 0, 0, 0];

/// Client version string that selects the short 17-byte login layout.
pub const LEGACY_VERSION: &str = "2.2.3.2";
pub const DEFAULT_VERSION: &str = "4.15";

pub fn crypt_key_request() -> Vec<u8> {
    OP_CRYPT_KEY_REQUEST.to_vec()
}

pub fn select_world() -> Vec<u8> {
    OP_SELECT_WORLD.to_vec()
}

/// `[6,0,0x15,0x07,index,0]`
pub fn enter_world(index: u8) -> Vec<u8> {
    vec![0x06, 0x00, 0x15, 0x07, index, 0x00]
}

/// 57 bytes: header, encrypted user/pass, plain user/pass, trailing zero.
/// For [`LEGACY_VERSION`] only the encrypted password is sent (17 bytes).
pub fn login_request(user: &str, pass: &str, key: CryptKey, version: &str) -> Vec<u8> {
    let (user, pass) = (plain_field(user), plain_field(pass));
    let enc_pass = encrypt_field(&pass, key);
    if version == LEGACY_VERSION {
        let mut p = vec![17, 0, 0x15, 0x03];
        p.extend_from_slice(&enc_pass);
        return p;
    }
    let mut p = Vec::with_capacity(4 + 4 * FIELD_LEN + 1);
    p.extend_from_slice(&[57, 0, 0x15, 0x03]);
    p.extend_from_slice(&encrypt_field(&user, key));
    p.extend_from_slice(&enc_pass);
    p.extend_from_slice(&user);
    p.extend_from_slice(&pass);
    p.push(0);
    p
}

#[cfg(test)]
mod tests {
    use super::*;

    const KEY: CryptKey = CryptKey { plus: 0x10, xor: 0x1234 };

    #[test]
    fn fixed_packets_are_byte_exact() {
        assert_eq!(crypt_key_request(), [0x05, 0x00, 0x15, 0x0C, 0x00]);
        assert_eq!(select_world(), [0x08, 0x00, 0x15, 0x05, 0, 0, 0, 0]);
        assert_eq!(enter_world(3), [0x06, 0x00, 0x15, 0x07, 3, 0]);
    }

    #[test]
    fn login_v415_layout() {
        let p = login_request("user", "pw", KEY, DEFAULT_VERSION);
        assert_eq!(p.len(), 57);
        assert_eq!(&p[..4], [57, 0, 0x15, 0x03]);
        assert_eq!(&p[30..34], b"user");
        assert_eq!(&p[43..45], b"pw");
        assert_eq!(p[4], (b'u' + 0x11) ^ 0x37);
        assert_eq!(p[17], (b'p' + 0x11) ^ 0x37);
        assert_eq!(p[56], 0);
        assert!(p[34..43].iter().all(|&b| b == 0));
    }

    #[test]
    fn login_legacy_layout_has_only_password() {
        let p = login_request("user", "pw", KEY, LEGACY_VERSION);
        assert_eq!(p.len(), 17);
        assert_eq!(&p[..4], [17, 0, 0x15, 0x03]);
        assert_eq!(p[4], (b'p' + 0x11) ^ 0x37);
    }
}
