//! Ed25519 verification for `client_manifest.json` + `client_manifest.sig` (`NextGenX64` preflight).
//! Matches `SynaptixClient/security/crates/synaptix-shield/src/integrity.rs` byte-for-byte.
//! Uses a dedicated signing key separate from `SynaptixLicense` and `remote_pubkey.hex`.
use std::collections::BTreeMap;
use std::io::Read;
use std::path::{Component, Path, PathBuf};

use ed25519_dalek::{Signature, Verifier, VerifyingKey};
use serde::{Deserialize, Serialize};

use super::safe_fs;
use crate::patcher::hex;

pub const MANIFEST_SCHEMA: &str = "synaptix.client_manifest";
pub const MANIFEST_VERSION: u32 = 1;
pub const MANIFEST_FILE: &str = "client_manifest.json";
pub const SIG_FILE: &str = "client_manifest.sig";
const MANIFEST_DOMAIN_SEP: &[u8] = b"SYNAPTIX-CLIENT-MANIFEST-V1\n";
const MAX_MANIFEST_BYTES: u64 = 4 * 1024 * 1024;
const MAX_SIG_BYTES: u64 = 256;

#[derive(Debug, Clone, Default)]
pub struct TrustedKeyRing {
    keys: BTreeMap<String, VerifyingKey>,
}

impl TrustedKeyRing {
    pub fn new() -> Self {
        Self::default()
    }

    pub fn insert_hex(&mut self, kid: impl Into<String>, pubkey_hex: &str) -> Result<(), &'static str> {
        let raw = hex::decode::<32>(pubkey_hex.trim()).ok_or("launch.manifestKeyInvalid")?;
        let vk = VerifyingKey::from_bytes(&raw).map_err(|_| "launch.manifestKeyInvalid")?;
        self.keys.insert(kid.into(), vk);
        Ok(())
    }

    pub fn is_empty(&self) -> bool {
        self.keys.is_empty()
    }
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct ManifestFileEntry {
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

fn validate_safe_rel_path(rel_path: &str) -> Result<PathBuf, &'static str> {
    if rel_path.is_empty() || rel_path.contains('\\') || rel_path.starts_with('/') {
        return Err("launch.manifestInvalid");
    }
    let mut clean = PathBuf::new();
    for comp in Path::new(rel_path).components() {
        match comp {
            Component::Normal(seg) => clean.push(seg),
            _ => return Err("launch.manifestInvalid"),
        }
    }
    (!clean.as_os_str().is_empty()).then_some(clean).ok_or("launch.manifestInvalid")
}

/// Verifies `manifest_bytes` against `sig_hex` + `keyring`, then verifies every file on disk.
pub fn verify_manifest_and_files(
    client_root: &Path,
    manifest_bytes: &[u8],
    sig_hex: &str,
    keyring: &TrustedKeyRing,
) -> Result<usize, &'static str> {
    let manifest: ClientManifest = serde_json::from_slice(manifest_bytes).map_err(|_| "launch.manifestInvalid")?;
    if manifest.schema != MANIFEST_SCHEMA || manifest.version != MANIFEST_VERSION {
        return Err("launch.manifestInvalid");
    }
    let vk = keyring.keys.get(&manifest.kid).ok_or("launch.manifestInvalid")?;
    let sig_arr = hex::decode::<64>(sig_hex.trim()).ok_or("launch.manifestInvalid")?;
    let sig = Signature::from_bytes(&sig_arr);

    let mut msg = Vec::with_capacity(MANIFEST_DOMAIN_SEP.len() + manifest_bytes.len());
    msg.extend_from_slice(MANIFEST_DOMAIN_SEP);
    msg.extend_from_slice(manifest_bytes);
    vk.verify(&msg, &sig).map_err(|_| "launch.manifestInvalid")?;

    safe_fs::reject_reparse_point(client_root).map_err(|_| "launch.manifestInvalid")?;
    for entry in &manifest.files {
        let clean = validate_safe_rel_path(&entry.rel_path)?;
        let full = client_root.join(&clean);
        safe_fs::check_ancestors_no_reparse(client_root, &full).map_err(|_| "launch.manifestInvalid")?;
        let mut f = safe_fs::open_read_no_reparse(&full).map_err(|_| "launch.manifestInvalid")?;
        let size = f.metadata().map_err(|_| "launch.manifestInvalid")?.len();
        let digest = safe_fs::sha256_handle(&mut f).map_err(|_| "launch.manifestInvalid")?;
        if size != entry.size || !digest.eq_ignore_ascii_case(&entry.sha256) {
            return Err("launch.manifestInvalid");
        }
    }
    Ok(manifest.files.len())
}

