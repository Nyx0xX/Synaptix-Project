//! Native RF Online AoP 4.15 `VCAES` (AES-192-CBC, zero IV, 12 rounds) cipher.
//!
//! Verified against:
//! - `RF_Online_415.bin` `sub_553030` (`C:320711-320752`), `sub_893800` (`C:708155`, encrypt),
//!   `sub_893A20` (`C:708291`, decrypt), client round schedules at `0x00BB0038` / `0x00BAFF40`.
//! - `ZoneServer_Regular_1_0_x64.exe` `ServerEncKey_RDKey` (`ZS C:31630`) and
//!   `ClientDecKey_RDKey` (`ZS C:31693`).
//! - Critical tail-padding rule (`sub_893800`): the final partial 16-byte plaintext block is
//!   XORed against the previous ciphertext block (`ivec`), and bytes beyond `rem` preserve
//!   `ivec[j]` unchanged (`ivec[j] ^ 0`) rather than PKCS#7 padding.

pub const AES_BLOCK_SIZE: usize = 16;
pub const AES192_ROUNDS: usize = 12;
pub const AES192_ROUND_WORDS: usize = 4 * (AES192_ROUNDS + 1); // 52 dwords

/// Native ZoneServer S2C encrypt round-key schedule (`ServerEncKey_RDKey[0..52]`, `ZS C:31630`).
pub const NATIVE_SERVER_ENC_KEY: [u32; AES192_ROUND_WORDS] = [
    1_015_116_712, 1_564_720_863, 1_251_733_099, 1_852_446_952,
    1_013_498_578, 3_612_186_838, 3_737_617_830, 2_206_481_273,
    3_374_306_578, 2_809_515_514, 2_602_372_904, 1_280_350_206,
    2_404_335_247,   214_631_926, 3_319_058_660, 1_654_725_918,
    4_189_852_214, 3_052_176_840, 1_171_838_554, 1_226_036_140,
    2_361_852_744, 3_999_669_846,   400_165_984, 2_721_483_176,
    1_216_287_840,    23_906_252, 2_376_844_420, 1_674_435_282,
    1_947_719_346, 3_592_511_258, 2_779_821_718, 2_765_910_362,
      695_711_198, 1_253_732_108, 1_051_572_670, 3_901_548_196,
    3_779_002_125, 1_172_475_479, 1_821_719_433,   640_636_037,
      411_233_595, 4_027_452_319,   169_157_761, 1_341_631_190,
      593_662_303,    88_983_002,   500_115_681, 3_988_857_726,
    4_063_483_860, 3_183_770_882, 2_661_739_613, 2_615_880_071,
];

/// Native ZoneServer C2S decrypt round-key schedule (`ClientDecKey_RDKey[0..52]`, `ZS C:31693`).
pub const NATIVE_CLIENT_DEC_KEY: [u32; AES192_ROUND_WORDS] = [
    3_108_095_213, 1_670_016_852, 1_943_254_554, 3_638_386_096,
    4_285_174_234, 1_694_300_043, 1_357_125_313, 2_081_171_611,
      874_045_770,   753_417_818, 1_945_259_145, 1_019_431_863,
    4_180_023_276, 1_328_613_182, 3_282_688_621, 2_610_325_073,
    2_358_828_371, 1_480_571_964, 2_945_353_499,   418_438_928,
    4_155_587_367, 3_078_510_603, 3_942_078_827, 3_054_964_946,
    2_583_483_336, 1_558_202_809,   982_502_785, 3_567_739_247,
    1_718_584_376, 3_995_643_118,   588_667_464, 1_087_333_164,
    3_443_455_654, 1_675_180_388, 4_261_316_467, 3_306_986_097,
    1_350_499_853,   954_342_658, 2_742_230_601, 2_286_364_886,
    2_609_972_043,   724_842_143, 1_165_614_704, 2_934_427_586,
    1_850_599_663, 3_953_004_978,   146_089_263, 1_755_112_207,
    1_015_115_992, 1_564_720_655, 1_318_513_003, 1_852_446_952,
];

