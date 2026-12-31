//! Integration tests for SynaptixLicense v1 enforcement in `auth-core`:
//! - 6-hour refresh revocation transition (active -> revoked blocks TCP 10001 & HTTP logins;
//!   NEVER emits `login_ret = 6` on TCP!)
//! - 72-hour offline grace cache transition (online -> cached -> expired blocks logins)
//! - `max_users` clamping across startup, `add_world`, `[1, 1] OpenWorldRequest`, and refresh re-clamp.

use std::fs;
use std::io::{Read, Write};
use std::net::{IpAddr, Ipv4Addr, SocketAddrV4, TcpListener as StdTcpListener};
use std::sync::atomic::{AtomicBool, AtomicUsize, Ordering};
use std::sync::{Arc, Mutex};
use std::time::Duration;

use auth_config::{AuthServerConfig, LicenseConfig, WorldEntryConfig};
use auth_core::license::{
    mask_hwid, refresh_license_once_at, verify_at, AuthLicenseState,
};
use auth_core::{clamp_zone_max_users_with_cap, serve_zone_listener, AuthEngine};
use auth_crypto::account_key::HASH_VERIFY;
use auth_db::InMemoryAuthRepository;
use auth_proto::frame::{RfFrame, RfFrameCodec};
use auth_proto::login_wire::login_ret;
use auth_proto::zone_wire::{acct_sub, TYPE_ACCOUNT};
use auth_proto::write_cstr;
use futures::{SinkExt, StreamExt};
use synaptix_license_core::{
    generate_seed_hex, salted_hash, sign_bytes, to_canonical_lf_json, AuthServerProductConfig,
    CustomerLicenseV1, CustomerProductsV1, GuardServerProductConfig, LauncherProductConfig,
    LicenseStatus, WebsiteProductConfig, SCHEMA_VERSION,
};
use tokio::net::{TcpListener, TcpStream};
use tokio_util::codec::Framed;

static SEQ: AtomicUsize = AtomicUsize::new(1);

fn temp_path(label: &str) -> std::path::PathBuf {
    std::env::temp_dir().join(format!(
        "synaptix_lic_int_{label}_{}_{}",
        std::process::id(),
        SEQ.fetch_add(1, Ordering::Relaxed)
    ))
}

fn build_doc(
    customer_id: &str,
    revision: u64,
    status: LicenseStatus,
    expires_at: u64,
    hwid: &str,
    auth_enabled: bool,
    max_users: u32,
) -> CustomerLicenseV1 {
    let salt = "0123456789abcdef0123456789abcdef".to_string();
    CustomerLicenseV1 {
        schema: SCHEMA_VERSION,
        customer_id: customer_id.to_string(),
        display_name: "RF Integration VPS".to_string(),
        status,
        revision,
        generated_at: 1_760_000_000,
        expires_at,
        offline_grace_hours: 24,
        server_hwid_hashes: vec![salted_hash(&salt, hwid)],
        salt,
        products: CustomerProductsV1 {
            launcher: LauncherProductConfig {
                enabled: true,
                message: String::new(),
            },
            auth_server: AuthServerProductConfig {
                enabled: auth_enabled,
                max_users,
            },
            guard_server: GuardServerProductConfig {
                enabled: true,
                allowed_mods: vec![],
            },
            website: WebsiteProductConfig { enabled: true },
        },
    }
}

fn sign_doc(doc: &CustomerLicenseV1, seed: &str) -> (Vec<u8>, String) {
    let raw = to_canonical_lf_json(doc).unwrap();
    let sig = sign_bytes(&raw, seed).unwrap();
    (raw, sig)
}

struct MockLicenseServer {
    url: String,
    payload: Arc<Mutex<Option<(Vec<u8>, String)>>>,
    stop: Arc<AtomicBool>,
}

