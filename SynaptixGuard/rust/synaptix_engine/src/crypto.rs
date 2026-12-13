use core::arch::x86_64::{
    __m128i, _mm_aesenc_si128, _mm_aesenclast_si128, _mm_loadu_si128, _mm_setzero_si128,
    _mm_storeu_si128, _mm_xor_si128,
};
use std::cell::RefCell;

pub const MAX_ENCRYPT_PLAIN: usize = 19984;
pub const MAX_WIRE_FRAME: usize = 20003;

#[inline]
pub fn cpu_has_aesni() -> bool {
    std::arch::is_x86_feature_detected!("aes") && std::arch::is_x86_feature_detected!("sse2")
}

#[derive(Clone, Copy)]
struct CachedAesSchedule {
    aes_key_ptr: usize,
    rounds: u32,
    tag_words: [u32; 4],
    round_keys: [__m128i; 15],
}

impl Default for CachedAesSchedule {
    fn default() -> Self {
        unsafe {
            Self {
                aes_key_ptr: 0,
                rounds: 0,
                tag_words: [0; 4],
                round_keys: [_mm_setzero_si128(); 15],
            }
        }
    }
}

thread_local! {
    static TLS_KEY_CACHE: RefCell<CachedAesSchedule> = RefCell::new(CachedAesSchedule::default());
}

/// Converts OpenSSL-format big-endian `AES_KEY::rd_key` words into little-endian
/// AES-NI `__m128i` round keys, matching `ZoneServer`'s `AES_encrypt` layout.
#[target_feature(enable = "aes,sse2")]
unsafe fn load_schedule_uncached(aes_key_ptr: *const u8) -> Option<(u32, [__m128i; 15])> {
    let rd_key_ptr = aes_key_ptr as *const u32;
    let rounds = *(aes_key_ptr.add(60 * 4) as *const i32);
    if rounds != 10 && rounds != 12 && rounds != 14 {
        return None;
    }

    let rounds_u = rounds as u32;
    let mut rks = [_mm_setzero_si128(); 15];
    for r in 0..=(rounds_u as usize) {
        let base = r * 4;
        let words: [u32; 4] = [
            (*rd_key_ptr.add(base)).swap_bytes(),
            (*rd_key_ptr.add(base + 1)).swap_bytes(),
            (*rd_key_ptr.add(base + 2)).swap_bytes(),
            (*rd_key_ptr.add(base + 3)).swap_bytes(),
        ];
        rks[r] = _mm_loadu_si128(words.as_ptr() as *const __m128i);
    }

    Some((rounds_u, rks))
}

#[target_feature(enable = "aes,sse2")]
unsafe fn encrypt_block_aesni(block: __m128i, rks: &[__m128i; 15], rounds: u32) -> __m128i {
    let mut state = _mm_xor_si128(block, rks[0]);
    let mut r = 1usize;
    let last = rounds as usize;
    while r < last {
        state = _mm_aesenc_si128(state, rks[r]);
        r += 1;
    }
    _mm_aesenclast_si128(state, rks[last])
}