const SBOX: [u8; 256] = [
    0x63, 0x7c, 0x77, 0x7b, 0xf2, 0x6b, 0x6f, 0xc5, 0x30, 0x01, 0x67, 0x2b, 0xfe, 0xd7, 0xab, 0x76,
    0xca, 0x82, 0xc9, 0x7d, 0xfa, 0x59, 0x47, 0xf0, 0xad, 0xd4, 0xa2, 0xaf, 0x9c, 0xa4, 0x72, 0xc0,
    0xb7, 0xfd, 0x93, 0x26, 0x36, 0x3f, 0xf7, 0xcc, 0x34, 0xa5, 0xe5, 0xf1, 0x71, 0xd8, 0x31, 0x15,
    0x04, 0xc7, 0x23, 0xc3, 0x18, 0x96, 0x05, 0x9a, 0x07, 0x12, 0x80, 0xe2, 0xeb, 0x27, 0xb2, 0x75,
    0x09, 0x83, 0x2c, 0x1a, 0x1b, 0x6e, 0x5a, 0xa0, 0x52, 0x3b, 0xd6, 0xb3, 0x29, 0xe3, 0x2f, 0x84,
    0x53, 0xd1, 0x00, 0xed, 0x20, 0xfc, 0xb1, 0x5b, 0x6a, 0xcb, 0xbe, 0x39, 0x4a, 0x4c, 0x58, 0xcf,
    0xd0, 0xef, 0xaa, 0xfb, 0x43, 0x4d, 0x33, 0x85, 0x45, 0xf9, 0x02, 0x7f, 0x50, 0x3c, 0x9f, 0xa8,
    0x51, 0xa3, 0x40, 0x8f, 0x92, 0x9d, 0x38, 0xf5, 0xbc, 0xb6, 0xda, 0x21, 0x10, 0xff, 0xf3, 0xd2,
    0xcd, 0x0c, 0x13, 0xec, 0x5f, 0x97, 0x44, 0x17, 0xc4, 0xa7, 0x7e, 0x3d, 0x64, 0x5d, 0x19, 0x73,
    0x60, 0x81, 0x4f, 0xdc, 0x22, 0x2a, 0x90, 0x88, 0x46, 0xee, 0xb8, 0x14, 0xde, 0x5e, 0x0b, 0xdb,
    0xe0, 0x32, 0x3a, 0x0a, 0x49, 0x06, 0x24, 0x5c, 0xc2, 0xd3, 0xac, 0x62, 0x91, 0x95, 0xe4, 0x79,
    0xe7, 0xc8, 0x37, 0x6d, 0x8d, 0xd5, 0x4e, 0xa9, 0x6c, 0x56, 0xf4, 0xea, 0x65, 0x7a, 0xae, 0x08,
    0xba, 0x78, 0x25, 0x2e, 0x1c, 0xa6, 0xb4, 0xc6, 0xe8, 0xdd, 0x74, 0x1f, 0x4b, 0xbd, 0x8b, 0x8a,
    0x70, 0x3e, 0xb5, 0x66, 0x48, 0x03, 0xf6, 0x0e, 0x61, 0x35, 0x57, 0xb9, 0x86, 0xc1, 0x1d, 0x9e,
    0xe1, 0xf8, 0x98, 0x11, 0x69, 0xd9, 0x8e, 0x94, 0x9b, 0x1e, 0x87, 0xe9, 0xce, 0x55, 0x28, 0xdf,
    0x8c, 0xa1, 0x89, 0x0d, 0xbf, 0xe6, 0x42, 0x68, 0x41, 0x99, 0x2d, 0x0f, 0xb0, 0x54, 0xbb, 0x16,
];