impl MockLicenseServer {
    fn start(initial: (Vec<u8>, String)) -> Self {
        let listener = StdTcpListener::bind("127.0.0.1:0").unwrap();
        let addr = listener.local_addr().unwrap();
        listener.set_nonblocking(true).unwrap();

        let payload = Arc::new(Mutex::new(Some(initial)));
        let stop = Arc::new(AtomicBool::new(false));
        let p_clone = Arc::clone(&payload);
        let s_clone = Arc::clone(&stop);

        std::thread::spawn(move || {
            while !s_clone.load(Ordering::Relaxed) {
                match listener.accept() {
                    Ok((mut stream, _)) => {
                        let _ = stream.set_nonblocking(false);
                        let mut raw = Vec::new();
                        let mut buf = [0u8; 1024];
                        while !raw.windows(4).any(|w| w == b"\r\n\r\n") && raw.len() < 16 * 1024 {
                            match stream.read(&mut buf) {
                                Ok(0) | Err(_) => break,
                                Ok(n) => raw.extend_from_slice(&buf[..n]),
                            }
                        }
                        let head = String::from_utf8_lossy(&raw).into_owned();
                        let path = head.split_whitespace().nth(1).unwrap_or("/");
                        let current = p_clone.lock().unwrap().clone();
                        match current {
                            Some((_, sig)) if path.ends_with(".sig") => {
                                let body = format!("{sig}\n");
                                let _ = write!(
                                    stream,
                                    "HTTP/1.1 200 OK\r\nContent-Length: {}\r\nConnection: close\r\n\r\n{}",
                                    body.len(),
                                    body
                                );
                            }
                            Some((json, _)) if path.ends_with(".json") => {
                                let _ = write!(
                                    stream,
                                    "HTTP/1.1 200 OK\r\nContent-Length: {}\r\nConnection: close\r\n\r\n",
                                    json.len()
                                );
                                let _ = stream.write_all(&json);
                            }
                            _ => {
                                let _ = write!(
                                    stream,
                                    "HTTP/1.1 503 Service Unavailable\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"
                                );
                            }
                        }
                    }
                    Err(e) if e.kind() == std::io::ErrorKind::WouldBlock => {
                        std::thread::sleep(Duration::from_millis(10));
                    }
                    Err(_) => break,
                }
            }
        });

        Self {
            url: format!("http://127.0.0.1:{}/v1/customers/rf_int.json", addr.port()),
            payload,
            stop,
        }
    }

    fn set_payload(&self, next: Option<(Vec<u8>, String)>) {
        *self.payload.lock().unwrap() = next;
    }
}

impl Drop for MockLicenseServer {
    fn drop(&mut self) {
        self.stop.store(true, Ordering::Relaxed);
    }
}

fn make_licensed_engine(
    lic_cfg: LicenseConfig,
    hwid: &str,
    pubkey: &str,
    now: u64,
    config_file: Option<std::path::PathBuf>,
) -> Arc<AuthEngine> {
    let base = temp_path("eng");
    fs::create_dir_all(&base).unwrap();

    let mut cfg = AuthServerConfig::default();
    cfg.server.world_list_delay_ms = 0;
    cfg.security.firewall_store_path = base.join("fw.json").to_string_lossy().into_owned();
    cfg.security.audit_log_path = base.join("audit.jsonl").to_string_lossy().into_owned();
    cfg.launcher_hub.remote_config_path = base.join("remote.json").to_string_lossy().into_owned();
    cfg.launcher_hub.ed25519_secret_key_path =
        base.join("ed25519.key").to_string_lossy().into_owned();
    cfg.license = lic_cfg.clone();
    cfg.worlds = vec![WorldEntryConfig {
        code: 0,
        name: "RF NOVUS".into(),
        db_ip: "127.0.0.1".into(),
        db_name: "RF_World".into(),
        world_type: 0,
        max_users: 2532,
        gate: None,
    }];
    cfg.ensure_api_token();
    if let Some(ref p) = config_file {
        cfg.save_toml(p).unwrap();
    }

    let snap = verify_at(&lic_cfg, pubkey, hwid, now);
    let license_state = AuthLicenseState::from_snapshot(hwid.to_string(), snap);
    let repo = Arc::new(InMemoryAuthRepository::new_with_dev_seed());
    AuthEngine::with_config_path_and_license(cfg, repo, config_file, license_state)
}

