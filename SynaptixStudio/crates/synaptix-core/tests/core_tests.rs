use sha2::{Digest, Sha256};
use std::fs;
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicU64, Ordering};
use synaptix_core::{
    LicenseManager, VerifyOutcome, DEFAULT_STUDIO_GRACE_HOURS, OFFICIAL_LICENSE_PUBKEY_HEX,
};
use synaptix_license_core::{
    decode_hex, encode_hex, generate_seed_hex, salted_hash, sign_bytes, to_canonical_lf_json,
    LicenseStatus, StudioEntry, StudioRegistryV1, SCHEMA_VERSION,
};

static NEXT_TEMP_ID: AtomicU64 = AtomicU64::new(1);

struct TempTestDir {
    path: PathBuf,
}

impl TempTestDir {
    fn new(label: &str) -> Self {
        let id = NEXT_TEMP_ID.fetch_add(1, Ordering::Relaxed);
        let pid = std::process::id();
        let path = std::env::temp_dir().join(format!("synaptix_core_test_{label}_{pid}_{id}"));
        let _ = fs::remove_dir_all(&path);
        fs::create_dir_all(&path).expect("create temp test dir");
        Self { path }
    }

    fn path(&self) -> &Path {
        &self.path
    }
}

impl Drop for TempTestDir {
    fn drop(&mut self) {
        let _ = fs::remove_dir_all(&self.path);
    }
}

fn build_signed_registry(
    seed_hex: &str,
    revision: u64,
    status: LicenseStatus,
    expires_at: u64,
    key: &str,
    hwid: &str,
) -> (Vec<u8>, String) {
    let salt = "0123456789abcdef0123456789abcdef".to_string();
    let doc = StudioRegistryV1 {
        schema: SCHEMA_VERSION,
        product: "studio".to_string(),
        revision,
        generated_at: 1_765_000_000,
        offline_grace_hours: DEFAULT_STUDIO_GRACE_HOURS,
        entries: vec![StudioEntry {
            id: "stu-test-001".to_string(),
            label: "QA Seat".to_string(),
            status,
            tier: "pro".to_string(),
            key_hash: salted_hash(&salt, key),
            hwid_hash: salted_hash(&salt, hwid),
            salt,
            expires_at,
            features: vec!["full".to_string()],
        }],
    };
    let raw = to_canonical_lf_json(&doc).expect("canonical LF json");
    let sig = sign_bytes(&raw, seed_hex).expect("sign bytes");
    (raw, sig)
}

#[test]
fn canonical_hwid_and_salted_hash_are_portable_and_deterministic() {
    let hwid = LicenseManager::get_hwid();
    assert!(!hwid.is_empty(), "canonical HWID must not be empty");
    assert_eq!(hwid, hwid.trim(), "canonical HWID must be trimmed");
    assert_eq!(
        hwid,
        hwid.to_ascii_uppercase(),
        "canonical HWID must be uppercase"
    );

    let salt = "aabbccddeeff00112233445566778899";
    let h1 = salted_hash(salt, &hwid);
    let h2 = salted_hash(salt, &format!("  {} \n", hwid.to_ascii_lowercase()));
    assert_eq!(h1.len(), 64);
    assert_eq!(h1, h2);
    assert_ne!(h1, salted_hash("11111111111111111111111111111111", &hwid));
}

#[test]
fn official_pubkey_hex_sanity_and_sha256_fingerprint() {
    assert_eq!(OFFICIAL_LICENSE_PUBKEY_HEX.len(), 64);
    let bytes = decode_hex::<32>(OFFICIAL_LICENSE_PUBKEY_HEX)
        .expect("OFFICIAL_LICENSE_PUBKEY_HEX must decode to 32 bytes");
    let digest = Sha256::digest(bytes);
    let fingerprint = encode_hex(&digest);
    assert!(
        fingerprint.starts_with("58aa000a9e0e64b1"),
        "unexpected official pubkey fingerprint: {fingerprint}"
    );
}

#[test]
fn empty_key_fails_closed_without_network() {
    let tmp = TempTestDir::new("empty_key");
    let (_seed, pubkey) = generate_seed_hex().expect("generate keypair");
    let mgr = LicenseManager::with_config(
        "https://invalid.local/licenses.json",
        pubkey,
        tmp.path(),
        "TEST-HWID-001",
    );

    let res = mgr.verify_license("   ");
    assert!(!res.is_allowed());
    assert_eq!(res.outcome, VerifyOutcome::InvalidKey);

    let res_at = mgr.verify_license_at("", 1_765_000_100);
    assert!(!res_at.is_allowed());
    assert_eq!(res_at.outcome, VerifyOutcome::InvalidKey);
}