/// Encrypts `plain` using hardware AES-NI in `VCAES::Encrypt` parity mode:
/// - Zero 16-byte initial IV
/// - AES-192-CBC (or AES-128/256 per `AES_KEY::rounds`)
/// - Final partial block `< 16` bytes is zero-padded before `XOR iv`, matching
///   `out[rem..16] = iv[rem..16]` in `ZoneServer` `VCAES::Encrypt @ 0x3D1B50`.
///
/// Returns ciphertext byte length (`padded_len`, a multiple of 16) on success.
///
/// # Safety
/// `aes_key_ptr` must point to a valid ZoneServer `AES_KEY` struct (`u32 rd_key[60]; i32 rounds;`),
/// and `out_enc` must have at least `padded_len` writable bytes.
#[target_feature(enable = "aes,sse2")]
pub unsafe fn encrypt_raw_vcaes_aesni(
    aes_key_ptr: *const u8,
    plain: &[u8],
    out_enc: *mut u8,
    out_cap: usize,
) -> Option<usize> {
    if aes_key_ptr.is_null() || plain.is_empty() {
        return None;
    }

    let rem = plain.len() & 15;
    let pad = if rem == 0 { 0 } else { 16 - rem };
    let padded_len = plain.len() + pad;
    if padded_len > out_cap {
        return None;
    }

    let rd_key_ptr = aes_key_ptr as *const u32;
    let tag: [u32; 4] = [
        *rd_key_ptr,
        *rd_key_ptr.add(1),
        *rd_key_ptr.add(2),
        *rd_key_ptr.add(3),
    ];

    let (rounds, rks) = TLS_KEY_CACHE.with(|cell| {
        let mut cache = cell.borrow_mut();
        if cache.aes_key_ptr == aes_key_ptr as usize && cache.tag_words == tag && cache.rounds != 0
        {
            return Some((cache.rounds, cache.round_keys));
        }
        let loaded = load_schedule_uncached(aes_key_ptr)?;
        cache.aes_key_ptr = aes_key_ptr as usize;
        cache.rounds = loaded.0;
        cache.tag_words = tag;
        cache.round_keys = loaded.1;
        Some(loaded)
    })?;

    let mut iv = _mm_setzero_si128();
    let mut offset = 0usize;
    let mut chunks = plain.chunks_exact(16);
    for chunk in &mut chunks {
        let blk = _mm_loadu_si128(chunk.as_ptr() as *const __m128i);
        let xored = _mm_xor_si128(blk, iv);
        iv = encrypt_block_aesni(xored, &rks, rounds);
        _mm_storeu_si128(out_enc.add(offset) as *mut __m128i, iv);
        offset += 16;
    }

    let tail = chunks.remainder();
    if !tail.is_empty() {
        let mut padded_blk = [0u8; 16];
        padded_blk[..tail.len()].copy_from_slice(tail);
        let blk = _mm_loadu_si128(padded_blk.as_ptr() as *const __m128i);
        let xored = _mm_xor_si128(blk, iv);
        iv = encrypt_block_aesni(xored, &rks, rounds);
        _mm_storeu_si128(out_enc.add(offset) as *mut __m128i, iv);
    }

    Some(padded_len)
}

/// Builds a complete encrypted ZoneServer wire frame (`VCHeader` + VCAES-CBC ciphertext)
/// directly into `out_frame` without copying the plaintext into an intermediate 20 KB buffer.
///
/// Returns total wire byte length (`3 + padded_len`).
///
/// # Safety
/// `aes_key_ptr` must point to a valid `AES_KEY` struct, and `out_frame` must have at
/// least `MAX_WIRE_FRAME` writable bytes.
#[target_feature(enable = "aes,sse2")]
pub unsafe fn build_encrypted_wire_frame(
    aes_key_ptr: *const u8,
    msg_type: [u8; 2],
    payload: &[u8],
    out_frame: *mut u8,
) -> Option<usize> {
    let plain_len = 4usize.checked_add(payload.len())?;
    if plain_len > MAX_ENCRYPT_PLAIN {
        return None;
    }

    let rem = plain_len & 15;
    let padding = if rem == 0 { 0usize } else { 16 - rem };
    let padded_len = plain_len + padding;
    let wire_size = padded_len + 3;
    if wire_size > MAX_WIRE_FRAME {
        return None;
    }

    let rd_key_ptr = aes_key_ptr as *const u32;
    let tag: [u32; 4] = [
        *rd_key_ptr,
        *rd_key_ptr.add(1),
        *rd_key_ptr.add(2),
        *rd_key_ptr.add(3),
    ];

    let (rounds, rks) = TLS_KEY_CACHE.with(|cell| {
        let mut cache = cell.borrow_mut();
        if cache.aes_key_ptr == aes_key_ptr as usize && cache.tag_words == tag && cache.rounds != 0
        {
            return Some((cache.rounds, cache.round_keys));
        }
        let loaded = load_schedule_uncached(aes_key_ptr)?;
        cache.aes_key_ptr = aes_key_ptr as usize;
        cache.rounds = loaded.0;
        cache.tag_words = tag;
        cache.round_keys = loaded.1;
        Some(loaded)
    })?;

    // Write VCHeader { uint16_t encSize; uint8_t paddingSize; }
    let wire_le = (wire_size as u16).to_le_bytes();
    *out_frame = wire_le[0];
    *out_frame.add(1) = wire_le[1];
    *out_frame.add(2) = padding as u8;

    let out_enc = out_frame.add(3);
    let plain_len_le = (plain_len as u16).to_le_bytes();

    // Fast path for tiny packets (header + payload <= 16 bytes -> single AES block)
    if plain_len <= 16 {
        let mut blk = [0u8; 16];
        blk[0] = plain_len_le[0];
        blk[1] = plain_len_le[1];
        blk[2] = msg_type[0];
        blk[3] = msg_type[1];
        if !payload.is_empty() {
            blk[4..4 + payload.len()].copy_from_slice(payload);
        }
        let v = _mm_loadu_si128(blk.as_ptr() as *const __m128i);
        let c = encrypt_block_aesni(v, &rks, rounds);
        _mm_storeu_si128(out_enc as *mut __m128i, c);
        return Some(wire_size);
    }

    // Block 0: 4-byte _MSG_HEADER + first 12 bytes of payload
    let mut blk0 = [0u8; 16];
    blk0[0] = plain_len_le[0];
    blk0[1] = plain_len_le[1];
    blk0[2] = msg_type[0];
    blk0[3] = msg_type[1];
    blk0[4..16].copy_from_slice(&payload[..12]);

    let mut iv = encrypt_block_aesni(_mm_loadu_si128(blk0.as_ptr() as *const __m128i), &rks, rounds);
    _mm_storeu_si128(out_enc as *mut __m128i, iv);

    let mut out_off = 16usize;
    let mut chunks = payload[12..].chunks_exact(16);
    for chunk in &mut chunks {
        let blk = _mm_loadu_si128(chunk.as_ptr() as *const __m128i);
        let xored = _mm_xor_si128(blk, iv);
        iv = encrypt_block_aesni(xored, &rks, rounds);
        _mm_storeu_si128(out_enc.add(out_off) as *mut __m128i, iv);
        out_off += 16;
    }

    let tail = chunks.remainder();
    if !tail.is_empty() {
        let mut tail_blk = [0u8; 16];
        tail_blk[..tail.len()].copy_from_slice(tail);
        let blk = _mm_loadu_si128(tail_blk.as_ptr() as *const __m128i);
        let xored = _mm_xor_si128(blk, iv);
        iv = encrypt_block_aesni(xored, &rks, rounds);
        _mm_storeu_si128(out_enc.add(out_off) as *mut __m128i, iv);
    }

    Some(wire_size)
}

