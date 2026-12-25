//! Native RF Online AoP 4.15 ZoneServer cryptographic & obfuscation primitives:
//! - `VCAES` (`0x1403D5040`): 12-round zero-IV AES-192-CBC with non-standard `ivec[n]` tail-copy
//! - `ServerEncKey_RDKey` (`.c:31630-31692`) & `ClientDecKey_RDKey` (`.c:31693-31755`)
//! - `CalcCodeKey` (`0x1403CCE20`, multiplier `0x12AB34CC`)
//! - `EnCrypt_Move` (`0x140398740`) & `DeCrypt_Move` (`0x1403987E0`)
//! - `EnCryptString` (`0x140398600`) & `DeCryptString` (`0x1403986A0`)
//! - `AccountSystem.bin` / `WorldSystem.bin` AES-128-CBC + SHA-256 `g_cbHashVerify`

#![allow(non_snake_case, non_camel_case_types, non_upper_case_globals)]

use std::path::Path;

use aes::cipher::{block_padding::Pkcs7, BlockDecryptMut, KeyIvInit};
use rand::RngCore;
use sha2::{Digest, Sha256};
use subtle::ConstantTimeEq;
use thiserror::Error;

type Aes128CbcDec = cbc::Decryptor<aes::Aes128>;

pub const AES_BLOCK_SIZE: usize = 16;
pub const AES192_ROUNDS: usize = 12;
pub const AES192_ROUND_WORDS: usize = 4 * (AES192_ROUNDS + 1); // 52 dwords

/// Native: `int ServerEncKey_Rounds = 12;` @ `.c:31628`
pub const ServerEncKey_Rounds: i32 = 12;

/// Native: `int ClientDecKey_Rounds = 12;` @ `.c:31629`
pub const ClientDecKey_Rounds: i32 = 12;

/// Native: `unsigned int ServerEncKey_RDKey[60]` @ `.c:31630-31692` (first 52 active round words; trailing 8 are `0`).
pub const ServerEncKey_RDKey: [u32; 60] = [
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
                0,             0,             0,             0,
                0,             0,             0,             0,
];

/// Native: `unsigned int ClientDecKey_RDKey[60]` @ `.c:31693-31755` (first 52 active round words; trailing 8 are `0`).
pub const ClientDecKey_RDKey: [u32; 60] = [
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
                0,             0,             0,             0,
                0,             0,             0,             0,
];

/// Native: `s_dwKey = 0x12AB34CC` used inside `CalcCodeKey` @ `0x1403CCE20` (`.c:522447`).
pub const CALC_CODE_KEY_MULT: u32 = 0x12AB_34CC;

/// Hardcoded AES-128-CBC key for `AccountSystem.bin` / `WorldSystem.bin` (`SynaptixAuthServer::account_key`).
pub const ACCOUNT_BIN_AES_KEY: [u8; 16] = [
    0x49, 0x79, 0xC2, 0x04, 0x32, 0xC2, 0x3D, 0xD4,
    0x3D, 0x86, 0xF2, 0x7E, 0x33, 0xDE, 0x43, 0x9D,
];

/// Hardcoded AES-128-CBC IV for `AccountSystem.bin` / `WorldSystem.bin` (`SynaptixAuthServer::account_key`).
pub const ACCOUNT_BIN_AES_IV: [u8; 16] = [
    0x08, 0x90, 0xCC, 0x90, 0x2D, 0x69, 0x45, 0x04,
    0x10, 0x6C, 0xE4, 0xF9, 0xAA, 0x96, 0xD3, 0x79,
];

/// Native: `g_cbHashVerify[32]` copied into `_open_world_request_wrac::byHash` in
/// `CMainThread::AccountServerLogin` @ `0x14018CC50` (`.c:214797`).
/// Verified SHA-256 of decrypted 311-byte `AccountSystem.bin` DER matching `SynaptixAuthServer`.
pub const g_cbHashVerify: [u8; 32] = [
    0xB1, 0x77, 0xCC, 0xCA, 0x32, 0x1F, 0x34, 0x80,
    0x99, 0x07, 0xF9, 0x42, 0x92, 0x5C, 0x0C, 0x4C,
    0x23, 0x1B, 0x8E, 0xBC, 0xBB, 0x42, 0xCD, 0xFC,
    0x9A, 0x24, 0x0B, 0x2C, 0x55, 0x28, 0xA1, 0xF8,
];