#[tokio::test]
async fn six_hour_refresh_revocation_immediately_blocks_tcp_and_http_logins_without_ret6() {
    let (seed, pubkey) = generate_seed_hex().unwrap();
    let hwid = "VPS-REFRESH-REV-9988";
    let t0 = 1_760_000_000;
    let cache_dir = temp_path("refresh_rev");
    fs::create_dir_all(&cache_dir).unwrap();

    let active_doc = build_doc("rf_int", 1, LicenseStatus::Active, 0, hwid, true, 1200);
    let server = MockLicenseServer::start(sign_doc(&active_doc, &seed));

    let lic_cfg = LicenseConfig {
        customer_id: "rf_int".into(),
        cache_dir: cache_dir.to_string_lossy().into_owned(),
        endpoint_url: Some(server.url.clone()),
        refresh_interval_secs: 21_600,
    };

    let engine = make_licensed_engine(lic_cfg, hwid, &pubkey, t0, None);
    let initial = engine.license_snapshot();
    assert!(initial.allowed);
    assert_eq!(initial.outcome, "valid_online");
    assert_eq!(initial.effective_max_users, 1200);
    assert_eq!(initial.masked_hwid, mask_hwid(hwid));

    // Startup world slot must be clamped to 1200 (even though config specified 2532).
    assert_eq!(engine.world_snapshots()[0].max_users, 1200);

    // Active license allows both TCP 10001 login and HTTP login.
    let ip = IpAddr::V4(Ipv4Addr::new(127, 0, 0, 1));
    let (tcp_ok, _) = engine.handle_login(1, ip, "test1", "test1").await;
    assert_eq!(tcp_ok.payload[0], login_ret::SUCCESS);

    let http_ok = engine.http_client_login("test1", "test1", None, None, ip).await;
    assert!(http_ok.is_ok(), "active license must permit HTTP login");

    // Remote license flips to REVOKED on revision 2 at t0 + 6h (21_600s).
    let revoked_doc = build_doc("rf_int", 2, LicenseStatus::Revoked, 0, hwid, true, 1200);
    server.set_payload(Some(sign_doc(&revoked_doc, &seed)));

    let refreshed = refresh_license_once_at(&engine, &pubkey, t0 + 21_600).await;
    assert!(!refreshed.allowed);
    assert_eq!(refreshed.outcome, "revoked");
    assert_eq!(refreshed.effective_max_users, 0);
    assert!(!engine.license_snapshot().allowed);

    // Subsequent TCP login for both player and staff ('!') must be rejected and NEVER emit ret_code 6!
    for (user, pass) in [("test1", "test1"), ("!gm1", "gm1234")] {
        let (tcp_denied, overlap) = engine.handle_login(2, ip, user, pass).await;
        assert!(overlap.is_none());
        let ret_code = tcp_denied.payload[0];
        assert_ne!(ret_code, 0, "revoked license must not return SUCCESS");
        assert_ne!(
            ret_code, 6,
            "CRITICAL NO-GO: TCP login error MUST NEVER emit login_ret = 6"
        );
        assert_eq!(ret_code, login_ret::BLOCKED_OR_DENIED);
    }

    // Subsequent HTTP login must immediately fail with 503 + code "license.inactive".
    let http_denied = engine
        .http_client_login("test1", "test1", None, None, ip)
        .await
        .expect_err("revoked license must block HTTP login");
    assert_eq!(http_denied.status, 503);
    assert_eq!(http_denied.code, "license.inactive");
    assert!(!http_denied.message.is_empty());

    let _ = fs::remove_dir_all(&cache_dir);
}