fn read_bounded(path: &Path, limit: u64) -> Result<Vec<u8>, &'static str> {
    let f = safe_fs::open_read_no_reparse(path).map_err(|_| "launch.manifestInvalid")?;
    let mut out = Vec::new();
    f.take(limit + 1).read_to_end(&mut out).map_err(|_| "launch.manifestInvalid")?;
    if out.len() as u64 > limit {
        return Err("launch.manifestInvalid");
    }
    Ok(out)
}

/// Reads and verifies `client_manifest.json` + `client_manifest.sig` inside `client_root`.
pub fn verify_client_dir(client_root: &Path, keyring: &TrustedKeyRing) -> Result<usize, &'static str> {
    safe_fs::reject_reparse_point(client_root).map_err(|_| "launch.manifestInvalid")?;
    let json = read_bounded(&client_root.join(MANIFEST_FILE), MAX_MANIFEST_BYTES)?;
    let sig_raw = read_bounded(&client_root.join(SIG_FILE), MAX_SIG_BYTES)?;
    let sig = std::str::from_utf8(&sig_raw).map_err(|_| "launch.manifestInvalid")?;
    verify_manifest_and_files(client_root, &json, sig, keyring)
}

/// Parses lines of `<kid>:<64-hex>` (or `<64-hex>` -> kid `"default"`), skipping `#` comments.
pub fn parse_keyring(text: &str) -> TrustedKeyRing {
    let mut ring = TrustedKeyRing::new();
    for line in text.lines().map(str::trim) {
        if line.is_empty() || line.starts_with('#') {
            continue;
        }
        let (kid, hex_key) = line.split_once(':').unwrap_or(("default", line));
        let _ = ring.insert_hex(kid.trim(), hex_key.trim());
    }
    ring
}

#[cfg(test)]
mod tests {
    use super::*;
    use ed25519_dalek::{Signer, SigningKey};
    use sha2::{Digest, Sha256};

    fn hex_of(b: &[u8]) -> String {
        b.iter().map(|x| format!("{x:02x}")).collect()
    }

    #[test]
    fn verifies_signed_manifest_and_rejects_tampering_and_wrong_kid() {
        let dir = tempfile::tempdir().unwrap();
        let payload = b"synaptix-client-bin";
        std::fs::write(dir.path().join("SynaptixClient.exe"), payload).unwrap();
        let sha = hex_of(&Sha256::digest(payload));

        let sk = SigningKey::from_bytes(&[9u8; 32]);
        let pk_hex = hex_of(&sk.verifying_key().to_bytes());
        let manifest = ClientManifest {
            schema: MANIFEST_SCHEMA.to_owned(),
            version: MANIFEST_VERSION,
            kid: "build-2027".to_owned(),
            build_id: "b1".to_owned(),
            created_unix: 1_800_000_000,
            files: vec![ManifestFileEntry {
                rel_path: "SynaptixClient.exe".to_owned(),
                size: payload.len() as u64,
                sha256: sha,
            }],
        };
        let bytes = serde_json::to_vec_pretty(&manifest).unwrap();
        let mut msg = MANIFEST_DOMAIN_SEP.to_vec();
        msg.extend_from_slice(&bytes);
        let sig_hex = hex_of(&sk.sign(&msg).to_bytes());
        std::fs::write(dir.path().join(MANIFEST_FILE), &bytes).unwrap();
        std::fs::write(dir.path().join(SIG_FILE), &sig_hex).unwrap();

        let ring = parse_keyring(&format!("# comment\nbuild-2027:{pk_hex}\n"));
        assert_eq!(verify_client_dir(dir.path(), &ring), Ok(1));

        // Wrong kid rejected
        let wrong_ring = parse_keyring(&format!("other:{pk_hex}\n"));
        assert_eq!(verify_client_dir(dir.path(), &wrong_ring), Err("launch.manifestInvalid"));

        // Tampered file rejected
        std::fs::write(dir.path().join("SynaptixClient.exe"), b"tampered").unwrap();
        assert_eq!(verify_client_dir(dir.path(), &ring), Err("launch.manifestInvalid"));
    }
}
