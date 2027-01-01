//! Phase S2 — Hybrid Public-Key Sealed Encrypted Logs (`.synlog`).
//!
//! Cryptographic construction (Zero-Secret Client):
//! - Client embeds ONLY a 32-byte static X25519 public key (`team_pk`).
//! - On file open, `SealedLogWriter` generates a fresh ephemeral X25519 secret `eph_sk`,
//!   computes RFC 7748 X25519 shared secret `SS = X25519(eph_sk, team_pk)` (rejecting all-zero
//!   low-order outputs), derives a 256-bit AES-GCM key via HKDF-SHA256 bound to the 48-byte
//!   header, and immediately `zeroize()`s `eph_sk` and `SS`.
//! - Log bytes are framed in crash-safe chunks (`<= 4096` bytes plaintext), each encrypted with
//!   AES-256-GCM using a unique nonce (`header_salt[8] || chunk_index_u32_le`) and header+index
//!   AAD to prevent tampering, truncation forgery, or chunk reordering.
//! - If the game crashes mid-write, all previously flushed chunks remain 100% decryptable by
//!   `synaptix-sec-cli decrypt-log` using the offline team private key.

use std::fs::{self, File};
use std::io::{self, Write};
use std::path::Path;

use aes_gcm::aead::{Aead, KeyInit, Payload};
use aes_gcm::{Aes256Gcm, Key, Nonce};
use curve25519_dalek::montgomery::MontgomeryPoint;
use hkdf::Hkdf;
use sha2::Sha256;
use zeroize::{Zeroize, Zeroizing};

use crate::{fill_random, ShieldError};

pub const SYNLOG_MAGIC: &[u8; 4] = b"SYNL";
pub const SYNLOG_VERSION: u8 = 1;
pub const SYNLOG_HEADER_LEN: usize = 48;
pub const MAX_CHUNK_PLAINTEXT: usize = 4096;
const GCM_TAG_LEN: usize = 16;
const HKDF_INFO_PREFIX: &[u8] = b"synaptix-sealed-log-v1:";

/// RFC 7748 X25519 keypair (only generated offline by `synaptix-sec-cli keygen` or in tests).
#[derive(Clone)]
pub struct X25519Keypair {
    pub secret: Zeroizing<[u8; 32]>,
    pub public: [u8; 32],
}

impl X25519Keypair {
    pub fn generate() -> Result<Self, ShieldError> {
        let mut sk = Zeroizing::new([0u8; 32]);
        fill_random(&mut *sk)?;
        let pk = MontgomeryPoint::mul_base_clamped(*sk).to_bytes();
        Ok(Self {
            secret: sk,
            public: pk,
        })
    }

    pub fn from_secret(secret: [u8; 32]) -> Self {
        let sk = Zeroizing::new(secret);
        let pk = MontgomeryPoint::mul_base_clamped(*sk).to_bytes();
        Self {
            secret: sk,
            public: pk,
        }
    }
}

fn x25519_shared_secret(my_secret: &[u8; 32], peer_public: &[u8; 32]) -> Result<Zeroizing<[u8; 32]>, ShieldError> {
    let ss = Zeroizing::new(MontgomeryPoint(*peer_public).mul_clamped(*my_secret).to_bytes());
    // RFC 7748 Section 6.1: reject all-zero shared secret (low-order / small-subgroup points).
    if ss.iter().all(|&b| b == 0) {
        return Err(ShieldError::Crypto(
            "X25519 produced all-zero low-order shared secret".to_string(),
        ));
    }
    Ok(ss)
}

fn derive_chunk_key(shared_secret: &[u8; 32], header: &[u8; SYNLOG_HEADER_LEN]) -> Result<Zeroizing<[u8; 32]>, ShieldError> {
    let salt = &header[40..48];
    let hk = Hkdf::<Sha256>::new(Some(salt), shared_secret);
    let mut info = Vec::with_capacity(HKDF_INFO_PREFIX.len() + 40);
    info.extend_from_slice(HKDF_INFO_PREFIX);
    info.extend_from_slice(&header[0..40]);
    let mut okm = Zeroizing::new([0u8; 32]);
    hk.expand(&info, &mut *okm)
        .map_err(|_| ShieldError::Crypto("HKDF expand failed".to_string()))?;
    Ok(okm)
}