#[tokio::test]
async fn max_users_clamping_enforced_across_startup_add_world_open_world_and_refresh() {
    let (seed, pubkey) = generate_seed_hex().unwrap();
    let hwid = "VPS-CLAMP-SITES-01";
    let t0 = 1_760_000_000;
    let cache_dir = temp_path("clamp_sites");
    fs::create_dir_all(&cache_dir).unwrap();
    let cfg_file = temp_path("clamp_cfg").with_extension("toml");

    // Unit check for clamp_zone_max_users_with_cap
    assert_eq!(clamp_zone_max_users_with_cap(500, 2532), 500);
    assert_eq!(clamp_zone_max_users_with_cap(5000, 5000), 2532);
    assert_eq!(clamp_zone_max_users_with_cap(2000, 500), 500);
    assert_eq!(clamp_zone_max_users_with_cap(0, 500), 1);
    assert_eq!(clamp_zone_max_users_with_cap(500, 0), 1);

    // Start with license cap = 500
    let doc_500 = build_doc("rf_int", 1, LicenseStatus::Active, 0, hwid, true, 500);
    let server = MockLicenseServer::start(sign_doc(&doc_500, &seed));
    let lic_cfg = LicenseConfig {
        customer_id: "rf_int".into(),
        cache_dir: cache_dir.to_string_lossy().into_owned(),
        endpoint_url: Some(server.url.clone()),
        refresh_interval_secs: 21_600,
    };

    let engine = make_licensed_engine(lic_cfg, hwid, &pubkey, t0, Some(cfg_file.clone()));

    // (a) Startup world slot init clamped 2532 -> 500
    assert_eq!(engine.world_snapshots()[0].max_users, 500);

    // (b) add_world clamps 5000 -> 500
    let added = engine
        .add_world(WorldEntryConfig {
            code: 1,
            name: "RF ETHER".into(),
            db_ip: "127.0.0.1".into(),
            db_name: "RF_World_2".into(),
            world_type: 0,
            max_users: 5000,
            gate: Some(SocketAddrV4::new(Ipv4Addr::new(192, 0, 2, 10), 27780)),
        })
        .expect("add_world should succeed");
    assert_eq!(added.max_users, 500);
    assert_eq!(engine.world_snapshots()[1].max_users, 500);

    // (c) [1, 1] OpenWorldRequest keeps world 0 clamped at 500
    let zone_l = TcpListener::bind("127.0.0.1:0").await.unwrap();
    let zone_addr = zone_l.local_addr().unwrap();
    tokio::spawn(serve_zone_listener(Arc::clone(&engine), zone_l));

    let z_stream = TcpStream::connect(zone_addr).await.unwrap();
    let (mut z_tx, mut z_rx) = Framed::new(z_stream, RfFrameCodec::new(65535)).split();

    let mut open_req = vec![0u8; 70];
    open_req[0..33].copy_from_slice(&write_cstr::<33>("RF NOVUS"));
    open_req[34..38].copy_from_slice(&[127, 0, 0, 1]);
    open_req[38..70].copy_from_slice(&HASH_VERIFY);
    z_tx.send(RfFrame::new(TYPE_ACCOUNT, acct_sub::OPEN_WORLD_REQ, open_req))
        .await
        .unwrap();
    let reply = tokio::time::timeout(Duration::from_secs(5), z_rx.next())
        .await
        .unwrap()
        .unwrap()
        .unwrap();
    assert_eq!((reply.type0, reply.type1), (TYPE_ACCOUNT, acct_sub::OPEN_WORLD_OK));
    assert_eq!(engine.world_snapshots()[0].max_users, 500);

    // (f) 6h refresh lowers license cap from 500 -> 250 -> existing WorldSlots re-clamp immediately!
    let doc_250 = build_doc("rf_int", 2, LicenseStatus::Active, 0, hwid, true, 250);
    server.set_payload(Some(sign_doc(&doc_250, &seed)));
    let snap2 = refresh_license_once_at(&engine, &pubkey, t0 + 21_600).await;
    assert!(snap2.allowed);
    assert_eq!(snap2.effective_max_users, 250);
    assert_eq!(engine.world_snapshots()[0].max_users, 250);
    assert_eq!(engine.world_snapshots()[1].max_users, 250);

    let _ = fs::remove_dir_all(&cache_dir);
    let _ = fs::remove_file(&cfg_file);
}

#[tokio::test]
async fn offline_72h_grace_refresh_allows_until_expiry_then_blocks_logins() {
    let (seed, pubkey) = generate_seed_hex().unwrap();
    let hwid = "VPS-OFFLINE-72H-99";
    let t0 = 1_760_000_000;
    let cache_dir = temp_path("offline_72h_refresh");
    fs::create_dir_all(&cache_dir).unwrap();

    let active_doc = build_doc("rf_int", 1, LicenseStatus::Active, 0, hwid, true, 900);
    let server = MockLicenseServer::start(sign_doc(&active_doc, &seed));
    let lic_cfg = LicenseConfig {
        customer_id: "rf_int".into(),
        cache_dir: cache_dir.to_string_lossy().into_owned(),
        endpoint_url: Some(server.url.clone()),
        refresh_interval_secs: 21_600,
    };

    let engine = make_licensed_engine(lic_cfg, hwid, &pubkey, t0, None);
    assert_eq!(engine.license_snapshot().outcome, "valid_online");

    // Simulate remote outage (HTTP 503).
    server.set_payload(None);

    // Within 72h grace -> ValidCached, logins still allowed.
    let cached = refresh_license_once_at(&engine, &pubkey, t0 + 72 * 3600).await;
    assert!(cached.allowed);
    assert_eq!(cached.outcome, "valid_cached");
    assert!(cached.grace_cached);
    assert_eq!(cached.effective_max_users, 900);

    let ip = IpAddr::V4(Ipv4Addr::new(127, 0, 0, 1));
    assert!(engine.http_client_login("test1", "test1", None, None, ip).await.is_ok());

    // Past 72h grace -> fails closed, logins immediately blocked!
    let expired = refresh_license_once_at(&engine, &pubkey, t0 + 72 * 3600 + 1).await;
    assert!(!expired.allowed);
    assert_eq!(expired.outcome, "expired");
    assert!(!expired.grace_cached);
    assert_eq!(expired.effective_max_users, 0);

    let err = engine
        .http_client_login("test1", "test1", None, None, ip)
        .await
        .expect_err("expired offline grace must block login");
    assert_eq!(err.status, 503);
    assert_eq!(err.code, "license.inactive");

    let _ = fs::remove_dir_all(&cache_dir);
}