#[test]
fn online_valid_seat_and_72h_offline_cache_and_grace_expiry() {
    let tmp = TempTestDir::new("online_and_grace");
    let (seed, pubkey) = generate_seed_hex().expect("generate keypair");
    let key = "SYN-ABCD-EFGH-JKLM-2345";
    let hwid = "TEST-BOARD-9901";
    let t0 = 1_765_000_000u64;

    let mgr = LicenseManager::with_config(
        "https://invalid.local/licenses.json",
        pubkey,
        tmp.path(),
        hwid,
    );

    // Offline before any cache exists fails closed with UnreachableNoCache.
    let no_cache = mgr.verify_signed_bytes_at(None, key, t0);
    assert!(!no_cache.is_allowed());
    assert_eq!(no_cache.outcome, VerifyOutcome::UnreachableNoCache);

    // Online valid payload verifies and populates signed cache.
    let (raw, sig) = build_signed_registry(&seed, 1, LicenseStatus::Active, 0, key, hwid);
    let online = mgr.verify_signed_bytes_at(Some((&raw, &sig)), " syn-abcd-efgh-jklm-2345 ", t0);
    assert!(online.is_allowed());
    assert_eq!(online.outcome, VerifyOutcome::Valid);
    assert_eq!(online.revision, Some(1));

    // Offline within 72h grace window succeeds as ValidCached.
    let within_grace = t0 + u64::from(DEFAULT_STUDIO_GRACE_HOURS) * 3600;
    let cached = mgr.verify_signed_bytes_at(None, key, within_grace);
    assert!(cached.is_allowed());
    assert_eq!(cached.outcome, VerifyOutcome::ValidCached);
    assert_eq!(cached.cached_at, Some(t0));

    // Offline past 72h grace window fails closed.
    let past_grace = within_grace + 1;
    let expired = mgr.verify_signed_bytes_at(None, key, past_grace);
    assert!(!expired.is_allowed());
    assert_eq!(expired.outcome, VerifyOutcome::Expired);
}

#[test]
fn hwid_mismatch_fails_closed() {
    let tmp = TempTestDir::new("hwid_mismatch");
    let (seed, pubkey) = generate_seed_hex().expect("generate keypair");
    let key = "SYN-ABCD-EFGH-JKLM-2345";
    let t0 = 1_765_000_000u64;

    let (raw, sig) = build_signed_registry(&seed, 1, LicenseStatus::Active, 0, key, "BOARD-A");
    let mgr = LicenseManager::with_config(
        "https://invalid.local/licenses.json",
        pubkey,
        tmp.path(),
        "BOARD-B",
    );

    let res = mgr.verify_signed_bytes_at(Some((&raw, &sig)), key, t0);
    assert!(!res.is_allowed());
    assert_eq!(res.outcome, VerifyOutcome::HwidMismatch);
}

#[test]
fn revoked_seat_supersedes_cached_active_seat() {
    let tmp = TempTestDir::new("revoked_supersedes");
    let (seed, pubkey) = generate_seed_hex().expect("generate keypair");
    let key = "SYN-ABCD-EFGH-JKLM-2345";
    let hwid = "TEST-BOARD-REV1";
    let t0 = 1_765_000_000u64;

    let mgr = LicenseManager::with_config(
        "https://invalid.local/licenses.json",
        pubkey,
        tmp.path(),
        hwid,
    );

    let (raw_v1, sig_v1) = build_signed_registry(&seed, 1, LicenseStatus::Active, 0, key, hwid);
    let r1 = mgr.verify_signed_bytes_at(Some((&raw_v1, &sig_v1)), key, t0);
    assert!(r1.is_allowed());
    assert_eq!(r1.outcome, VerifyOutcome::Valid);

    let (raw_v2, sig_v2) = build_signed_registry(&seed, 2, LicenseStatus::Revoked, 0, key, hwid);
    let r2 = mgr.verify_signed_bytes_at(Some((&raw_v2, &sig_v2)), key, t0 + 60);
    assert!(!r2.is_allowed());
    assert_eq!(r2.outcome, VerifyOutcome::Revoked);

    // Subsequent offline check must also fail closed with Revoked (never resurrect v1).
    let r3 = mgr.verify_signed_bytes_at(None, key, t0 + 120);
    assert!(!r3.is_allowed());
    assert_eq!(r3.outcome, VerifyOutcome::Revoked);
}