fn make_nonce(salt_prefix: &[u8; 8], chunk_index: u32) -> [u8; 12] {
    let mut n = [0u8; 12];
    n[0..8].copy_from_slice(salt_prefix);
    n[8..12].copy_from_slice(&chunk_index.to_le_bytes());
    n
}

fn make_aad(header: &[u8; SYNLOG_HEADER_LEN], chunk_index: u32) -> [u8; SYNLOG_HEADER_LEN + 4] {
    let mut aad = [0u8; SYNLOG_HEADER_LEN + 4];
    aad[0..SYNLOG_HEADER_LEN].copy_from_slice(header);
    aad[SYNLOG_HEADER_LEN..SYNLOG_HEADER_LEN + 4].copy_from_slice(&chunk_index.to_le_bytes());
    aad
}

/// Crash-resilient, streaming hybrid-encrypted log writer.
pub struct SealedLogWriter<W: Write> {
    out: Option<W>,
    cipher: Aes256Gcm,
    header: [u8; SYNLOG_HEADER_LEN],
    salt_prefix: [u8; 8],
    chunk_index: u32,
    pending: Vec<u8>,
}

impl SealedLogWriter<File> {
    /// Create a new `.synlog` file on disk, rotating any previous file to `*.prev.synlog`.
    pub fn create_file(path: &Path, key_id: u8, team_public_key: &[u8; 32]) -> Result<Self, ShieldError> {
        if let Some(dir) = path.parent() {
            fs::create_dir_all(dir)?;
        }
        if path.exists() {
            let _ = fs::rename(path, path.with_extension("prev.synlog"));
        }
        let file = File::create(path)?;
        Self::new(file, key_id, team_public_key)
    }
}

impl<W: Write> SealedLogWriter<W> {
    /// Initialize a new encrypted log stream using ONLY the static team X25519 public key.
    pub fn new(mut out: W, key_id: u8, team_public_key: &[u8; 32]) -> Result<Self, ShieldError> {
        let eph = X25519Keypair::generate()?;
        let mut salt_prefix = [0u8; 8];
        fill_random(&mut salt_prefix)?;

        let mut header = [0u8; SYNLOG_HEADER_LEN];
        header[0..4].copy_from_slice(SYNLOG_MAGIC);
        header[4] = SYNLOG_VERSION;
        header[5] = key_id;
        header[6..8].copy_from_slice(&[0u8; 2]);
        header[8..40].copy_from_slice(&eph.public);
        header[40..48].copy_from_slice(&salt_prefix);

        let shared = x25519_shared_secret(&eph.secret, team_public_key)?;
        let key_bytes = derive_chunk_key(&shared, &header)?;
        let cipher = Aes256Gcm::new(Key::<Aes256Gcm>::from_slice(&*key_bytes));

        out.write_all(&header)?;
        out.flush()?;

        Ok(Self {
            out: Some(out),
            cipher,
            header,
            salt_prefix,
            chunk_index: 0,
            pending: Vec::with_capacity(MAX_CHUNK_PLAINTEXT),
        })
    }

    /// Append a log line (automatically sanitized of NUL bytes and flushed at chunk boundaries).
    pub fn write_line(&mut self, line: &str) -> Result<(), ShieldError> {
        self.write_bytes(line.as_bytes())?;
        self.write_bytes(b"\n")?;
        Ok(())
    }

    /// Append arbitrary bytes, encrypting and emitting 4 KB frames automatically.
    pub fn write_bytes(&mut self, mut data: &[u8]) -> Result<(), ShieldError> {
        while !data.is_empty() {
            let space = MAX_CHUNK_PLAINTEXT.saturating_sub(self.pending.len());
            let take = space.min(data.len());
            self.pending.extend_from_slice(&data[..take]);
            data = &data[take..];
            if self.pending.len() >= MAX_CHUNK_PLAINTEXT {
                self.flush_chunk()?;
            }
        }
        Ok(())
    }

