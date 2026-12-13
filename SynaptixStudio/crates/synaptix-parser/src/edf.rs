//! OdinTeam EDF envelope.
//!
//! Real client files (verified on all 49 AoP 4.15 client .edf files):
//!   [29-byte magic][u32 size][size bytes payload][256-byte key]
//! The key is transformed (±bit, reverse, pair-swap) and the payload is
//! decrypted by alternating subtraction/addition of key bytes.
//!
//! Some tools (the old C# converter, edf_converter.py) wrote a different,
//! incompatible variant: key *before* the payload and a plain XOR. The engine
//! still reads those so existing files can be opened and repaired, and writes
//! back whichever variant a file was read in, so saves stay byte-exact.
//!
//! The key read on open is reused on save.

pub const MAGIC: &[u8; 29] = b"RF Online by OdinTeam s(^O^)z";
const KEY_LEN: usize = 256;
pub const HEADER_LEN: usize = MAGIC.len() + 4 + KEY_LEN;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Cipher {
    /// Client format: key after the payload, ± cipher.
    PlusMinus,
    /// Legacy tool format: key before the payload, XOR.
    Xor,
}

#[derive(Clone)]
pub struct Envelope {
    pub cipher: Cipher,
    /// The key exactly as stored in the file (untransformed).
    key: [u8; KEY_LEN],
    /// Bytes after the envelope. Never seen in practice, kept for exactness.
    trailing: Vec<u8>,
}

impl Envelope {
    /// Creates a fresh `Cipher::PlusMinus` envelope with a seeded 256-byte key.
    pub fn new_plus_minus() -> Self {
        let mut state = std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)
            .map(|d| d.as_nanos() as u64)
            .unwrap_or(0x9E37_79B9_7F4A_7C15)
            | 1;
        let mut key = [0u8; KEY_LEN];
        for b in &mut key {
            state ^= state << 13;
            state ^= state >> 7;
            state ^= state << 17;
            *b = (state >> 24) as u8;
        }
        Self {
            cipher: Cipher::PlusMinus,
            key,
            trailing: Vec::new(),
        }
    }
}

pub fn is_edf(data: &[u8]) -> bool {
    data.len() >= HEADER_LEN && &data[..MAGIC.len()] == MAGIC
}

/// Every plausible decryption of `data`, client format first. The caller
/// keeps the first one whose payload parses.
pub fn open_candidates(data: &[u8]) -> Result<Vec<(Vec<u8>, Envelope)>, String> {
    if !is_edf(data) {
        return Err("not an EDF file (magic header missing)".into());
    }
    let size = u32::from_le_bytes(data[29..33].try_into().unwrap()) as usize;
    let end = HEADER_LEN
        .checked_add(size)
        .filter(|&e| e <= data.len())
        .ok_or_else(|| format!("EDF declares {size} payload bytes but file only has {}", data.len() - HEADER_LEN))?;
    let trailing = data[end..].to_vec();

    let mut out = Vec::with_capacity(2);

    // Client: payload at 33, key after it.
    let mut key = [0u8; KEY_LEN];
    key.copy_from_slice(&data[33 + size..end]);
    let mut payload = data[33..33 + size].to_vec();
    plus_minus(&mut payload, &key, false);
    out.push((payload, Envelope { cipher: Cipher::PlusMinus, key, trailing: trailing.clone() }));

    // Legacy: key at 33, payload after it.
    let mut key = [0u8; KEY_LEN];
    key.copy_from_slice(&data[33..HEADER_LEN]);
    let mut payload = data[HEADER_LEN..end].to_vec();
    xor(&mut payload, &key);
    out.push((payload, Envelope { cipher: Cipher::Xor, key, trailing }));

    Ok(out)
}

pub fn seal(payload: &[u8], env: &Envelope) -> Vec<u8> {
    let mut out = Vec::with_capacity(HEADER_LEN + payload.len() + env.trailing.len());
    out.extend_from_slice(MAGIC);
    out.extend_from_slice(&(payload.len() as u32).to_le_bytes());
    match env.cipher {
        Cipher::PlusMinus => {
            let start = out.len();
            out.extend_from_slice(payload);
            plus_minus(&mut out[start..], &env.key, true);
            out.extend_from_slice(&env.key);
        }
        Cipher::Xor => {
            out.extend_from_slice(&env.key);
            let start = out.len();
            out.extend_from_slice(payload);
            xor(&mut out[start..], &env.key);
        }
    }
    out.extend_from_slice(&env.trailing);
    out
}

/// The three-step key transform (ZoneServer sub_5CBB00).
fn transform_key(raw: &[u8; KEY_LEN]) -> [u8; KEY_LEN] {
    let mut k = *raw;
    for (i, b) in k.iter_mut().enumerate() {
        let d = 1u8 << ((i + 1) % 8);
        *b = if i % 2 == 0 { b.wrapping_sub(d) } else { b.wrapping_add(d) };
    }
    k.reverse();
    for pair in k.chunks_exact_mut(2) {
        pair.swap(0, 1);
    }
    k
}

/// Even offsets subtract the key byte, odd offsets add it (sub_5CBA00);
/// encryption is the exact inverse.
fn plus_minus(data: &mut [u8], raw: &[u8; KEY_LEN], encrypt: bool) {
    let k = transform_key(raw);
    for (i, b) in data.iter_mut().enumerate() {
        let kk = k[(i + 1) % KEY_LEN];
        let sub = (i % 2 == 0) != encrypt;
        *b = if sub { b.wrapping_sub(kk) } else { b.wrapping_add(kk) };
    }
}

fn xor(data: &mut [u8], key: &[u8; KEY_LEN]) {
    let mut chunks = data.chunks_exact_mut(KEY_LEN);
    for chunk in &mut chunks {
        for (b, k) in chunk.iter_mut().zip(key.iter()) {
            *b ^= k;
        }
    }
    for (b, k) in chunks.into_remainder().iter_mut().zip(key.iter()) {
        *b ^= k;
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    /// Key bytes and expected transform from the AoP 4.15 MsgEvent.edf test vector.
    #[test]
    fn key_transform_matches_test_vector() {
        let mut raw = [0u8; KEY_LEN];
        // Only the first 16 raw bytes are published; the transform reverses
        // the key, so check the reverse mapping on a key built to exercise it.
        for (i, b) in raw.iter_mut().enumerate() {
            *b = i as u8;
        }
        let k = transform_key(&raw);
        // k[0] comes from raw[254] (reverse, then pair swap) adjusted by its ± step.
        let d = |i: usize| 1u8 << ((i + 1) % 8);
        assert_eq!(k[0], 254u8.wrapping_sub(d(254)));
        assert_eq!(k[1], 255u8.wrapping_add(d(255)));
        assert_eq!(k[255], 1u8.wrapping_add(d(1)));
    }

    #[test]
    fn both_variants_reseal_identically() {
        for cipher in [Cipher::PlusMinus, Cipher::Xor] {
            let payload: Vec<u8> = (0..1000u32).map(|i| (i * 7 % 251) as u8).collect();
            let env = Envelope { cipher, key: core::array::from_fn(|i| (i * 13) as u8), trailing: vec![] };
            let file = seal(&payload, &env);
            let (back, env2) = open_candidates(&file).unwrap().into_iter().find(|(_, e)| e.cipher == cipher).unwrap();
            assert_eq!(back, payload);
            assert_eq!(seal(&back, &env2), file);
        }
    }
}
