use serde::de::DeserializeOwned;
use serde::Serialize;
use sha2::{Digest, Sha256};
use std::io::Read;
use thiserror::Error;

pub const SYXD_MAGIC: [u8; 4] = *b"SYXD";
pub const SYXD_FORMAT_VERSION: u16 = 1;
/// Fixed header size: 4 magic + 2 version + 1 target + 8 uncompressed_len + 8 compressed_len.
pub const SYXD_HEADER_LEN: usize = 23;
/// Deterministic single-threaded zstd compression level.
pub const ZSTD_LEVEL: i32 = 3;
/// Upper bound on compressed artifact size (64 MiB).
pub const MAX_COMPRESSED_BYTES: usize = 64 * 1024 * 1024;
/// Upper bound on decompressed payload size (256 MiB) to stop zstd bombs.
pub const MAX_DECOMPRESSED_BYTES: usize = 256 * 1024 * 1024;

#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
#[repr(u8)]
pub enum CompileTarget {
    Client = 1,
    Server = 2,
    Web = 3,
}

impl CompileTarget {
    pub fn as_byte(self) -> u8 {
        self as u8
    }

    pub fn from_byte(b: u8) -> Option<Self> {
        match b {
            1 => Some(Self::Client),
            2 => Some(Self::Server),
            3 => Some(Self::Web),
            _ => None,
        }
    }

    pub fn dir_name(self) -> &'static str {
        match self {
            Self::Client => "client",
            Self::Server => "server",
            Self::Web => "web",
        }
    }
}

#[derive(Debug, Error)]
pub enum CodecError {
    #[error("buffer too short: expected at least {expected} bytes, got {actual}")]
    TruncatedHeader { expected: usize, actual: usize },
    #[error("invalid SYXD magic bytes")]
    InvalidMagic,
    #[error("unsupported SYXD format version {0}")]
    UnsupportedVersion(u16),
    #[error("invalid target tag {0}")]
    InvalidTarget(u8),
    #[error("target mismatch: expected {expected:?}, found {found:?}")]
    TargetMismatch {
        expected: CompileTarget,
        found: CompileTarget,
    },
    #[error("compressed size {actual} exceeds limit {limit}")]
    CompressedTooLarge { actual: u64, limit: usize },
    #[error("decompressed size {actual} exceeds limit {limit}")]
    DecompressedTooLarge { actual: u64, limit: usize },
    #[error("payload length mismatch: header declares {declared} bytes, buffer has {actual}")]
    PayloadLengthMismatch { declared: usize, actual: usize },
    #[error("checksum mismatch: expected {expected}, computed {actual}")]
    ChecksumMismatch { expected: String, actual: String },
    #[error("decompressed byte length mismatch: expected {expected}, actual {actual}")]
    DecompressedLengthMismatch { expected: usize, actual: usize },
    #[error("MessagePack encode error: {0}")]
    Encode(String),
    #[error("MessagePack decode error: {0}")]
    Decode(String),
    #[error("zstd compression error: {0}")]
    Compress(String),
    #[error("zstd decompression error: {0}")]
    Decompress(String),
}

/// Computes lowercase hex SHA-256 of arbitrary bytes.
pub fn sha256_hex(bytes: &[u8]) -> String {
    let digest = Sha256::digest(bytes);
    let mut out = String::with_capacity(64);
    for b in digest {
        use std::fmt::Write as _;
        let _ = write!(&mut out, "{b:02x}");
    }
    out
}

/// Encodes a payload deterministically into `SYXD` header + `zstd(MessagePack)` bytes.
///
/// Returns `(artifact_bytes, uncompressed_len, sha256_hex)`.
pub fn encode_compiled_table<T: Serialize>(
    target: CompileTarget,
    payload: &T,
) -> Result<(Vec<u8>, usize, String), CodecError> {
    let raw = rmp_serde::to_vec_named(payload).map_err(|e| CodecError::Encode(e.to_string()))?;
    let uncompressed_len = raw.len();
    if uncompressed_len > MAX_DECOMPRESSED_BYTES {
        return Err(CodecError::DecompressedTooLarge {
            actual: uncompressed_len as u64,
            limit: MAX_DECOMPRESSED_BYTES,
        });
    }

    let compressed = compress_deterministic(&raw)?;
    if compressed.len() > MAX_COMPRESSED_BYTES {
        return Err(CodecError::CompressedTooLarge {
            actual: compressed.len() as u64,
            limit: MAX_COMPRESSED_BYTES,
        });
    }

    let mut out = Vec::with_capacity(SYXD_HEADER_LEN + compressed.len());
    out.extend_from_slice(&SYXD_MAGIC);
    out.extend_from_slice(&SYXD_FORMAT_VERSION.to_le_bytes());
    out.push(target.as_byte());
    out.extend_from_slice(&(uncompressed_len as u64).to_le_bytes());
    out.extend_from_slice(&(compressed.len() as u64).to_le_bytes());
    out.extend_from_slice(&compressed);

    let hash = sha256_hex(&out);
    Ok((out, uncompressed_len, hash))
}

