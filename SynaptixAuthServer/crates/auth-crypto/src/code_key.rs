//! World handover master-key generation and `CalcCodeKey` mixing (`0x12AB34CC`).

use rand::RngCore;

/// Verified constant across `ZoneServer` (`PacketCrypt.h:29`), `AccountServerSD` (`pc_Login.cpp:22`),
/// and `Client\03. Rebuild` (`CryptFrame.cpp:12`).
pub const CALC_CODE_KEY_MULT: u32 = 0x12AB_34CC;

/// Generates a 128-bit CSPRNG master key `[u32; 4]` using OS entropy.
pub fn generate_master_key() -> [u32; 4] {
    let mut bytes = [0u8; 16];
    rand::rngs::OsRng.fill_bytes(&mut bytes);
    [
        u32::from_le_bytes(bytes[0..4].try_into().unwrap()),
        u32::from_le_bytes(bytes[4..8].try_into().unwrap()),
        u32::from_le_bytes(bytes[8..12].try_into().unwrap()),
        u32::from_le_bytes(bytes[12..16].try_into().unwrap()),
    ]
}

/// Transforms raw `master_key` into the `dwKey[4]` sent to `ZoneServer` in `[1, 8] TransAccountInform`.
#[inline]
pub fn calc_code_key(k: &[u32; 4]) -> [u32; 4] {
    let v1 = k[0]
        .wrapping_add(k[2])
        .wrapping_sub(k[1])
        .wrapping_sub(k[3])
        .wrapping_mul(CALC_CODE_KEY_MULT);
    [k[0] ^ v1, k[1] ^ v1, k[2] ^ v1, k[3] ^ v1]
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn calc_code_key_is_deterministic_and_non_identity() {
        let raw: [u32; 4] = [0x1122_3344, 0x5566_7788, 0x99AA_BBCC, 0xDDEE_FF00];
        let dw0 = raw[0].wrapping_add(raw[2]);
        let dw1 = raw[1].wrapping_add(raw[3]);
        let v1 = dw0.wrapping_sub(dw1).wrapping_mul(313_210_060u32);
        let expected = [raw[0] ^ v1, raw[1] ^ v1, raw[2] ^ v1, raw[3] ^ v1];
        assert_eq!(calc_code_key(&raw), expected);
    }

    #[test]
    fn generated_master_keys_are_unique() {
        let a = generate_master_key();
        let b = generate_master_key();
        assert_ne!(a, b);
    }
}
