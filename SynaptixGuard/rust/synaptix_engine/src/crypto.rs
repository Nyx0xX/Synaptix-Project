use core::arch::x86_64::{
    __m128i, _mm_aesenc_si128, _mm_aesenclast_si128, _mm_loadu_si128, _mm_setzero_si128,
    _mm_storeu_si128, _mm_xor_si128,
};
use core::ffi::c_void;
use core::mem::MaybeUninit;
use core::ptr;
use core::sync::atomic::Ordering;
use std::cell::RefCell;
use std::panic::{catch_unwind, AssertUnwindSafe};

use crate::stats::{BROADCAST_BATCHES, BROADCAST_FALLBACKS, BROADCAST_PACKETS_ENQUEUED};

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
    key_head: [u32; 8],
    last_word: u32,
    round_keys: [__m128i; 15],
}

impl Default for CachedAesSchedule {
    fn default() -> Self {
        unsafe {
            Self {
                aes_key_ptr: 0,
                rounds: 0,
                key_head: [0; 8],
                last_word: 0,
                round_keys: [_mm_setzero_si128(); 15],
            }
        }
    }
}

thread_local! {
    static TLS_KEY_CACHE: RefCell<CachedAesSchedule> = RefCell::new(CachedAesSchedule::default());
}

/// Executes `f(rounds, &round_keys)` using a thread-local cached AES-NI schedule.
/// Validates key identity via pointer, round count, first 8 words (full 256-bit key material),
/// and final schedule word—eliminating the 240-byte stack copy and comparison on every packet.
#[target_feature(enable = "aes,sse2")]
unsafe fn with_schedule<R>(
    aes_key_ptr: *const u8,
    f: impl FnOnce(u32, &[__m128i; 15]) -> R,
) -> Option<R> {
    if aes_key_ptr.is_null() {
        return None;
    }

    let rounds = ptr::read_unaligned(aes_key_ptr.add(60 * 4) as *const i32);
    if rounds != 10 && rounds != 12 && rounds != 14 {
        return None;
    }

    let rounds_u = rounds as u32;
    let word_count = (rounds_u as usize + 1) * 4;
    let rd_key_ptr = aes_key_ptr as *const u32;

    let key_head = [
        ptr::read_unaligned(rd_key_ptr.add(0)),
        ptr::read_unaligned(rd_key_ptr.add(1)),
        ptr::read_unaligned(rd_key_ptr.add(2)),
        ptr::read_unaligned(rd_key_ptr.add(3)),
        ptr::read_unaligned(rd_key_ptr.add(4)),
        ptr::read_unaligned(rd_key_ptr.add(5)),
        ptr::read_unaligned(rd_key_ptr.add(6)),
        ptr::read_unaligned(rd_key_ptr.add(7)),
    ];
    let last_word = ptr::read_unaligned(rd_key_ptr.add(word_count - 1));

    TLS_KEY_CACHE.with(|cell| {
        let mut cache = cell.borrow_mut();
        if cache.aes_key_ptr != aes_key_ptr as usize
            || cache.rounds != rounds_u
            || cache.key_head != key_head
            || cache.last_word != last_word
        {
            for r in 0..=(rounds_u as usize) {
                let base = r * 4;
                let words: [u32; 4] = [
                    ptr::read_unaligned(rd_key_ptr.add(base)).swap_bytes(),
                    ptr::read_unaligned(rd_key_ptr.add(base + 1)).swap_bytes(),
                    ptr::read_unaligned(rd_key_ptr.add(base + 2)).swap_bytes(),
                    ptr::read_unaligned(rd_key_ptr.add(base + 3)).swap_bytes(),
                ];
                cache.round_keys[r] = _mm_loadu_si128(words.as_ptr() as *const __m128i);
            }
            cache.aes_key_ptr = aes_key_ptr as usize;
            cache.rounds = rounds_u;
            cache.key_head = key_head;
            cache.last_word = last_word;
        }

        Some(f(cache.rounds, &cache.round_keys))
    })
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
    if aes_key_ptr.is_null() || out_enc.is_null() || plain.is_empty() {
        return None;
    }

    let rem = plain.len() & 15;
    let pad = if rem == 0 { 0 } else { 16 - rem };
    let padded_len = plain.len() + pad;
    if padded_len > out_cap {
        return None;
    }

    with_schedule(aes_key_ptr, |rounds, rks| {
        let mut iv = _mm_setzero_si128();
        let mut offset = 0usize;
        let mut chunks = plain.chunks_exact(16);
        for chunk in &mut chunks {
            let blk = _mm_loadu_si128(chunk.as_ptr() as *const __m128i);
            let xored = _mm_xor_si128(blk, iv);
            iv = encrypt_block_aesni(xored, rks, rounds);
            _mm_storeu_si128(out_enc.add(offset) as *mut __m128i, iv);
            offset += 16;
        }

        let tail = chunks.remainder();
        if !tail.is_empty() {
            let mut padded_blk = [0u8; 16];
            padded_blk[..tail.len()].copy_from_slice(tail);
            let blk = _mm_loadu_si128(padded_blk.as_ptr() as *const __m128i);
            let xored = _mm_xor_si128(blk, iv);
            iv = encrypt_block_aesni(xored, rks, rounds);
            _mm_storeu_si128(out_enc.add(offset) as *mut __m128i, iv);
        }

        padded_len
    })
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
    if aes_key_ptr.is_null() || out_frame.is_null() {
        return None;
    }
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

    with_schedule(aes_key_ptr, |rounds, rks| {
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
            let c = encrypt_block_aesni(v, rks, rounds);
            _mm_storeu_si128(out_enc as *mut __m128i, c);
            return wire_size;
        }

        // Block 0: 4-byte _MSG_HEADER + first 12 bytes of payload
        let mut blk0 = [0u8; 16];
        blk0[0] = plain_len_le[0];
        blk0[1] = plain_len_le[1];
        blk0[2] = msg_type[0];
        blk0[3] = msg_type[1];
        blk0[4..16].copy_from_slice(&payload[..12]);

        let mut iv =
            encrypt_block_aesni(_mm_loadu_si128(blk0.as_ptr() as *const __m128i), rks, rounds);
        _mm_storeu_si128(out_enc as *mut __m128i, iv);

        let mut out_off = 16usize;
        let mut chunks = payload[12..].chunks_exact(16);
        for chunk in &mut chunks {
            let blk = _mm_loadu_si128(chunk.as_ptr() as *const __m128i);
            let xored = _mm_xor_si128(blk, iv);
            iv = encrypt_block_aesni(xored, rks, rounds);
            _mm_storeu_si128(out_enc.add(out_off) as *mut __m128i, iv);
            out_off += 16;
        }

        let tail = chunks.remainder();
        if !tail.is_empty() {
            let mut tail_blk = [0u8; 16];
            tail_blk[..tail.len()].copy_from_slice(tail);
            let blk = _mm_loadu_si128(tail_blk.as_ptr() as *const __m128i);
            let xored = _mm_xor_si128(blk, iv);
            iv = encrypt_block_aesni(xored, rks, rounds);
            _mm_storeu_si128(out_enc.add(out_off) as *mut __m128i, iv);
        }

        wire_size
    })
}