fn compress_deterministic(raw: &[u8]) -> Result<Vec<u8>, CodecError> {
    let mut encoder = zstd::stream::Encoder::new(Vec::new(), ZSTD_LEVEL)
        .map_err(|e| CodecError::Compress(e.to_string()))?;
    // Single-threaded deterministic frame with checksum enabled.
    encoder
        .include_checksum(true)
        .map_err(|e| CodecError::Compress(e.to_string()))?;
    encoder
        .set_pledged_src_size(Some(raw.len() as u64))
        .map_err(|e| CodecError::Compress(e.to_string()))?;
    std::io::Write::write_all(&mut encoder, raw)
        .map_err(|e| CodecError::Compress(e.to_string()))?;
    encoder
        .finish()
        .map_err(|e| CodecError::Compress(e.to_string()))
}

/// Safely decodes and verifies a `SYXD` compiled table artifact.
///
/// Enforces magic, format version, target match, optional SHA-256 verification,
/// compressed and decompressed byte caps (zstd bomb protection), and exact length
/// checks with zero panics on arbitrary malformed input.
pub fn load_compiled_table<T: DeserializeOwned>(
    bytes: &[u8],
    expected_target: CompileTarget,
    expected_sha256: Option<&str>,
) -> Result<T, CodecError> {
    if bytes.len() < SYXD_HEADER_LEN {
        return Err(CodecError::TruncatedHeader {
            expected: SYXD_HEADER_LEN,
            actual: bytes.len(),
        });
    }

    if bytes[0..4] != SYXD_MAGIC {
        return Err(CodecError::InvalidMagic);
    }

    let version = u16::from_le_bytes([bytes[4], bytes[5]]);
    if version != SYXD_FORMAT_VERSION {
        return Err(CodecError::UnsupportedVersion(version));
    }

    let target = CompileTarget::from_byte(bytes[6]).ok_or(CodecError::InvalidTarget(bytes[6]))?;
    if target != expected_target {
        return Err(CodecError::TargetMismatch {
            expected: expected_target,
            found: target,
        });
    }

    let declared_uncompressed = u64::from_le_bytes([
        bytes[7], bytes[8], bytes[9], bytes[10], bytes[11], bytes[12], bytes[13], bytes[14],
    ]);
    let declared_compressed = u64::from_le_bytes([
        bytes[15], bytes[16], bytes[17], bytes[18], bytes[19], bytes[20], bytes[21], bytes[22],
    ]);

    if declared_uncompressed > MAX_DECOMPRESSED_BYTES as u64 {
        return Err(CodecError::DecompressedTooLarge {
            actual: declared_uncompressed,
            limit: MAX_DECOMPRESSED_BYTES,
        });
    }
    if declared_compressed > MAX_COMPRESSED_BYTES as u64 {
        return Err(CodecError::CompressedTooLarge {
            actual: declared_compressed,
            limit: MAX_COMPRESSED_BYTES,
        });
    }

    let compressed_slice = &bytes[SYXD_HEADER_LEN..];
    let declared_comp_usize =
        usize::try_from(declared_compressed).map_err(|_| CodecError::CompressedTooLarge {
            actual: declared_compressed,
            limit: MAX_COMPRESSED_BYTES,
        })?;
    if compressed_slice.len() != declared_comp_usize {
        return Err(CodecError::PayloadLengthMismatch {
            declared: declared_comp_usize,
            actual: compressed_slice.len(),
        });
    }

    if let Some(expected_hash) = expected_sha256 {
        let actual_hash = sha256_hex(bytes);
        if !actual_hash.eq_ignore_ascii_case(expected_hash) {
            return Err(CodecError::ChecksumMismatch {
                expected: expected_hash.to_string(),
                actual: actual_hash,
            });
        }
    }

    let declared_uncomp_usize =
        usize::try_from(declared_uncompressed).map_err(|_| CodecError::DecompressedTooLarge {
            actual: declared_uncompressed,
            limit: MAX_DECOMPRESSED_BYTES,
        })?;

    // Cap reading at `declared_uncompressed + 1` (bounded by MAX_DECOMPRESSED_BYTES)
    // so a lying header or zstd bomb cannot trigger unbounded memory growth.
    let hard_cap = (declared_uncomp_usize as u64).min(MAX_DECOMPRESSED_BYTES as u64);
    let decoder = zstd::stream::Decoder::new(compressed_slice)
        .map_err(|e| CodecError::Decompress(e.to_string()))?;
    let mut limited = decoder.take(hard_cap.saturating_add(1));
    let mut raw = Vec::new();
    limited
        .read_to_end(&mut raw)
        .map_err(|e| CodecError::Decompress(e.to_string()))?;

    if raw.len() as u64 > hard_cap {
        return Err(CodecError::DecompressedTooLarge {
            actual: raw.len() as u64,
            limit: declared_uncomp_usize,
        });
    }
    if raw.len() != declared_uncomp_usize {
        return Err(CodecError::DecompressedLengthMismatch {
            expected: declared_uncomp_usize,
            actual: raw.len(),
        });
    }

    rmp_serde::from_slice(&raw).map_err(|e| CodecError::Decode(e.to_string()))
}
