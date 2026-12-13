//! Signed remote configuration (decision D1): one JSON document from our own host with a
//! detached ed25519 signature. A copy that verified is cached; offline starts use the cache,
//! and with neither the launcher runs on built-in defaults. Networking is the caller's job.
use std::path::Path;

use serde::{Deserialize, Serialize};

use super::rollback;
use crate::patcher::signature;

#[derive(Debug, Clone, Default, PartialEq, Eq, Serialize, Deserialize)]
#[serde(default)]
pub struct NewsItem {
    pub tag: String,
    pub date: String,
    pub title: String,
    pub body: String,
    pub url: String,
}

#[derive(Debug, Clone, Default, PartialEq, Eq, Serialize, Deserialize)]
#[serde(default)]
pub struct GateEntry {
    pub name: String,
    pub ip: String,
    pub port: u16,
}

/// A newer launcher exe offered by the signed config (see `self_update`).
#[derive(Debug, Clone, Default, PartialEq, Eq, Serialize, Deserialize)]
#[serde(default)]
pub struct LauncherUpdate {
    pub version: String,
    pub url: String,
    pub size: u64,
    pub sha256: String,
}

/// Fields the launcher reads. Unknown fields are ignored so the server can add more.
#[derive(Debug, Clone, Default, PartialEq, Eq, Serialize, Deserialize)]
#[serde(default)]
pub struct RemoteConfig {
    pub theme: Option<String>,
    pub news: Vec<NewsItem>,
    pub gates: Vec<GateEntry>,
    pub login_ip: Option<String>,
    pub login_port: Option<u16>,
    pub patch_url: Option<String>,
    pub race_online_url: Option<String>,
    pub website_url: Option<String>,
    pub discord_url: Option<String>,
    pub support_url: Option<String>,
    pub register_url: Option<String>,
    pub forgot_url: Option<String>,
    pub launcher_version: Option<String>,
    pub launcher_update: Option<LauncherUpdate>,
    pub revision: u64,
    pub expires_at: u64,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Source {
    Fresh,
    Cache,
    Defaults,
}

/// Verifies, then parses. The signature covers the exact bytes received.
pub fn parse_signed(json: &[u8], sig_hex: &str, key_hex: &str) -> Result<RemoteConfig, String> {
    signature::verify_hex(json, sig_hex.trim(), key_hex).map_err(|e| e.to_string())?;
    let cfg: RemoteConfig = serde_json::from_slice(json).map_err(|e| format!("remote config is not valid: {e}"))?;
    rollback::check_expiry(cfg.expires_at, rollback::now_unix())?;
    Ok(cfg)
}

const JSON_FILE: &str = "remote.json";
const SIG_FILE: &str = "remote.sig";
const REV_FILE: &str = "remote.rev";

fn read_cache(dir: &Path, key_hex: &str) -> Option<RemoteConfig> {
    let json = std::fs::read(dir.join(JSON_FILE)).ok()?;
    let sig = std::fs::read_to_string(dir.join(SIG_FILE)).ok()?;
    let cfg = parse_signed(&json, &sig, key_hex).ok()?;
    rollback::check_revision(cfg.revision, rollback::load_floor(&dir.join(REV_FILE))).ok()?;
    Some(cfg)
}

fn write_cache(dir: &Path, json: &[u8], sig_hex: &str) {
    let result = std::fs::create_dir_all(dir)
        .and_then(|()| std::fs::write(dir.join(JSON_FILE), json))
        .and_then(|()| std::fs::write(dir.join(SIG_FILE), sig_hex));
    if let Err(e) = result {
        log::warn!("[Remote] could not write the cache: {e}");
    }
}

/// `fetched` is `(json, signature_hex)` if the download worked. A fetched copy that fails
/// verification is logged and discarded in favour of the cache; the cache is re-verified on
/// every read, so tampering with it on disk has the same effect.
pub fn resolve(fetched: Option<(Vec<u8>, String)>, cache_dir: &Path, key_hex: &str) -> (RemoteConfig, Source) {
    let floor_path = cache_dir.join(REV_FILE);
    if let Some((json, sig)) = fetched {
        match parse_signed(&json, &sig, key_hex).and_then(|cfg| {
            rollback::enforce(cfg.revision, cfg.expires_at, &floor_path, rollback::now_unix())?;
            Ok(cfg)
        }) {
            Ok(cfg) => {
                write_cache(cache_dir, &json, sig.trim());
                return (cfg, Source::Fresh);
            }
            Err(e) => log::warn!("[Remote] rejected downloaded config: {e}"),
        }
    }
    match read_cache(cache_dir, key_hex) {
        Some(cfg) => (cfg, Source::Cache),
        None => (RemoteConfig::default(), Source::Defaults),
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use ed25519_dalek::{Signer, SigningKey};

    fn hex(b: &[u8]) -> String {
        b.iter().map(|x| format!("{x:02x}")).collect()
    }

    fn signed(key: &SigningKey, json: &str) -> (Vec<u8>, String) {
        (json.as_bytes().to_vec(), hex(&key.sign(json.as_bytes()).to_bytes()))
    }

    const DOC: &str = r#"{"theme":"ether-of-heaven","news":[{"title":"Hi"}],"gates":[{"name":"Main","ip":"1.2.3.4","port":10001}],"future":1}"#;

    #[test]
    fn fresh_copy_is_used_and_cached_then_cache_serves_offline() {
        let key = SigningKey::from_bytes(&[3; 32]);
        let pubkey = hex(&key.verifying_key().to_bytes());
        let dir = tempfile::tempdir().unwrap();
        let (cfg, src) = resolve(Some(signed(&key, DOC)), dir.path(), &pubkey);
        assert_eq!((src, cfg.theme.as_deref(), cfg.gates.len()), (Source::Fresh, Some("ether-of-heaven"), 1));
        let (cached, src) = resolve(None, dir.path(), &pubkey);
        assert_eq!((src, cached), (Source::Cache, cfg));
    }

    #[test]
    fn tampered_download_is_rejected_and_the_cache_is_kept() {
        let key = SigningKey::from_bytes(&[3; 32]);
        let pubkey = hex(&key.verifying_key().to_bytes());
        let dir = tempfile::tempdir().unwrap();
        resolve(Some(signed(&key, DOC)), dir.path(), &pubkey);
        let (json, sig) = signed(&key, DOC);
        let evil = String::from_utf8(json).unwrap().replace("1.2.3.4", "6.6.6.6");
        let (cfg, src) = resolve(Some((evil.into_bytes(), sig)), dir.path(), &pubkey);
        assert_eq!((src, cfg.gates[0].ip.as_str()), (Source::Cache, "1.2.3.4"));
    }

    #[test]
    fn edited_cache_and_wrong_key_fall_back_to_defaults() {
        let key = SigningKey::from_bytes(&[3; 32]);
        let pubkey = hex(&key.verifying_key().to_bytes());
        let dir = tempfile::tempdir().unwrap();
        resolve(Some(signed(&key, DOC)), dir.path(), &pubkey);
        std::fs::write(dir.path().join(JSON_FILE), DOC.replace("Main", "Evil")).unwrap();
        assert_eq!(resolve(None, dir.path(), &pubkey).1, Source::Defaults);
        let other = hex(&SigningKey::from_bytes(&[9; 32]).verifying_key().to_bytes());
        assert_eq!(resolve(Some(signed(&key, DOC)), dir.path(), &other).1, Source::Defaults);
    }

    #[test]
    fn nothing_anywhere_gives_defaults() {
        let dir = tempfile::tempdir().unwrap();
        let (cfg, src) = resolve(None, dir.path(), &"00".repeat(32));
        assert_eq!((src, cfg), (Source::Defaults, RemoteConfig::default()));
    }

    #[test]
    fn rollback_and_expired_configs_are_rejected() {
        let key = SigningKey::from_bytes(&[3; 32]);
        let pubkey = hex(&key.verifying_key().to_bytes());
        let dir = tempfile::tempdir().unwrap();
        let v5 = r#"{"revision":5,"expires_at":4102444800,"theme":"v5"}"#;
        assert_eq!(resolve(Some(signed(&key, v5)), dir.path(), &pubkey).1, Source::Fresh);
        let v4 = r#"{"revision":4,"expires_at":4102444800,"theme":"v4"}"#;
        let (cfg, src) = resolve(Some(signed(&key, v4)), dir.path(), &pubkey);
        assert_eq!((src, cfg.theme.as_deref()), (Source::Cache, Some("v5")));
        let expired = r#"{"revision":6,"expires_at":1,"theme":"old"}"#;
        assert_eq!(resolve(Some(signed(&key, expired)), dir.path(), &pubkey).1, Source::Cache);
    }
}