#[test]
fn revision_rollback_fails_closed() {
    let tmp = TempTestDir::new("rollback");
    let (seed, pubkey) = generate_seed_hex().expect("generate keypair");
    let key = "SYN-ABCD-EFGH-JKLM-2345";
    let hwid = "TEST-BOARD-RB01";
    let t0 = 1_765_000_000u64;

    let mgr = LicenseManager::with_config(
        "https://invalid.local/licenses.json",
        pubkey,
        tmp.path(),
        hwid,
    );

    let (raw_v5, sig_v5) = build_signed_registry(&seed, 5, LicenseStatus::Active, 0, key, hwid);
    let r1 = mgr.verify_signed_bytes_at(Some((&raw_v5, &sig_v5)), key, t0);
    assert!(r1.is_allowed());

    let (raw_v4, sig_v4) = build_signed_registry(&seed, 4, LicenseStatus::Active, 0, key, hwid);
    let r2 = mgr.verify_signed_bytes_at(Some((&raw_v4, &sig_v4)), key, t0 + 60);
    assert!(!r2.is_allowed());
    assert_eq!(r2.outcome, VerifyOutcome::RollbackDetected);
}

#[test]
fn tampered_cache_fails_closed() {
    let tmp = TempTestDir::new("tampered_cache");
    let (seed, pubkey) = generate_seed_hex().expect("generate keypair");
    let key = "SYN-ABCD-EFGH-JKLM-2345";
    let hwid = "TEST-BOARD-TMP1";
    let t0 = 1_765_000_000u64;

    let mgr = LicenseManager::with_config(
        "https://invalid.local/licenses.json",
        pubkey,
        tmp.path(),
        hwid,
    );

    let (raw, sig) = build_signed_registry(&seed, 1, LicenseStatus::Active, 0, key, hwid);
    let online = mgr.verify_signed_bytes_at(Some((&raw, &sig)), key, t0);
    assert!(online.is_allowed());

    // Tamper with cached JSON on disk.
    let cache = mgr.signed_cache();
    let mut tampered = fs::read(cache.json_path()).expect("read cached json");
    tampered.push(b' ');
    fs::write(cache.json_path(), tampered).expect("write tampered json");

    let offline = mgr.verify_signed_bytes_at(None, key, t0 + 60);
    assert!(!offline.is_allowed());
    assert_eq!(offline.outcome, VerifyOutcome::SignatureInvalid);
}

#[cfg(debug_assertions)]
#[test]
fn loopback_http_online_verify_populates_cache_in_debug() {
    use std::io::{Read, Write};
    use std::net::TcpListener;

    let tmp = TempTestDir::new("loopback_http");
    let (seed, pubkey) = generate_seed_hex().expect("generate keypair");
    let key = "SYN-ABCD-EFGH-JKLM-2345";
    let hwid = "TEST-BOARD-HTTP";
    let t0 = 1_765_000_000u64;

    let (raw, sig) = build_signed_registry(&seed, 3, LicenseStatus::Active, 0, key, hwid);
    let sig_bytes = format!("{sig}\n").into_bytes();

    let listener = TcpListener::bind("127.0.0.1:0").expect("bind loopback");
    let port = listener.local_addr().expect("local addr").port();
    let registry_url = format!("http://127.0.0.1:{port}/v1/studio/licenses.json");

    let raw_clone = raw.clone();
    let server = std::thread::spawn(move || {
        for _ in 0..2 {
            let Ok((mut stream, _)) = listener.accept() else {
                return;
            };
            let mut req = Vec::new();
            let mut buf = [0u8; 1024];
            while !req.windows(4).any(|w| w == b"\r\n\r\n") && req.len() < 16 * 1024 {
                match stream.read(&mut buf) {
                    Ok(0) | Err(_) => break,
                    Ok(n) => req.extend_from_slice(&buf[..n]),
                }
            }
            let head = String::from_utf8_lossy(&req).into_owned();
            let path = head.split_whitespace().nth(1).unwrap_or("/");
            let (status, body): (&str, &[u8]) = match path {
                "/v1/studio/licenses.json" => ("200 OK", &raw_clone),
                "/v1/studio/licenses.json.sig" => ("200 OK", &sig_bytes),
                _ => ("404 Not Found", b""),
            };
            let _ = write!(
                stream,
                "HTTP/1.1 {status}\r\nContent-Length: {}\r\nConnection: close\r\n\r\n",
                body.len()
            );
            let _ = stream.write_all(body);
        }
    });

    let mgr = LicenseManager::with_config(registry_url, pubkey, tmp.path(), hwid);
    let res = mgr.verify_license_at(key, t0);
    let _ = server.join();

    assert!(res.is_allowed());
    assert_eq!(res.outcome, VerifyOutcome::Valid);
    assert_eq!(res.revision, Some(3));

    // After server stops, offline verification uses the signed cache populated over HTTP.
    let offline = mgr.verify_license_at(key, t0 + 3600);
    assert!(offline.is_allowed());
    assert_eq!(offline.outcome, VerifyOutcome::ValidCached);
    assert_eq!(offline.cached_at, Some(t0));
}
