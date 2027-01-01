//! Phase S3 — Ed25519 Client Integrity Manifest, NTFS Reparse Rejection & Server Attestation.
//!
//! Defends against:
//! - Modified `.exe`, `.pck`, `SynaptixCore.dll`, or `data/*.json` file swapping.
//! - TOCTOU symlink / NTFS junction / reparse-point swap attacks.
//! - Local bypass of startup checks (via server-driven random-nonce challenge-response attestation
//!   bound to manifest hash, runtime `.text` code-section hash, `ShieldFlags`, and monotonic
//!   watchdog liveness counter).

use std::collections::BTreeMap;
use std::fs::{self, File};
use std::io::Read;
use std::path::{Component, Path, PathBuf};

use ed25519_dalek::{Signature, Signer, SigningKey, Verifier, VerifyingKey};
use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};

use crate::{decode_hex_32, ShieldError, ShieldFlags};

pub const MANIFEST_SCHEMA: &str = "synaptix.client_manifest";
pub const MANIFEST_VERSION: u32 = 1;
const MANIFEST_DOMAIN_SEP: &[u8] = b"SYNAPTIX-CLIENT-MANIFEST-V1\n";
const ATTESTATION_DOMAIN_SEP: &[u8] = b"SYNAPTIX-ATTEST-V1\n";

/// Multi-key Ed25519 verifying keyring supporting zero-downtime key rotation (`kid` -> `VerifyingKey`).
#[derive(Debug, Clone, Default)]
pub struct TrustedKeyRing {
    keys: BTreeMap<String, VerifyingKey>,
}

impl TrustedKeyRing {
    pub fn new() -> Self {
        Self::default()
    }

    pub fn insert_hex(&mut self, kid: impl Into<String>, pubkey_hex: &str) -> Result<(), ShieldError> {
        let raw = decode_hex_32(pubkey_hex)?;
        let vk = VerifyingKey::from_bytes(&raw)
            .map_err(|e| ShieldError::InvalidKey(format!("invalid Ed25519 pubkey: {e}")))?;
        self.keys.insert(kid.into(), vk);
        Ok(())
    }

    pub fn insert(&mut self, kid: impl Into<String>, vk: VerifyingKey) {
        self.keys.insert(kid.into(), vk);
    }

    pub fn get(&self, kid: &str) -> Option<&VerifyingKey> {
        self.keys.get(kid)
    }