#[cfg(test)]
mod tests {
    use super::*;

    // Minimal FIPS-197 / OpenSSL-style AES-192 reference implementation purely for test parity verification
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
    const RCON: [u32; 10] = [
        0x0100_0000, 0x0200_0000, 0x0400_0000, 0x0800_0000, 0x1000_0000, 0x2000_0000,
        0x4000_0000, 0x8000_0000, 0x1b00_0000, 0x3600_0000,
    ];

    #[repr(C)]
    struct RefAesKey {
        rd_key: [u32; 60],
        rounds: i32,
    }

    fn sub_word(w: u32) -> u32 {
        ((SBOX[((w >> 24) & 0xff) as usize] as u32) << 24)
            | ((SBOX[((w >> 16) & 0xff) as usize] as u32) << 16)
            | ((SBOX[((w >> 8) & 0xff) as usize] as u32) << 8)
            | (SBOX[(w & 0xff) as usize] as u32)
    }

    fn expand_aes192(user_key: &[u8; 24]) -> RefAesKey {
        let mut rk = [0u32; 60];
        for i in 0..6 {
            rk[i] = u32::from_be_bytes([
                user_key[4 * i],
                user_key[4 * i + 1],
                user_key[4 * i + 2],
                user_key[4 * i + 3],
            ]);
        }
        for i in 6..52 {
            let mut temp = rk[i - 1];
            if i % 6 == 0 {
                temp = sub_word(temp.rotate_left(8)) ^ RCON[i / 6 - 1];
            }
            rk[i] = rk[i - 6] ^ temp;
        }
        RefAesKey {
            rd_key: rk,
            rounds: 12,
        }
    }

    fn xtime(x: u8) -> u8 {
        (x << 1) ^ (((x >> 7) & 1) * 0x1b)
    }