const RSBOX: [u8; 256] = [
    0x52, 0x09, 0x6a, 0xd5, 0x30, 0x36, 0xa5, 0x38, 0xbf, 0x40, 0xa3, 0x9e, 0x81, 0xf3, 0xd7, 0xfb,
    0x7c, 0xe3, 0x39, 0x82, 0x9b, 0x2f, 0xff, 0x87, 0x34, 0x8e, 0x43, 0x44, 0xc4, 0xde, 0xe9, 0xcb,
    0x54, 0x7b, 0x94, 0x32, 0xa6, 0xc2, 0x23, 0x3d, 0xee, 0x4c, 0x95, 0x0b, 0x42, 0xfa, 0xc3, 0x4e,
    0x08, 0x2e, 0xa1, 0x66, 0x28, 0xd9, 0x24, 0xb2, 0x76, 0x5b, 0xa2, 0x49, 0x6d, 0x8b, 0xd1, 0x25,
    0x72, 0xf8, 0xf6, 0x64, 0x86, 0x68, 0x98, 0x16, 0xd4, 0xa4, 0x5c, 0xcc, 0x5d, 0x65, 0xb6, 0x92,
    0x6c, 0x70, 0x48, 0x50, 0xfd, 0xed, 0xb9, 0xda, 0x5e, 0x15, 0x46, 0x57, 0xa7, 0x8d, 0x9d, 0x84,
    0x90, 0xd8, 0xab, 0x00, 0x8c, 0xbc, 0xd3, 0x0a, 0xf7, 0xe4, 0x58, 0x05, 0xb8, 0xb3, 0x45, 0x06,
    0xd0, 0x2c, 0x1e, 0x8f, 0xca, 0x3f, 0x0f, 0x02, 0xc1, 0xaf, 0xbd, 0x03, 0x01, 0x13, 0x8a, 0x6b,
    0x3a, 0x91, 0x11, 0x41, 0x4f, 0x67, 0xdc, 0xea, 0x97, 0xf2, 0xcf, 0xce, 0xf0, 0xb4, 0xe6, 0x73,
    0x96, 0xac, 0x74, 0x22, 0xe7, 0xad, 0x35, 0x85, 0xe2, 0xf9, 0x37, 0xe8, 0x1c, 0x75, 0xdf, 0x6e,
    0x47, 0xf1, 0x1a, 0x71, 0x1d, 0x29, 0xc5, 0x89, 0x6f, 0xb7, 0x62, 0x0e, 0xaa, 0x18, 0xbe, 0x1b,
    0xfc, 0x56, 0x3e, 0x4b, 0xc6, 0xd2, 0x79, 0x20, 0x9a, 0xdb, 0xc0, 0xfe, 0x78, 0xcd, 0x5a, 0xf4,
    0x1f, 0xdd, 0xa8, 0x33, 0x88, 0x07, 0xc7, 0x31, 0xb1, 0x12, 0x10, 0x59, 0x27, 0x80, 0xec, 0x5f,
    0x60, 0x51, 0x7f, 0xa9, 0x19, 0xb5, 0x4a, 0x0d, 0x2d, 0xe5, 0x7a, 0x9f, 0x93, 0xc9, 0x9c, 0xef,
    0xa0, 0xe0, 0x3b, 0x4d, 0xae, 0x2a, 0xf5, 0xb0, 0xc8, 0xeb, 0xbb, 0x3c, 0x83, 0x53, 0x99, 0x61,
    0x17, 0x2b, 0x04, 0x7e, 0xba, 0x77, 0xd6, 0x26, 0xe1, 0x69, 0x14, 0x63, 0x55, 0x21, 0x0c, 0x7d,
];

#[inline]
const fn xtime(x: u8) -> u8 {
    (x << 1) ^ if (x & 0x80) != 0 { 0x1B } else { 0x00 }
}

#[inline]
const fn fmul(mut a: u8, mut b: u8) -> u8 {
    let mut r = 0u8;
    let mut i = 0;
    while i < 8 {
        if (b & 1) != 0 {
            r ^= a;
        }
        a = xtime(a);
        b >>= 1;
        i += 1;
    }
    r
}

#[inline]
fn add_round_key(st: &mut [u8; 16], rk: &[u32; AES192_ROUND_WORDS], round: usize) {
    for c in 0..4 {
        let w = rk[4 * round + c];
        st[4 * c] ^= (w >> 24) as u8;
        st[4 * c + 1] ^= (w >> 16) as u8;
        st[4 * c + 2] ^= (w >> 8) as u8;
        st[4 * c + 3] ^= (w & 0xFF) as u8;
    }
}

#[inline]
fn shift_rows(st: &mut [u8; 16]) {
    let mut t = [0u8; 16];
    for c in 0..4 {
        for r in 0..4 {
            t[4 * c + r] = st[4 * ((c + r) % 4) + r];
        }
    }
    *st = t;
}

#[inline]
fn inv_shift_rows(st: &mut [u8; 16]) {
    let mut t = [0u8; 16];
    for c in 0..4 {
        for r in 0..4 {
            t[4 * c + r] = st[4 * ((c + 4 - r) % 4) + r];
        }
    }
    *st = t;
}

#[inline]
fn mix_columns(st: &mut [u8; 16]) {
    for c in 0..4 {
        let a = st[4 * c];
        let b = st[4 * c + 1];
        let d = st[4 * c + 2];
        let e = st[4 * c + 3];
        let a2 = xtime(a);
        let b2 = xtime(b);
        let d2 = xtime(d);
        let e2 = xtime(e);
        st[4 * c] = a2 ^ b ^ b2 ^ d ^ e;
        st[4 * c + 1] = a ^ b2 ^ d ^ d2 ^ e;
        st[4 * c + 2] = a ^ b ^ d2 ^ e ^ e2;
        st[4 * c + 3] = a ^ a2 ^ b ^ d ^ e2;
    }
}