/// Single-FFI-call encrypt-once broadcast fan-out (ZS.15 / ZS.19 / ZS.20).
/// Builds & encrypts the frame once via hardware AES-NI (or plain header when `use_crypt == 0`)
/// into an uninitialized stack buffer (`MaybeUninit`) and fans out into recipient `_NET_BUFFER` rings.
/// Returns the number of recipient sockets that received the frame.
#[no_mangle]
pub unsafe extern "C" fn synaptix_broadcast_encrypted(
    p_net_process: *mut c_void,
    p_type2: *const u8,
    p_payload: *const u8,
    payload_len: u16,
    p_recipients: *const u16,
    recipient_count: u32,
) -> u32 {
    let res = catch_unwind(AssertUnwindSafe(|| {
        if p_net_process.is_null()
            || p_type2.is_null()
            || p_recipients.is_null()
            || recipient_count == 0
        {
            return 0;
        }
        if payload_len > 0 && p_payload.is_null() {
            return 0;
        }

        let Some(cfg) = crate::load_config() else {
            BROADCAST_FALLBACKS.fetch_add(1, Ordering::Relaxed);
            return 0;
        };

        let Some(plain_header_len) = 4u16.checked_add(payload_len) else {
            BROADCAST_FALLBACKS.fetch_add(1, Ordering::Relaxed);
            return 0;
        };

        let type_arr = [*p_type2, *p_type2.add(1)];
        let payload_slice = if payload_len == 0 {
            &[]
        } else {
            core::slice::from_raw_parts(p_payload, payload_len as usize)
        };
        let recipients = core::slice::from_raw_parts(p_recipients, recipient_count as usize);

        let mut frame = MaybeUninit::<[u8; MAX_WIRE_FRAME]>::uninit();
        let frame_ptr = frame.as_mut_ptr() as *mut u8;
        let Some(wire_len) = crate::ringbuf::build_wire_frame_for_process(
            cfg,
            p_net_process as *mut u8,
            type_arr,
            payload_slice,
            frame_ptr,
        ) else {
            BROADCAST_FALLBACKS.fetch_add(1, Ordering::Relaxed);
            return 0;
        };

        let wire_slice = core::slice::from_raw_parts(frame_ptr as *const u8, wire_len);
        let Ok((enqueued, _)) = crate::ringbuf::enqueue_prebuilt_frame(
            cfg,
            p_net_process as *mut u8,
            type_arr,
            plain_header_len,
            wire_slice,
            recipients,
            None,
        ) else {
            return 0;
        };

        BROADCAST_BATCHES.fetch_add(1, Ordering::Relaxed);
        if enqueued > 0 {
            BROADCAST_PACKETS_ENQUEUED.fetch_add(enqueued as u64, Ordering::Relaxed);
        }
        enqueued as u32
    }));

    res.unwrap_or(0)
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::abi::{SynaptixEngineInitConfig, SYNAPTIX_ENGINE_ABI_VERSION, SYNAPTIX_FLAG_AES_NI};

    // Minimal FIPS-197 / OpenSSL-style AES reference implementation (AES-128/192/256)
    // purely for byte-for-byte parity verification against AES-NI.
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

    fn expand_aes(user_key: &[u8]) -> RefAesKey {
        let nk = user_key.len() / 4;
        let rounds = match nk {
            4 => 10,
            6 => 12,
            8 => 14,
            _ => panic!("invalid key len"),
        };
        let total_words = (rounds + 1) * 4;
        let mut rk = [0u32; 60];
        for i in 0..nk {
            rk[i] = u32::from_be_bytes([
                user_key[4 * i],
                user_key[4 * i + 1],
                user_key[4 * i + 2],
                user_key[4 * i + 3],
            ]);
        }
        for i in nk..total_words {
            let mut temp = rk[i - 1];
            if i % nk == 0 {
                temp = sub_word(temp.rotate_left(8)) ^ RCON[i / nk - 1];
            } else if nk > 6 && i % nk == 4 {
                temp = sub_word(temp);
            }
            rk[i] = rk[i - nk] ^ temp;
        }
        RefAesKey {
            rd_key: rk,
            rounds: rounds as i32,
        }
    }

    fn xtime(x: u8) -> u8 {
        (x << 1) ^ (((x >> 7) & 1) * 0x1b)
    }

    fn ref_aes_encrypt_block(input: &[u8; 16], key: &RefAesKey) -> [u8; 16] {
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
            block[take..16].copy_from_slice(&iv[take..16]);
            let enc = ref_aes_encrypt_block(&block, key);
            out.extend_from_slice(&enc);
            iv = enc;
            pos += 16;
        }
        out
    }

    fn verify_parity_for_lengths(aes_key: &RefAesKey, payload_lengths: &[usize]) {
        let key_ptr = aes_key as *const RefAesKey as *const u8;
        let mut frame = vec![0u8; MAX_WIRE_FRAME];
        let mut raw_enc = vec![0u8; MAX_WIRE_FRAME];

        for &payload_len in payload_lengths {
            let msg_type = [0x05u8, 0x07u8];
            let payload: Vec<u8> = (0..payload_len)
                .map(|i| ((i * 37 + 13) & 0xff) as u8)
                .collect();

            let mut full_plain = Vec::with_capacity(4 + payload_len);
            full_plain.extend_from_slice(&((4 + payload_len) as u16).to_le_bytes());
            full_plain.extend_from_slice(&msg_type);
            full_plain.extend_from_slice(&payload);

            let expected_enc = ref_vcaes_encrypt(&full_plain, aes_key);
            let expected_pad = if full_plain.len() & 15 == 0 {
                0u8
            } else {
                (16 - (full_plain.len() & 15)) as u8
            };
            let expected_wire_size = (expected_enc.len() + 3) as u16;

            let actual_wire_len = unsafe {
                build_encrypted_wire_frame(key_ptr, msg_type, &payload, frame.as_mut_ptr())
            }
            .expect("wire frame encryption succeeded");

            assert_eq!(actual_wire_len, expected_wire_size as usize);
            assert_eq!(&frame[0..2], &expected_wire_size.to_le_bytes());
            assert_eq!(frame[2], expected_pad);
            assert_eq!(&frame[3..actual_wire_len], expected_enc.as_slice());

            let raw_len = unsafe {
                encrypt_raw_vcaes_aesni(key_ptr, &full_plain, raw_enc.as_mut_ptr(), raw_enc.len())
            }
            .expect("raw encryption succeeded");
            assert_eq!(raw_len, expected_enc.len());
            assert_eq!(&raw_enc[..raw_len], expected_enc.as_slice());
        }
    }

    #[test]
    fn vcaes_aes192_aesni_matches_sw_across_4b_to_16kb_and_padding_boundaries() {
        if !cpu_has_aesni() {
            return;
        }
        let key_bytes: [u8; 24] = [
            0x2b, 0x7e, 0x15, 0x16, 0x28, 0xae, 0xd2, 0xa6, 0xab, 0xf7, 0x15, 0x88, 0x09, 0xcf,
            0x4f, 0x3c, 0x10, 0x21, 0x32, 0x43, 0x54, 0x65, 0x76, 0x87,
        ];
        let aes_key = expand_aes(&key_bytes);

        let mut lengths: Vec<usize> = (0usize..=64).collect();
        lengths.extend(250..=275);
        lengths.extend(1020..=1040);
        lengths.extend(4090..=4112);
        lengths.extend(8188..=8208);
        lengths.extend(16376..=16396); // 16 KB boundary across all 0..15 remainders
        lengths.extend(19964..=19980); // MAX_ENCRYPT_PLAIN (19984 - 4) boundary
        verify_parity_for_lengths(&aes_key, &lengths);
    }

    #[test]
    fn vcaes_aes128_aes256_and_same_address_rekey_invalidation() {
        if !cpu_has_aesni() {
            return;
        }
        let k128: [u8; 16] = [
            0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d,
            0x0e, 0x0f,
        ];
        let k256_a: [u8; 32] = [
            0x60, 0x3d, 0xeb, 0x10, 0x15, 0xca, 0x71, 0xbe, 0x2b, 0x73, 0xae, 0xf0, 0x85, 0x7d,
            0x77, 0x81, 0x1f, 0x35, 0x2c, 0x07, 0x3b, 0x61, 0x08, 0xd7, 0x2d, 0x98, 0x10, 0xa3,
            0x09, 0x14, 0xdf, 0xf4,
        ];
        let k256_b: [u8; 32] = [0xA5; 32];

        // Mutate key in-place at the exact same stack address to verify schedule cache invalidation
        let mut slot = expand_aes(&k128);
        verify_parity_for_lengths(&slot, &[0, 11, 12, 13, 64, 4096]);

        slot = expand_aes(&k256_a);
        verify_parity_for_lengths(&slot, &[0, 12, 13, 255, 16384]);

        slot = expand_aes(&k256_b);
        verify_parity_for_lengths(&slot, &[0, 12, 13, 255, 16384]);
    }

    #[link(name = "kernel32")]
    extern "system" {
        fn InitializeCriticalSection(lpCriticalSection: *mut c_void);
        fn DeleteCriticalSection(lpCriticalSection: *mut c_void);
    }

    #[repr(C)]
    struct MockNetBuffer {
        max_size: u32,
        etr_size: u32,
        pop_rot: u32,
        pop_pnt: u32,
        push_rot: u32,
        push_pnt: u32,
        main_buf: *mut u8,
        cs_push: [u8; 40],
        cs_pop: [u8; 40],
    }

    #[repr(C)]
    struct MockCryptor {
        vtable: usize,
        aes_key: RefAesKey,
    }

    #[test]
    fn synaptix_broadcast_encrypted_encrypts_once_and_fans_out() {
        let _guard = crate::TEST_GLOBAL_LOCK.lock().unwrap();
        if !cpu_has_aesni() {
            return;
        }
        unsafe {
            let key_bytes: [u8; 24] = [0x42; 24];
            let mut cryptor = MockCryptor {
                vtable: 0xDEAD_BEEF,
                aes_key: expand_aes(&key_bytes),
            };

            let max_sockets = 3usize;
            let sock_stride = 0x98usize;
            let mut sockets = vec![0u8; max_sockets * sock_stride];
            let mut send_bufs = Vec::with_capacity(max_sockets);
            let mut rings = Vec::with_capacity(max_sockets);

            for i in 0..max_sockets {
                let mut ring = vec![0u8; 4096 + 256];
                let mut nb = MockNetBuffer {
                    max_size: 4096,
                    etr_size: 256,
                    pop_rot: 0,
                    pop_pnt: 0,
                    push_rot: 0,
                    push_pnt: 0,
                    main_buf: ring.as_mut_ptr(),
                    cs_push: [0; 40],
                    cs_pop: [0; 40],
                };
                InitializeCriticalSection(nb.cs_push.as_mut_ptr() as *mut c_void);
                InitializeCriticalSection(nb.cs_pop.as_mut_ptr() as *mut c_void);
                send_bufs.push(nb);
                rings.push(ring);
                sockets[i * sock_stride + 0x35] = 1;
                sockets[i * sock_stride + 0x36] = 1;
            }

            let mut net_proc = vec![0u8; 0x12000];
            ptr::write(net_proc.as_mut_ptr().add(0x20) as *mut *mut u8, sockets.as_mut_ptr());
            ptr::write(
                net_proc.as_mut_ptr().add(0x10750) as *mut *mut u8,
                send_bufs.as_mut_ptr() as *mut u8,
            );
            ptr::write(
                net_proc.as_mut_ptr().add(0x11568) as *mut *mut MockCryptor,
                &mut cryptor as *mut MockCryptor,
            );
            net_proc[0x11588] = 1; // use_crypt = 1

            let cfg = SynaptixEngineInitConfig {
                abi_version: SYNAPTIX_ENGINE_ABI_VERSION,
                flags: SYNAPTIX_FLAG_AES_NI,
                max_sockets: max_sockets as u32,
                reserved: 0,
                p_net_process: net_proc.as_mut_ptr() as *mut c_void,
                off_net_socket_arr: 0x20,
                off_socket_stride: sock_stride as u32,
                off_sock_accept: 0x35,
                off_sock_sendable: 0x36,
                off_sock_last_send: 0x90,
                off_send_safe: 0x374,
                off_send_safe_size: 0x378,
                off_passable_table: 0x44C,
                off_send_buf_arr: 0x10750,
                off_send_buf_stride: core::mem::size_of::<MockNetBuffer>() as u32,
                off_cur_time: 0x11560,
                off_cryptor_ptr: 0x11568,
                off_use_crypt: 0x11588,
                off_nb_max_size: 0x00,
                off_nb_etr_size: 0x04,
                off_nb_pop_rot: 0x08,
                off_nb_pop_pnt: 0x0C,
                off_nb_push_rot: 0x10,
                off_nb_push_pnt: 0x14,
                off_nb_main_buf: 0x18,
                off_nb_cs_push: 0x20,
                off_nb_cs_pop: 0x20 + 40,
            };

            assert_eq!(crate::synaptix_engine_init(&cfg), 0);

            let msg_type = [0x11u8, 0x22u8];
            let payload: Vec<u8> = (0..45u8).collect();
            let recips = [0u16, 2u16];
            let enq = synaptix_broadcast_encrypted(
                net_proc.as_mut_ptr() as *mut c_void,
                msg_type.as_ptr(),
                payload.as_ptr(),
                payload.len() as u16,
                recips.as_ptr(),
                recips.len() as u32,
            );
            assert_eq!(enq, 2);

            let mut full_plain = Vec::with_capacity(4 + payload.len());
            full_plain.extend_from_slice(&((4 + payload.len()) as u16).to_le_bytes());
            full_plain.extend_from_slice(&msg_type);
            full_plain.extend_from_slice(&payload);
            let expected_enc = ref_vcaes_encrypt(&full_plain, &cryptor.aes_key);
            let expected_wire_len = expected_enc.len() + 3;

            assert_eq!(send_bufs[0].push_pnt as usize, expected_wire_len);
            assert_eq!(send_bufs[1].push_pnt, 0);
            assert_eq!(send_bufs[2].push_pnt as usize, expected_wire_len);
            assert_eq!(&rings[0][3..expected_wire_len], expected_enc.as_slice());
            assert_eq!(&rings[2][3..expected_wire_len], expected_enc.as_slice());

            crate::synaptix_engine_shutdown();
            for nb in &mut send_bufs {
                DeleteCriticalSection(nb.cs_push.as_mut_ptr() as *mut c_void);
                DeleteCriticalSection(nb.cs_pop.as_mut_ptr() as *mut c_void);
            }
        }
    }
}