    pub fn is_empty(&self) -> bool {
        self.keys.is_empty()
    }
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct ManifestFileEntry {
    /// Forward-slash relative path inside the client install root (e.g. `SynaptixCore.dll`).
    pub rel_path: String,
    pub size: u64,
    pub sha256: String,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct ClientManifest {
    pub schema: String,
    pub version: u32,
    pub kid: String,
    pub build_id: String,
    pub created_unix: u64,
    pub files: Vec<ManifestFileEntry>,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct ManifestVerifyReport {
    pub build_id: String,
    pub kid: String,
    pub manifest_sha256: [u8; 32],
    pub verified_files: usize,
}

/// Returns `true` if `path` is a symlink or (on Windows) an NTFS reparse point (junction/mount).
pub fn is_reparse_or_symlink(path: &Path) -> Result<bool, ShieldError> {
    let meta = match fs::symlink_metadata(path) {
        Ok(m) => m,
        Err(e) if e.kind() == std::io::ErrorKind::NotFound => return Ok(false),
        Err(e) => return Err(ShieldError::Io(e)),
    };
    if meta.file_type().is_symlink() {
        return Ok(true);
    }
    #[cfg(windows)]
    {
        use std::os::windows::fs::MetadataExt;
        const FILE_ATTRIBUTE_REPARSE_POINT: u32 = 0x0400;
        if (meta.file_attributes() & FILE_ATTRIBUTE_REPARSE_POINT) != 0 {
            return Ok(true);
        }
    }
    Ok(false)
}

/// Validate that a manifest relative path cannot escape the client root directory.
pub fn validate_safe_rel_path(rel_path: &str) -> Result<PathBuf, ShieldError> {
    if rel_path.is_empty() || rel_path.contains('\\') || rel_path.starts_with('/') {
        return Err(ShieldError::IntegrityFailed {
            path: rel_path.to_string(),
            reason: "manifest relative path must use clean forward slashes without leading slash"
                .to_string(),
        });
    }
    let p = Path::new(rel_path);
    let mut clean = PathBuf::new();
    for comp in p.components() {
        match comp {
            Component::Normal(seg) => clean.push(seg),
            _ => {
                return Err(ShieldError::IntegrityFailed {
                    path: rel_path.to_string(),
                    reason: "path traversal or root component forbidden".to_string(),
                });
            }
        }
    }
    if clean.as_os_str().is_empty() {
        return Err(ShieldError::IntegrityFailed {
            path: rel_path.to_string(),
            reason: "empty normalized path".to_string(),
        });
    }
    Ok(clean)
}

/// Compute streaming SHA-256 and exact byte length of a regular file (rejecting symlinks/reparse points).
pub fn hash_regular_file(path: &Path) -> Result<(u64, [u8; 32]), ShieldError> {
    if is_reparse_or_symlink(path)? {
        return Err(ShieldError::ReparsePointRejected(
            path.display().to_string(),
        ));
    }
    let mut file = File::open(path)?;
    let mut hasher = Sha256::new();
    let mut buf = [0u8; 64 * 1024];
    let mut total: u64 = 0;
    loop {
        let n = file.read(&mut buf)?;
        if n == 0 {
            break;
        }
        hasher.update(&buf[..n]);
        total += n as u64;
    }
    let digest = hasher.finalize();
    let mut out = [0u8; 32];
    out.copy_from_slice(&digest);
    Ok((total, out))
}

/// Build an unsigned `ClientManifest` for a sorted list of relative paths inside `client_root`.
pub fn build_manifest(
    client_root: &Path,
    rel_paths: &[String],
    kid: impl Into<String>,
    build_id: impl Into<String>,
    created_unix: u64,
) -> Result<ClientManifest, ShieldError> {
    let mut sorted: Vec<String> = rel_paths
        .iter()
        .map(|s| s.replace('\\', "/"))
        .collect();
    sorted.sort();
    sorted.dedup();

    let mut files = Vec::with_capacity(sorted.len());
    for rel in sorted {
        let clean = validate_safe_rel_path(&rel)?;
        let full = client_root.join(&clean);
        let (size, digest) = hash_regular_file(&full)?;
        files.push(ManifestFileEntry {
            rel_path: rel,
            size,
            sha256: hex::encode(digest),
        });
    }

    Ok(ClientManifest {
        schema: MANIFEST_SCHEMA.to_string(),
        version: MANIFEST_VERSION,
        kid: kid.into(),
        build_id: build_id.into(),
        created_unix,
        files,
    })
}

/// Produce canonical bytes + Ed25519 signature hex for a `ClientManifest`.
pub fn sign_manifest(
    manifest: &ClientManifest,
    signing_key: &SigningKey,
) -> Result<(Vec<u8>, String), ShieldError> {
    let canonical = serde_json::to_vec_pretty(manifest)?;
    let mut msg = Vec::with_capacity(MANIFEST_DOMAIN_SEP.len() + canonical.len());
    msg.extend_from_slice(MANIFEST_DOMAIN_SEP);
    msg.extend_from_slice(&canonical);
    let sig = signing_key.sign(&msg);
    Ok((canonical, hex::encode(sig.to_bytes())))
}

/// Verify Ed25519 signature of raw manifest bytes and then verify every listed file on disk.
pub fn verify_manifest_and_files(
    client_root: &Path,
    manifest_bytes: &[u8],
    sig_hex: &str,
    keyring: &TrustedKeyRing,
) -> Result<ManifestVerifyReport, ShieldError> {
    let manifest: ClientManifest = serde_json::from_slice(manifest_bytes)?;
    if manifest.schema != MANIFEST_SCHEMA || manifest.version != MANIFEST_VERSION {
        return Err(ShieldError::IntegrityFailed {
            path: "client_manifest.json".to_string(),
            reason: format!(
                "unsupported schema/version: {}/{}",
                manifest.schema, manifest.version
            ),
        });
    }

    let vk = keyring
        .get(&manifest.kid)
        .ok_or_else(|| ShieldError::UntrustedKeyId(manifest.kid.clone()))?;

    let sig_bytes = hex::decode(sig_hex.trim())?;
    let sig_arr: [u8; 64] = sig_bytes.try_into().map_err(|_| {
        ShieldError::SignatureInvalid("Ed25519 signature must be exactly 64 bytes".to_string())
    })?;
    let sig = Signature::from_bytes(&sig_arr);

    let mut msg = Vec::with_capacity(MANIFEST_DOMAIN_SEP.len() + manifest_bytes.len());
    msg.extend_from_slice(MANIFEST_DOMAIN_SEP);
    msg.extend_from_slice(manifest_bytes);
    vk.verify(&msg, &sig)
        .map_err(|_| ShieldError::SignatureInvalid("manifest signature invalid".to_string()))?;

    if is_reparse_or_symlink(client_root)? {
        return Err(ShieldError::ReparsePointRejected(
            client_root.display().to_string(),
        ));
    }

    for entry in &manifest.files {
        let clean = validate_safe_rel_path(&entry.rel_path)?;
        let full = client_root.join(&clean);
        // Reject any reparse-point parent directory inside client_root.
        let mut walk = client_root.to_path_buf();
        for comp in clean.components() {
            walk.push(comp);
            if is_reparse_or_symlink(&walk)? {
                return Err(ShieldError::ReparsePointRejected(walk.display().to_string()));
            }
        }
        let (size, digest) = hash_regular_file(&full).map_err(|e| match e {
            ShieldError::ReparsePointRejected(_) => e,
            other => ShieldError::IntegrityFailed {
                path: entry.rel_path.clone(),
                reason: other.to_string(),
            },
        })?;
        let got_hex = hex::encode(digest);
        if size != entry.size || got_hex != entry.sha256.to_ascii_lowercase() {
            return Err(ShieldError::IntegrityFailed {
                path: entry.rel_path.clone(),
                reason: format!(
                    "hash/size mismatch (expected {}B {}, got {}B {})",
                    entry.size, entry.sha256, size, got_hex
                ),
            });
        }
    }

    let manifest_digest = Sha256::digest(manifest_bytes);
    let mut manifest_sha256 = [0u8; 32];
    manifest_sha256.copy_from_slice(&manifest_digest);

    Ok(ManifestVerifyReport {
        build_id: manifest.build_id,
        kid: manifest.kid,
        manifest_sha256,
        verified_files: manifest.files.len(),
    })
}

/// Server-to-client challenge payload (matches `SERVER_CONTRACT_CLIENT_ATTESTATION.md`).
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct AttestationChallenge {
    pub nonce: [u8; 32],
    pub server_epoch_sec: u64,
}

/// Client-to-server attestation proof binding nonce, manifest, runtime `.text` hash,
/// `ShieldFlags`, watchdog liveness counter, and salted HWID digest.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct AttestationResponse {
    pub protocol_version: u8,
    pub flags: u32,
    pub liveness_counter: u64,
    pub manifest_sha256: [u8; 32],
    pub code_section_sha256: [u8; 32],
    pub hwid_digest: [u8; 32],
    pub proof_sha256: [u8; 32],
}

impl AttestationResponse {
    pub const PROTOCOL_VERSION: u8 = 1;

    pub fn build(
        challenge: &AttestationChallenge,
        flags: ShieldFlags,
        liveness_counter: u64,
        manifest_sha256: [u8; 32],
        code_section_sha256: [u8; 32],
        hwid_digest: [u8; 32],
    ) -> Self {
        let proof_sha256 = compute_attestation_proof(
            challenge,
            flags.bits(),
            liveness_counter,
            &manifest_sha256,
            &code_section_sha256,
            &hwid_digest,
        );
        Self {
            protocol_version: Self::PROTOCOL_VERSION,
            flags: flags.bits(),
            liveness_counter,
            manifest_sha256,
            code_section_sha256,
            hwid_digest,
            proof_sha256,
        }
    }

    pub fn verify_proof(&self, challenge: &AttestationChallenge) -> bool {
        if self.protocol_version != Self::PROTOCOL_VERSION {
            return false;
        }
        let expected = compute_attestation_proof(
            challenge,
            self.flags,
            self.liveness_counter,
            &self.manifest_sha256,
            &self.code_section_sha256,
            &self.hwid_digest,
        );
        // Constant-time byte equality
        let mut diff: u8 = 0;
        for (a, b) in expected.iter().zip(self.proof_sha256.iter()) {
            diff |= a ^ b;
        }
        diff == 0
    }
}

pub fn compute_attestation_proof(
    challenge: &AttestationChallenge,
    flags: u32,
    liveness_counter: u64,
    manifest_sha256: &[u8; 32],
    code_section_sha256: &[u8; 32],
    hwid_digest: &[u8; 32],
) -> [u8; 32] {
    let mut h = Sha256::new();
    h.update(ATTESTATION_DOMAIN_SEP);
    h.update(challenge.nonce);
    h.update(challenge.server_epoch_sec.to_le_bytes());
    h.update(flags.to_le_bytes());
    h.update(liveness_counter.to_le_bytes());
    h.update(manifest_sha256);
    h.update(code_section_sha256);
    h.update(hwid_digest);
    let digest = h.finalize();
    let mut out = [0u8; 32];
    out.copy_from_slice(&digest);
    out
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::fill_random;

    #[test]
    fn manifest_sign_verify_and_tamper_rejection() {
        let mut seed = [0u8; 32];
        fill_random(&mut seed).unwrap();
        let sk = SigningKey::from_bytes(&seed);
        let vk = sk.verifying_key();

        let dir = std::env::temp_dir().join(format!("synaptix_shield_int_{}", std::process::id()));
        let _ = fs::remove_dir_all(&dir);
        fs::create_dir_all(dir.join("data")).unwrap();
        fs::write(dir.join("SynaptixCore.dll"), b"fake-dll-bytes").unwrap();
        fs::write(dir.join("data/skill_force.json"), b"{\"skills\":[]}").unwrap();

        let manifest = build_manifest(
            &dir,
            &["SynaptixCore.dll".to_string(), "data/skill_force.json".to_string()],
            "k1",
            "2027.01.01-test",
            1_798_761_600,
        )
        .unwrap();
        let (raw, sig_hex) = sign_manifest(&manifest, &sk).unwrap();

        let mut ring = TrustedKeyRing::new();
        ring.insert("k1", vk);

        let report = verify_manifest_and_files(&dir, &raw, &sig_hex, &ring).unwrap();
        assert_eq!(report.verified_files, 2);

        // Flip 1 byte in a protected file -> must fail closed!
        fs::write(dir.join("SynaptixCore.dll"), b"fake-dll-byteX").unwrap();
        assert!(verify_manifest_and_files(&dir, &raw, &sig_hex, &ring).is_err());

        let _ = fs::remove_dir_all(&dir);
    }

    #[test]
    fn attestation_challenge_response_roundtrip() {
        let ch = AttestationChallenge {
            nonce: [0xAB; 32],
            server_epoch_sec: 1_800_000_000,
        };
        let mut flags = ShieldFlags::empty();
        flags.set(ShieldFlags::VM_ENVIRONMENT_OBSERVED);
        let resp = AttestationResponse::build(&ch, flags, 42, [1u8; 32], [2u8; 32], [3u8; 32]);
        assert!(resp.verify_proof(&ch));

        let mut forged = resp.clone();
        forged.flags = 0;
        assert!(!forged.verify_proof(&ch));
    }
}