#[inline]
fn inv_mix_columns(st: &mut [u8; 16]) {
    for c in 0..4 {
        let a = st[4 * c];
        let b = st[4 * c + 1];
        let d = st[4 * c + 2];
        let e = st[4 * c + 3];
        st[4 * c] = fmul(a, 14) ^ fmul(b, 11) ^ fmul(d, 13) ^ fmul(e, 9);
        st[4 * c + 1] = fmul(a, 9) ^ fmul(b, 14) ^ fmul(d, 11) ^ fmul(e, 13);
        st[4 * c + 2] = fmul(a, 13) ^ fmul(b, 9) ^ fmul(d, 14) ^ fmul(e, 11);
        st[4 * c + 3] = fmul(a, 11) ^ fmul(b, 13) ^ fmul(d, 9) ^ fmul(e, 14);
    }
}

#[inline]
fn mix_word(x: u32) -> u32 {
    let a = (x >> 24) as u8;
    let b = (x >> 16) as u8;
    let d = (x >> 8) as u8;
    let e = (x & 0xFF) as u8;
    let a2 = xtime(a);
    let b2 = xtime(b);
    let d2 = xtime(d);
    let e2 = xtime(e);
    (u32::from(a2 ^ b ^ b2 ^ d ^ e) << 24)
        | (u32::from(a ^ b2 ^ d ^ d2 ^ e) << 16)
        | (u32::from(a ^ b ^ d2 ^ e ^ e2) << 8)
        | u32::from(a ^ a2 ^ b ^ d ^ e2)
}

#[inline]
fn inv_mix_word(x: u32) -> u32 {
    let mut col = [0u8; 16];
    col[0] = (x >> 24) as u8;
    col[1] = (x >> 16) as u8;
    col[2] = (x >> 8) as u8;
    col[3] = (x & 0xFF) as u8;
    inv_mix_columns(&mut col);
    (u32::from(col[0]) << 24)
        | (u32::from(col[1]) << 16)
        | (u32::from(col[2]) << 8)
        | u32::from(col[3])
}

/// Symmetric AES-192-CBC zero-IV engine matching native `VCAES` (`RF_Online_415.bin`).
#[derive(Debug, Clone)]
pub struct VcAes {
    enc: [u32; AES192_ROUND_WORDS],
    dec: [u32; AES192_ROUND_WORDS],
}

impl VcAes {
    /// Initializes Client-side keys (`sub_553030`):
    /// - C2S encrypt schedule derived via `MixWord` from `NATIVE_CLIENT_DEC_KEY` (`unk_BB0038`)
    /// - S2C decrypt schedule derived via `InvMixWord` from `NATIVE_SERVER_ENC_KEY` (`unk_BAFF40`)
    pub fn native_client() -> Self {
        let mut enc = [0u32; AES192_ROUND_WORDS];
        let mut dec = [0u32; AES192_ROUND_WORDS];
        for c in 0..4 {
            enc[c] = NATIVE_CLIENT_DEC_KEY[4 * AES192_ROUNDS + c];
            enc[4 * AES192_ROUNDS + c] = NATIVE_CLIENT_DEC_KEY[c];
            dec[c] = NATIVE_SERVER_ENC_KEY[4 * AES192_ROUNDS + c];
            dec[4 * AES192_ROUNDS + c] = NATIVE_SERVER_ENC_KEY[c];
        }
        for r in 1..AES192_ROUNDS {
            for c in 0..4 {
                enc[4 * r + c] = mix_word(NATIVE_CLIENT_DEC_KEY[4 * (AES192_ROUNDS - r) + c]);
                dec[4 * r + c] = inv_mix_word(NATIVE_SERVER_ENC_KEY[4 * (AES192_ROUNDS - r) + c]);
            }
        }
        Self { enc, dec }
    }

    /// Initializes Server-side schedules directly for loopback unit verification against `ZoneServer`.
    pub fn native_server() -> Self {
        Self {
            enc: NATIVE_SERVER_ENC_KEY,
            dec: NATIVE_CLIENT_DEC_KEY,
        }
    }