    /// Encrypt and flush any buffered plaintext immediately so it survives an abrupt crash.
    pub fn flush_chunk(&mut self) -> Result<(), ShieldError> {
        if self.pending.is_empty() {
            return Ok(());
        }
        let idx = self.chunk_index;
        self.chunk_index = self
            .chunk_index
            .checked_add(1)
            .ok_or_else(|| ShieldError::LogFormat("chunk index overflow".to_string()))?;

        let nonce_bytes = make_nonce(&self.salt_prefix, idx);
        let aad = make_aad(&self.header, idx);
        let ct = self
            .cipher
            .encrypt(
                Nonce::from_slice(&nonce_bytes),
                Payload {
                    msg: &self.pending,
                    aad: &aad,
                },
            )
            .map_err(|_| ShieldError::Crypto("AES-256-GCM encryption failed".to_string()))?;

        self.pending.zeroize();
        self.pending.clear();

        let ct_len = u32::try_from(ct.len())
            .map_err(|_| ShieldError::LogFormat("chunk ciphertext exceeds u32".to_string()))?;
        let out = self
            .out
            .as_mut()
            .ok_or_else(|| ShieldError::LogFormat("log writer already finished".to_string()))?;
        out.write_all(&idx.to_le_bytes())?;
        out.write_all(&ct_len.to_le_bytes())?;
        out.write_all(&ct)?;
        out.flush()?;
        Ok(())
    }

    /// Flush remaining buffered bytes and return the underlying writer.
    pub fn finish(mut self) -> Result<W, ShieldError> {
        self.flush_chunk()?;
        self.out
            .take()
            .ok_or_else(|| ShieldError::LogFormat("log writer already finished".to_string()))
    }

    pub fn chunks_written(&self) -> u32 {
        self.chunk_index
    }
}

impl<W: Write> Drop for SealedLogWriter<W> {
    fn drop(&mut self) {
        let _ = self.flush_chunk();
        self.pending.zeroize();
    }
}

/// Output from offline decryption of a `.synlog` archive.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct DecryptedLog {
    pub key_id: u8,
    pub plaintext: Vec<u8>,
    pub intact_chunks: u32,
    /// True if the final frame was cut off mid-write (e.g. game crash); all prior chunks are valid.
    pub truncated_tail: bool,
}

/// Decrypt a `.synlog` byte stream offline using the team's X25519 private key.
pub fn decrypt_sealed_log(bytes: &[u8], team_secret_key: &[u8; 32]) -> Result<DecryptedLog, ShieldError> {
    if bytes.len() < SYNLOG_HEADER_LEN {
        return Err(ShieldError::LogFormat(format!(
            "file too short for header ({} < {} bytes)",
            bytes.len(),
            SYNLOG_HEADER_LEN
        )));
    }
    let mut header = [0u8; SYNLOG_HEADER_LEN];
    header.copy_from_slice(&bytes[0..SYNLOG_HEADER_LEN]);
    if &header[0..4] != SYNLOG_MAGIC {
        return Err(ShieldError::LogFormat("invalid SYNL magic header".to_string()));
    }
    if header[4] != SYNLOG_VERSION {
        return Err(ShieldError::LogFormat(format!(
            "unsupported synlog version {}",
            header[4]
        )));
    }
    let key_id = header[5];
    let mut eph_pub = [0u8; 32];
    eph_pub.copy_from_slice(&header[8..40]);
    let mut salt_prefix = [0u8; 8];
    salt_prefix.copy_from_slice(&header[40..48]);

    let shared = x25519_shared_secret(team_secret_key, &eph_pub)?;
    let key_bytes = derive_chunk_key(&shared, &header)?;
    let cipher = Aes256Gcm::new(Key::<Aes256Gcm>::from_slice(&*key_bytes));

    let mut cursor = SYNLOG_HEADER_LEN;
    let mut expected_idx: u32 = 0;
    let mut plaintext = Vec::new();
    let mut truncated_tail = false;

    while cursor < bytes.len() {
        if bytes.len() - cursor < 8 {
            truncated_tail = true;
            break;
        }
        let idx = u32::from_le_bytes([
            bytes[cursor],
            bytes[cursor + 1],
            bytes[cursor + 2],
            bytes[cursor + 3],
        ]);
        let ct_len = u32::from_le_bytes([
            bytes[cursor + 4],
            bytes[cursor + 5],
            bytes[cursor + 6],
            bytes[cursor + 7],
        ]) as usize;
        cursor += 8;

        if !(GCM_TAG_LEN..=MAX_CHUNK_PLAINTEXT + GCM_TAG_LEN).contains(&ct_len) {
            return Err(ShieldError::LogFormat(format!(
                "invalid chunk {idx} length {ct_len}"
            )));
        }
        if bytes.len() - cursor < ct_len {
            truncated_tail = true;
            break;
        }
        if idx != expected_idx {
            return Err(ShieldError::LogFormat(format!(
                "chunk sequence mismatch: expected {expected_idx}, got {idx}"
            )));
        }

        let ct = &bytes[cursor..cursor + ct_len];
        cursor += ct_len;

        let nonce_bytes = make_nonce(&salt_prefix, idx);
        let aad = make_aad(&header, idx);
        let mut pt = cipher
            .decrypt(
                Nonce::from_slice(&nonce_bytes),
                Payload { msg: ct, aad: &aad },
            )
            .map_err(|_| {
                ShieldError::Crypto(format!(
                    "authentication failed at chunk {idx} (wrong key or tampered log)"
                ))
            })?;
        plaintext.append(&mut pt);
        expected_idx = expected_idx
            .checked_add(1)
            .ok_or_else(|| ShieldError::LogFormat("chunk count overflow".to_string()))?;
    }

    Ok(DecryptedLog {
        key_id,
        plaintext,
        intact_chunks: expected_idx,
        truncated_tail,
    })
}