    fn ref_aes_encrypt_block(input: &[u8; 16], key: &RefAesKey) -> [u8; 16] {
        let mut state = [0u8; 16];
        for c in 0..4 {
            let w = key.rd_key[c].to_be_bytes();
            for r in 0..4 {
                state[4 * c + r] = input[4 * r + c] ^ w[r]; // col-major view below
            }
        }
        // Standard byte array state[row + 4*col]
        let mut s = *input;
        for c in 0..4 {
            let w = key.rd_key[c].to_be_bytes();
            for r in 0..4 {
                s[4 * c + r] ^= w[r];
            }
        }
        for round in 1..=(key.rounds as usize) {
            for b in &mut s {
                *b = SBOX[*b as usize];
            }
            // ShiftRows on column-major s[row + 4*col]
            let s1 = s[1]; s[1] = s[5]; s[5] = s[9]; s[9] = s[13]; s[13] = s1;
            let s2 = s[2]; let s6 = s[6]; s[2] = s[10]; s[6] = s[14]; s[10] = s2; s[14] = s6;
            let s15 = s[15]; s[15] = s[11]; s[11] = s[7]; s[7] = s[3]; s[3] = s15;

            if round < key.rounds as usize {
                for c in 0..4 {
                    let i = 4 * c;
                    let (a0, a1, a2, a3) = (s[i], s[i + 1], s[i + 2], s[i + 3]);
                    let t = a0 ^ a1 ^ a2 ^ a3;
                    s[i] = a0 ^ t ^ xtime(a0 ^ a1);
                    s[i + 1] = a1 ^ t ^ xtime(a1 ^ a2);
                    s[i + 2] = a2 ^ t ^ xtime(a2 ^ a3);
                    s[i + 3] = a3 ^ t ^ xtime(a3 ^ a0);
                }
            }
            for c in 0..4 {
                let w = key.rd_key[4 * round + c].to_be_bytes();
                for r in 0..4 {
                    s[4 * c + r] ^= w[r];
                }
            }
        }
        let _ = state;
        s
    }

    fn ref_vcaes_encrypt(plain: &[u8], key: &RefAesKey) -> Vec<u8> {
        let mut iv = [0u8; 16];
        let rem = plain.len() & 15;
        let padded_len = plain.len() + if rem == 0 { 0 } else { 16 - rem };
        let mut out = Vec::with_capacity(padded_len);
        let mut pos = 0usize;
        while pos < plain.len() {
            let take = (plain.len() - pos).min(16);
            let mut block = [0u8; 16];
            for n in 0..take {
                block[n] = iv[n] ^ plain[pos + n];
            }
            for n in take..16 {
                block[n] = iv[n];
            }
            let enc = ref_aes_encrypt_block(&block, key);
            out.extend_from_slice(&enc);
            iv = enc;
            pos += 16;
        }
        out
    }

    #[test]
    fn vcaes_aes192_aesni_matches_openssl_reference_across_all_lengths() {
        if !cpu_has_aesni() {
            return;
        }
        let key_bytes: [u8; 24] = [
            0x2b, 0x7e, 0x15, 0x16, 0x28, 0xae, 0xd2, 0xa6, 0xab, 0xf7, 0x15, 0x88, 0x09, 0xcf,
            0x4f, 0x3c, 0x10, 0x21, 0x32, 0x43, 0x54, 0x65, 0x76, 0x87,
        ];
        let aes_key = expand_aes192(&key_bytes);
        let key_ptr = &aes_key as *const RefAesKey as *const u8;

        for payload_len in 0usize..=260 {
            let msg_type = [0x05u8, 0x07u8];
            let payload: Vec<u8> = (0..payload_len).map(|i| ((i * 37 + 13) & 0xff) as u8).collect();

            let mut full_plain = Vec::with_capacity(4 + payload_len);
            full_plain.extend_from_slice(&((4 + payload_len) as u16).to_le_bytes());
            full_plain.extend_from_slice(&msg_type);
            full_plain.extend_from_slice(&payload);

            let expected_enc = ref_vcaes_encrypt(&full_plain, &aes_key);
            let expected_pad = if full_plain.len() & 15 == 0 {
                0u8
            } else {
                (16 - (full_plain.len() & 15)) as u8
            };
            let expected_wire_size = (expected_enc.len() + 3) as u16;

            let mut frame = vec![0u8; MAX_WIRE_FRAME];
            let actual_wire_len = unsafe {
                build_encrypted_wire_frame(key_ptr, msg_type, &payload, frame.as_mut_ptr())
            }
            .expect("wire frame encryption succeeded");

            assert_eq!(actual_wire_len, expected_wire_size as usize);
            assert_eq!(&frame[0..2], &expected_wire_size.to_le_bytes());
            assert_eq!(frame[2], expected_pad);
            assert_eq!(&frame[3..actual_wire_len], expected_enc.as_slice());

            let mut raw_enc = vec![0u8; expected_enc.len()];
            let raw_len = unsafe {
                encrypt_raw_vcaes_aesni(key_ptr, &full_plain, raw_enc.as_mut_ptr(), raw_enc.len())
            }
            .expect("raw encryption succeeded");
            assert_eq!(raw_len, expected_enc.len());
            assert_eq!(raw_enc, expected_enc);
        }
    }
}