    pub fn encrypt_block(&self, input: &[u8; 16]) -> [u8; 16] {
        let mut st = *input;
        add_round_key(&mut st, &self.enc, 0);
        for round in 1..AES192_ROUNDS {
            for b in &mut st {
                *b = SBOX[*b as usize];
            }
            shift_rows(&mut st);
            mix_columns(&mut st);
            add_round_key(&mut st, &self.enc, round);
        }
        for b in &mut st {
            *b = SBOX[*b as usize];
        }
        shift_rows(&mut st);
        add_round_key(&mut st, &self.enc, AES192_ROUNDS);
        st
    }

    pub fn decrypt_block(&self, input: &[u8; 16]) -> [u8; 16] {
        let mut st = *input;
        add_round_key(&mut st, &self.dec, 0);
        for round in 1..AES192_ROUNDS {
            inv_shift_rows(&mut st);
            for b in &mut st {
                *b = RSBOX[*b as usize];
            }
            inv_mix_columns(&mut st);
            add_round_key(&mut st, &self.dec, round);
        }
        inv_shift_rows(&mut st);
        for b in &mut st {
            *b = RSBOX[*b as usize];
        }
        add_round_key(&mut st, &self.dec, AES192_ROUNDS);
        st
    }

    /// Encrypts `plain` using native `sub_893800` AES-192-CBC zero-IV with previous-ciphertext tail copy.
    pub fn encrypt_cbc_zero_iv(&self, plain: &[u8]) -> Vec<u8> {
        if plain.is_empty() {
            return Vec::new();
        }
        let padded_len = plain.len().div_ceil(AES_BLOCK_SIZE) * AES_BLOCK_SIZE;
        let mut out = Vec::with_capacity(padded_len);
        let mut ivec = [0u8; AES_BLOCK_SIZE];

        for chunk in plain.chunks(AES_BLOCK_SIZE) {
            let mut block = [0u8; AES_BLOCK_SIZE];
            for j in 0..AES_BLOCK_SIZE {
                let p = if j < chunk.len() { chunk[j] } else { 0 };
                block[j] = ivec[j] ^ p;
            }
            let encrypted = self.encrypt_block(&block);
            out.extend_from_slice(&encrypted);
            ivec = encrypted;
        }
        out
    }

    /// Decrypts `cipher` (must be a non-empty multiple of 16 bytes) using native `sub_893A20`.
    pub fn decrypt_cbc_zero_iv(&self, cipher: &[u8]) -> Option<Vec<u8>> {
        if cipher.is_empty() || cipher.len() % AES_BLOCK_SIZE != 0 {
            return None;
        }
        let mut out = Vec::with_capacity(cipher.len());
        let mut ivec = [0u8; AES_BLOCK_SIZE];

        for chunk in cipher.chunks_exact(AES_BLOCK_SIZE) {
            let block: [u8; 16] = chunk.try_into().ok()?;
            let dec = self.decrypt_block(&block);
            for j in 0..AES_BLOCK_SIZE {
                out.push(dec[j] ^ ivec[j]);
            }
            ivec = block;
        }
        Some(out)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn client_schedule_matches_measured_pe_words() {
        let client = VcAes::native_client();
        // Verified against R-NET-01 §1: client ENC[0..4] == server ClientDecKey[48..52]
        assert_eq!(
            &client.enc[0..4],
            &[1_015_115_992, 1_564_720_655, 1_318_513_003, 1_852_446_952]
        );
        // Client DEC[48..52] == server ServerEncKey[0..4]
        assert_eq!(
            &client.dec[48..52],
            &[1_015_116_712, 1_564_720_863, 1_251_733_099, 1_852_446_952]
        );
    }

    #[test]
    fn asymmetric_client_server_cbc_roundtrip_with_tail_rule() {
        let client = VcAes::native_client();
        let server = VcAes::native_server();

        for len in [1usize, 4, 5, 15, 16, 17, 31, 32, 62, 278] {
            let payload: Vec<u8> = (0..len).map(|i| ((i * 37 + 11) & 0xFF) as u8).collect();

            // Client -> Server
            let c2s_cipher = client.encrypt_cbc_zero_iv(&payload);
            let c2s_plain = server.decrypt_cbc_zero_iv(&c2s_cipher).unwrap();
            assert_eq!(&c2s_plain[..len], &payload[..]);

            // Server -> Client
            let s2c_cipher = server.encrypt_cbc_zero_iv(&payload);
            let s2c_plain = client.decrypt_cbc_zero_iv(&s2c_cipher).unwrap();
            assert_eq!(&s2c_plain[..len], &payload[..]);
        }
    }
}