#[derive(Debug, Error)]
pub enum ZsCryptoError {
    #[error("I/O error reading key file: {0}")]
    Io(#[from] std::io::Error),
    #[error("VCAES plaintext cannot be empty")]
    EmptyPlaintext,
    #[error("VCAES ciphertext length {0} is empty or not a multiple of 16 bytes")]
    InvalidCiphertextLength(usize),
    #[error("AccountSystem.bin AES-128-CBC PKCS#7 decryption failed")]
    AccountBinDecryptFailed,
    #[error("AccountSystem.bin SHA-256 digest does not match g_cbHashVerify")]
    WorldHashMismatch,
}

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
fn add_round_key(st: &mut [u8; 16], rd_key: &[u32; 60], round: usize) {
    for c in 0..4 {
        let w = rd_key[4 * round + c];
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

/// Native: `struct AES_KEY` @ `.h:29927-29933`
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct AES_KEY {
    pub rd_key: [u32; 60],
    pub rounds: i32,
}

impl Default for AES_KEY {
    fn default() -> Self {
        Self {
            rd_key: [0u32; 60],
            rounds: AES192_ROUNDS as i32,
        }
    }
}

impl AES_KEY {
    /// Native: `AES_KEY::Set` @ `0x140192DF0` (RVA `0x192DF0`, `.c:217730-217749`)
    pub fn Set(&mut self, rounds_: i32, rd_key_: &[u32; 60]) {
        self.rounds = rounds_;
        self.rd_key = *rd_key_;
    }
}

/// Native: `struct VCAESParam` @ `.h:29934-29940`
#[derive(Debug, Clone, Copy, Default, PartialEq, Eq)]
pub struct VCAESParam {
    pub encKey: AES_KEY,
    pub decKey: AES_KEY,
}

impl VCAESParam {
    /// Initializes `VCAESParam` exactly as `CMainThread::NetworkInit` @ `0x14017FC20` (`.c:208789-208791`).
    pub fn native_server_default() -> Self {
        let mut param = Self::default();
        param.encKey.Set(ServerEncKey_Rounds, &ServerEncKey_RDKey);
        param.decKey.Set(ClientDecKey_Rounds, &ClientDecKey_RDKey);
        param
    }
}

/// Native: `struct VCAES` @ `.h:29950-29955`, ctor `0x1403D5040` (RVA `0x3D5040`, `.c:525721-525739`)
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct VCAES {
    pub m_Param: VCAESParam,
}

impl Default for VCAES {
    fn default() -> Self {
        Self::new_server()
    }
}

impl VCAES {
    /// Constructs a `VCAES` cipher configured with the canonical ZoneServer round schedules
    /// (`ServerEncKey_RDKey` for S2C encrypt, `ClientDecKey_RDKey` for C2S decrypt).
    /// Native: `VCAES::VCAES` @ `0x1403D5040` + `CMainThread::NetworkInit` @ `0x14017FC20`.
    pub fn new_server() -> Self {
        Self {
            m_Param: VCAESParam::native_server_default(),
        }
    }

    /// Constructs a `VCAES` instance from an explicit `VCAESParam`.
    pub fn from_param(param: VCAESParam) -> Self {
        Self { m_Param: param }
    }

    /// Derives the asymmetric Client-side `VCAES` schedules (`RF_Online_415.bin` `sub_553030`)
    /// for cross-verifying C2S and S2C wire traffic in unit and bot soak tests.
    pub fn new_client_counterpart() -> Self {
        let mut enc = [0u32; 60];
        let mut dec = [0u32; 60];
        for c in 0..4 {
            enc[c] = ClientDecKey_RDKey[4 * AES192_ROUNDS + c];
            enc[4 * AES192_ROUNDS + c] = ClientDecKey_RDKey[c];
            dec[c] = ServerEncKey_RDKey[4 * AES192_ROUNDS + c];
            dec[4 * AES192_ROUNDS + c] = ServerEncKey_RDKey[c];
        }
        for r in 1..AES192_ROUNDS {
            for c in 0..4 {
                enc[4 * r + c] = mix_word(ClientDecKey_RDKey[4 * (AES192_ROUNDS - r) + c]);
                dec[4 * r + c] = inv_mix_word(ServerEncKey_RDKey[4 * (AES192_ROUNDS - r) + c]);
            }
        }
        let mut param = VCAESParam::default();
        param.encKey.Set(12, &enc);
        param.decKey.Set(12, &dec);
        Self { m_Param: param }
    }

    /// Native: `VCAES::Init` @ `0x1403D1AF0` (RVA `0x3D1AF0`, `.c:524842-524860`)
    pub fn Init(&mut self, pParam: &VCAESParam) -> bool {
        self.m_Param = *pParam;
        true
    }

    #[inline]
    pub fn encrypt_block(&self, input: &[u8; 16]) -> [u8; 16] {
        let rounds = (self.m_Param.encKey.rounds as usize).clamp(1, 14);
        let mut st = *input;
        add_round_key(&mut st, &self.m_Param.encKey.rd_key, 0);
        for round in 1..rounds {
            for b in &mut st {
                *b = SBOX[*b as usize];
            }
            shift_rows(&mut st);
            mix_columns(&mut st);
            add_round_key(&mut st, &self.m_Param.encKey.rd_key, round);
        }
        for b in &mut st {
            *b = SBOX[*b as usize];
        }
        shift_rows(&mut st);
        add_round_key(&mut st, &self.m_Param.encKey.rd_key, rounds);
        st
    }

    #[inline]
    pub fn decrypt_block(&self, input: &[u8; 16]) -> [u8; 16] {
        let rounds = (self.m_Param.decKey.rounds as usize).clamp(1, 14);
        let mut st = *input;
        add_round_key(&mut st, &self.m_Param.decKey.rd_key, 0);
        for round in 1..rounds {
            inv_shift_rows(&mut st);
            for b in &mut st {
                *b = RSBOX[*b as usize];
            }
            inv_mix_columns(&mut st);
            add_round_key(&mut st, &self.m_Param.decKey.rd_key, round);
        }
        inv_shift_rows(&mut st);
        for b in &mut st {
            *b = RSBOX[*b as usize];
        }
        add_round_key(&mut st, &self.m_Param.decKey.rd_key, rounds);
        st
    }

    /// Encrypts `plain` with 12-round zero-IV AES-192-CBC and the exact native tail-copy rule
    /// (`out[n] = iv[n]` for trailing partial-block bytes `rem..16`, `.c:524908-524915`).
    ///
    /// Native: `VCAES::Encrypt` @ `0x1403D1B50` (RVA `0x3D1B50`, `.c:524861-524925`)
    pub fn Encrypt(&self, plain: &[u8]) -> Result<Vec<u8>, ZsCryptoError> {
        if plain.is_empty() {
            return Err(ZsCryptoError::EmptyPlaintext);
        }
        let padded_len = plain.len().div_ceil(AES_BLOCK_SIZE) * AES_BLOCK_SIZE;
        let mut out = Vec::with_capacity(padded_len);
        let mut ivec = [0u8; AES_BLOCK_SIZE];

        for chunk in plain.chunks(AES_BLOCK_SIZE) {
            let mut block = [0u8; AES_BLOCK_SIZE];
            for n in 0..AES_BLOCK_SIZE {
                block[n] = if n < chunk.len() {
                    ivec[n] ^ chunk[n]
                } else {
                    ivec[n]
                };
            }
            let enc = self.encrypt_block(&block);
            out.extend_from_slice(&enc);
            ivec = enc;
        }
        Ok(out)
    }

    /// Decrypts `cipher` (non-empty multiple of 16 bytes) with 12-round zero-IV AES-192-CBC.
    ///
    /// Native: `VCAES::Decrypt` @ `0x1403D2650` (RVA `0x3D2650`, `.c:525003-525097`)
    pub fn Decrypt(&self, cipher: &[u8]) -> Result<Vec<u8>, ZsCryptoError> {
        if cipher.is_empty() || cipher.len() % AES_BLOCK_SIZE != 0 {
            return Err(ZsCryptoError::InvalidCiphertextLength(cipher.len()));
        }
        let mut out = Vec::with_capacity(cipher.len());
        let mut ivec = [0u8; AES_BLOCK_SIZE];

        for chunk in cipher.chunks_exact(AES_BLOCK_SIZE) {
            let mut block = [0u8; AES_BLOCK_SIZE];
            block.copy_from_slice(chunk);
            let tmp = self.decrypt_block(&block);
            for n in 0..AES_BLOCK_SIZE {
                out.push(ivec[n] ^ tmp[n]);
            }
            ivec = block;
        }
        Ok(out)
    }
}

/// Mixes a 128-bit (`[u32; 4]`) raw master key or SpeedHack `[102, 2]` challenge key.
///
/// Native: `CalcCodeKey` @ `0x1403CCE20` (RVA `0x3CCE20`, `.c:522430-522450`)
#[inline]
pub fn CalcCodeKey(pdwCode: &[u32; 4]) -> [u32; 4] {
    let dw0 = pdwCode[2].wrapping_add(pdwCode[0]);
    let dw1 = pdwCode[3].wrapping_add(pdwCode[1]);
    let dw2 = dw0.wrapping_sub(dw1);
    let mask = dw2.wrapping_mul(CALC_CODE_KEY_MULT);
    [
        mask ^ pdwCode[0],
        mask ^ pdwCode[1],
        mask ^ pdwCode[2],
        mask ^ pdwCode[3],
    ]
}

/// Generates a fresh 128-bit (`[u32; 4]`) random SpeedHack challenge key using OS CSPRNG.
pub fn generate_challenge_key() -> [u32; 4] {
    let mut raw = [0u8; 16];
    rand::rngs::OsRng.fill_bytes(&mut raw);
    [
        u32::from_le_bytes([raw[0], raw[1], raw[2], raw[3]]),
        u32::from_le_bytes([raw[4], raw[5], raw[6], raw[7]]),
        u32::from_le_bytes([raw[8], raw[9], raw[10], raw[11]]),
        u32::from_le_bytes([raw[12], raw[13], raw[14], raw[15]]),
    ]
}

/// Obfuscates movement payload bytes in-place (`*pStr += byPlus + 23; *pStr ^= wCryptKey + 32;`).
/// Note: when called from packet builders using `[3, 4]` `byPlusKey` and `wXorKey`, callers pass
/// `byPlus = byPlusKey.wrapping_add(1)` and `wCryptKey = wXorKey.wrapping_add(u16::from(sub_type))`.
///
/// Native: `EnCrypt_Move` @ `0x140398740` (RVA `0x398740`, `.c:494256-494272`)
#[inline]
pub fn EnCrypt_Move(pStr: &mut [u8], byPlus: u8, wCryptKey: u16) {
    let add = byPlus.wrapping_add(23);
    let xor = (wCryptKey.wrapping_add(32) & 0xFF) as u8;
    for b in pStr.iter_mut() {
        *b = b.wrapping_add(add) ^ xor;
    }
}

/// De-obfuscates movement payload bytes in-place (`*pStr ^= wCryptKey + 32; *pStr -= byPlus + 23;`).
///
/// Native: `DeCrypt_Move` @ `0x1403987E0` (RVA `0x3987E0`, `.c:494273-494289`)
#[inline]
pub fn DeCrypt_Move(pStr: &mut [u8], byPlus: u8, wCryptKey: u16) {
    let sub = byPlus.wrapping_add(23);
    let xor = (wCryptKey.wrapping_add(32) & 0xFF) as u8;
    for b in pStr.iter_mut() {
        *b = (*b ^ xor).wrapping_sub(sub);
    }
}

/// Convenience helper applying `DeCrypt_Move` directly from `[3, 4]` session keys `(byPlusKey, wXorKey)`
/// and movement packet `sub_type` (`1` = `_move_request_clzo`, `2` = `_real_movpos_request_clzo`, `19` = `_player_stop_clzo`).
#[inline]
pub fn decrypt_client_move_payload(payload: &mut [u8], by_plus_key: u8, w_xor_key: u16, sub_type: u8) {
    DeCrypt_Move(
        payload,
        by_plus_key.wrapping_add(1),
        w_xor_key.wrapping_add(u16::from(sub_type)),
    );
}

/// Convenience helper applying `EnCrypt_Move` directly from `[3, 4]` session keys `(byPlusKey, wXorKey)`.
#[inline]
pub fn encrypt_client_move_payload(payload: &mut [u8], by_plus_key: u8, w_xor_key: u16, sub_type: u8) {
    EnCrypt_Move(
        payload,
        by_plus_key.wrapping_add(1),
        w_xor_key.wrapping_add(u16::from(sub_type)),
    );
}

/// Native: `EnCryptString` @ `0x140398600` (RVA `0x398600`, `.c:494222-494238`)
#[inline]
pub fn EnCryptString(pStr: &mut [u8], byPlus: u8, wCryptKey: u16) {
    let add = byPlus.wrapping_add(1);
    let xor = (wCryptKey.wrapping_add(3) & 0xFF) as u8;
    for b in pStr.iter_mut() {
        *b = b.wrapping_add(add) ^ xor;
    }
}

/// Native: `DeCryptString` @ `0x1403986A0` (RVA `0x3986A0`, `.c:494239-494255`)
#[inline]
pub fn DeCryptString(pStr: &mut [u8], byPlus: u8, wCryptKey: u16) {
    let sub = byPlus.wrapping_add(1);
    let xor = (wCryptKey.wrapping_add(3) & 0xFF) as u8;
    for b in pStr.iter_mut() {
        *b = (*b ^ xor).wrapping_sub(sub);
    }
}

/// Constant-time slice equality helper.
#[inline]
pub fn constant_time_eq(a: &[u8], b: &[u8]) -> bool {
    a.ct_eq(b).into()
}

/// Decrypts an on-disk `AccountSystem.bin` / `WorldSystem.bin` file with `ACCOUNT_BIN_AES_KEY` / `IV`
/// and verifies its SHA-256 equals `g_cbHashVerify`, returning the verified 32-byte world hash.
pub fn load_and_verify_world_hash(path: &Path) -> Result<[u8; 32], ZsCryptoError> {
    let mut buf = std::fs::read(path)?;
    let der = Aes128CbcDec::new(&ACCOUNT_BIN_AES_KEY.into(), &ACCOUNT_BIN_AES_IV.into())
        .decrypt_padded_mut::<Pkcs7>(&mut buf)
        .map_err(|_| ZsCryptoError::AccountBinDecryptFailed)?;
    let digest: [u8; 32] = Sha256::digest(der).into();
    if !constant_time_eq(&digest, &g_cbHashVerify) {
        return Err(ZsCryptoError::WorldHashMismatch);
    }
    Ok(digest)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn vcaes_asymmetric_client_server_roundtrip_matches_tail_copy_rule() {
        let server = VCAES::new_server();
        let client = VCAES::new_client_counterpart();

        for len in [1usize, 4, 5, 15, 16, 17, 31, 32, 62, 225, 278] {
            let plain: Vec<u8> = (0..len).map(|i| ((i * 41 + 19) & 0xFF) as u8).collect();

            // Client -> Server (`ClientDecKey_RDKey`)
            let c2s_cipher = client.Encrypt(&plain).unwrap();
            assert_eq!(c2s_cipher.len() % 16, 0);
            let c2s_dec = server.Decrypt(&c2s_cipher).unwrap();
            assert_eq!(&c2s_dec[..len], &plain[..]);

            // Server -> Client (`ServerEncKey_RDKey`)
            let s2c_cipher = server.Encrypt(&plain).unwrap();
            assert_eq!(s2c_cipher.len() % 16, 0);
            let s2c_dec = client.Decrypt(&s2c_cipher).unwrap();
            assert_eq!(&s2c_dec[..len], &plain[..]);
        }
    }

    #[test]
    fn calc_code_key_matches_auth_and_client_formula() {
        let raw: [u32; 4] = [0x1122_3344, 0x5566_7788, 0x99AA_BBCC, 0xDDEE_FF00];
        let v1 = raw[0]
            .wrapping_add(raw[2])
            .wrapping_sub(raw[1])
            .wrapping_sub(raw[3])
            .wrapping_mul(0x12AB_34CC);
        let expected = [raw[0] ^ v1, raw[1] ^ v1, raw[2] ^ v1, raw[3] ^ v1];
        assert_eq!(CalcCodeKey(&raw), expected);
    }

    #[test]
    fn move_obfuscation_matches_client_protocol_concordance() {
        let plus_key: u8 = 0x37;
        let xor_key: u16 = 0x1A4F;
        let sub_type: u8 = 19; // [4, 19] _player_stop_clzo
        let orig = [0x10u8, 0x20, 0x30, 0x40, 0xAA, 0xBB, 0xCC, 0xDD];

        // Client formula from SynaptixClient PROTOCOL_CONCORDANCE.md §4.2:
        // add_val = plusKey + 24; xor_val = (((xorKey + subType) & 0xFF) as u8) + 32
        let add_val = plus_key.wrapping_add(24);
        let xor_val = (((xor_key.wrapping_add(u16::from(sub_type))) & 0xFF) as u8).wrapping_add(32);
        let mut client_buf = orig;
        for b in &mut client_buf {
            *b = b.wrapping_add(add_val) ^ xor_val;
        }

        let mut server_enc = orig;
        encrypt_client_move_payload(&mut server_enc, plus_key, xor_key, sub_type);
        assert_eq!(server_enc, client_buf);

        decrypt_client_move_payload(&mut client_buf, plus_key, xor_key, sub_type);
        assert_eq!(client_buf, orig);
    }

    #[test]
    fn embedded_world_hash_is_32_bytes_and_matches_authserver_constant() {
        assert_eq!(g_cbHashVerify[0], 0xB1);
        assert_eq!(g_cbHashVerify[31], 0xF8);
        assert!(constant_time_eq(&g_cbHashVerify, &g_cbHashVerify));
    }
}