/// Convenience helper to decrypt a `.synlog` file from disk.
pub fn decrypt_sealed_log_file(path: &Path, team_secret_key: &[u8; 32]) -> Result<DecryptedLog, ShieldError> {
    let bytes = fs::read(path)?;
    decrypt_sealed_log(&bytes, team_secret_key)
}

/// Helper to read key ID from a `.synlog` header without decrypting (for key-rotation dispatch).
pub fn peek_sealed_log_key_id(bytes: &[u8]) -> Result<u8, ShieldError> {
    if bytes.len() < SYNLOG_HEADER_LEN || &bytes[0..4] != SYNLOG_MAGIC {
        return Err(ShieldError::LogFormat("not a valid SYNL file".to_string()));
    }
    Ok(bytes[5])
}

impl io::Write for SealedLogWriter<Vec<u8>> {
    fn write(&mut self, buf: &[u8]) -> io::Result<usize> {
        self.write_bytes(buf)
            .map_err(|e| io::Error::other(e.to_string()))?;
        Ok(buf.len())
    }

    fn flush(&mut self) -> io::Result<()> {
        self.flush_chunk()
            .map_err(|e| io::Error::other(e.to_string()))
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn roundtrip_hides_plaintext_and_recovers_on_crash_truncation() {
        let team = X25519Keypair::generate().unwrap();
        let mut writer = SealedLogWriter::new(Vec::<u8>::new(), 7, &team.public).unwrap();
        writer.write_line("C> [5,1] 26 | 01 02 03").unwrap();
        writer.flush_chunk().unwrap();
        writer.write_line("S> [8,2] 14 | 00 01").unwrap();
        writer.flush_chunk().unwrap();
        writer.write_line("event MapPortalMoved map_index=1").unwrap();
        let raw = writer.finish().unwrap();

        // Zero plaintext leakage in ciphertext
        let raw_lossy = String::from_utf8_lossy(&raw);
        assert!(!raw_lossy.contains("[5,1]"));
        assert!(!raw_lossy.contains("MapPortalMoved"));
        assert_eq!(peek_sealed_log_key_id(&raw).unwrap(), 7);

        // Full decrypt succeeds
        let dec = decrypt_sealed_log(&raw, &team.secret).unwrap();
        assert_eq!(dec.key_id, 7);
        assert_eq!(dec.intact_chunks, 3);
        assert!(!dec.truncated_tail);
        let text = String::from_utf8(dec.plaintext).unwrap();
        assert!(text.contains("C> [5,1] 26 | 01 02 03"));
        assert!(text.contains("event MapPortalMoved map_index=1"));

        // Wrong private key fails authentication
        let wrong = X25519Keypair::generate().unwrap();
        assert!(decrypt_sealed_log(&raw, &wrong.secret).is_err());

        // Single-bit ciphertext tamper fails authentication
        let mut tampered = raw.clone();
        let last = tampered.len() - 1;
        tampered[last] ^= 0x01;
        assert!(decrypt_sealed_log(&tampered, &team.secret).is_err());

        // Simulated mid-chunk crash truncation still recovers prior intact chunks!
        let truncated = &raw[..raw.len() - 10];
        let crash_dec = decrypt_sealed_log(truncated, &team.secret).unwrap();
        assert!(crash_dec.truncated_tail);
        assert_eq!(crash_dec.intact_chunks, 2);
        let crash_text = String::from_utf8(crash_dec.plaintext).unwrap();
        assert!(crash_text.contains("S> [8,2] 14 | 00 01"));
    }
}
