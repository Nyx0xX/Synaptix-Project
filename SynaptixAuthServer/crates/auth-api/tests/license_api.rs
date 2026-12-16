//! Integration tests for `GET /api/v1/license/status`, admin-only bearer auth enforcement,
//! API `max_users` license clamping, and HTTP login blocking on license deactivation.

use std::net::SocketAddr;
use std::sync::atomic::{AtomicUsize, Ordering};
use std::sync::Arc;

use auth_api::build_router;
use auth_config::{AuthServerConfig, WorldEntryConfig};
use auth_core::license::{mask_hwid, resolve_at, AuthLicenseState};
use auth_core::AuthEngine;
use auth_db::InMemoryAuthRepository;
use synaptix_license_core::{
    generate_seed_hex, salted_hash, sign_bytes, to_canonical_lf_json, AuthServerProductConfig,
    CustomerLicenseV1, CustomerProductsV1, GuardServerProductConfig, LauncherProductConfig,
    LicenseStatus, WebsiteProductConfig, SCHEMA_VERSION,
};
use tokio::io::{AsyncReadExt, AsyncWriteExt};
use tokio::net::{TcpListener, TcpStream};

static SEQ: AtomicUsize = AtomicUsize::new(1);
const ADMIN_TOK: &str = "admin-license-test-token-123456";
const BOT_TOK: &str = "bot-license-test-token-654321";

fn make_doc(
    hwid: &str,
    status: LicenseStatus,
    expires_at: u64,
    auth_enabled: bool,
    max_users: u32,
) -> CustomerLicenseV1 {
    let salt = "abcdef0123456789abcdef0123456789".to_string();
    CustomerLicenseV1 {
        schema: SCHEMA_VERSION,
        customer_id: "rf_api_demo".into(),
        display_name: "RF API Demo".into(),
        status,
        revision: 1,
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

fn make_engine_with_license(license_state: AuthLicenseState) -> Arc<AuthEngine> {
    let mut cfg = AuthServerConfig::default();
    let pid = std::process::id();
    let seq = SEQ.fetch_add(1, Ordering::Relaxed);
    let tmp = std::env::temp_dir().display().to_string();
    cfg.security.api_bearer_token = ADMIN_TOK.into();
    cfg.security.bot_bearer_token = BOT_TOK.into();
    cfg.security.firewall_store_path = format!("{tmp}/lic_api_fw_{pid}_{seq}.json");
    cfg.security.audit_log_path = format!("{tmp}/lic_api_audit_{pid}_{seq}.jsonl");
    cfg.smtp.outbox_log_path = format!("{tmp}/lic_api_mail_{pid}_{seq}.jsonl");
    cfg.launcher_hub.remote_config_path = format!("{tmp}/lic_api_remote_{pid}_{seq}.json");
    cfg.launcher_hub.ed25519_secret_key_path = format!("{tmp}/lic_api_key_{pid}_{seq}.key");
    cfg.worlds = vec![WorldEntryConfig {
        code: 0,
        name: "RF NOVUS".into(),
        db_ip: "127.0.0.1".into(),
        db_name: "RF_World".into(),
        world_type: 0,
        max_users: 2532,
        gate: None,
    }];
    let repo = Arc::new(InMemoryAuthRepository::new_with_dev_seed());
    AuthEngine::with_config_path_and_license(cfg, repo, None, license_state)
}

async fn serve(engine: &Arc<AuthEngine>) -> SocketAddr {
    let listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
    let addr = listener.local_addr().unwrap();
    let app = build_router(Arc::clone(engine));
    tokio::spawn(async move {
        let _ = axum::serve(
            listener,
            app.into_make_service_with_connect_info::<SocketAddr>(),
        )
        .await;
    });
    addr
}

async fn http_json(
    addr: SocketAddr,
    method: &str,
    path: &str,
    bearer: Option<&str>,
    body: Option<&str>,
) -> (u16, String, serde_json::Value) {
    let mut s = TcpStream::connect(addr).await.unwrap();
    let payload = body.unwrap_or("");
    let auth = bearer
        .map(|t| format!("Authorization: Bearer {t}\r\n"))
        .unwrap_or_default();
    let raw_req = format!(
        "{method} {path} HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n{auth}Content-Type: application/json\r\nContent-Length: {}\r\n\r\n{payload}",
        payload.len()
    );
    s.write_all(raw_req.as_bytes()).await.unwrap();
    let mut raw = Vec::new();
    s.read_to_end(&mut raw).await.unwrap();
    let text = String::from_utf8_lossy(&raw).into_owned();
    let (head, body_part) = text.split_once("\r\n\r\n").unwrap_or((&text, ""));
    let status = head
        .lines()
        .next()
        .and_then(|l| l.split_whitespace().nth(1))
        .and_then(|c| c.parse::<u16>().ok())
        .unwrap_or(0);
    let json = serde_json::from_str(body_part).unwrap_or(serde_json::Value::Null);
    (status, body_part.to_owned(), json)
}

#[tokio::test]
async fn license_status_endpoint_requires_admin_auth_and_clamps_world_max_users() {
    let (seed, pubkey) = generate_seed_hex().unwrap();
    let raw_hwid = "SECRET-RAW-VPS-HWID-123456";
    let now = 1_760_000_000;
    // Expires in exactly 14 days -> expiry_warning = true, days_remaining = 14
    let doc = make_doc(raw_hwid, LicenseStatus::Active, now + 14 * 86_400, true, 500);
    let raw = to_canonical_lf_json(&doc).unwrap();
    let sig = sign_bytes(&raw, &seed).unwrap();
    let snap = resolve_at(Some((&raw, &sig)), "rf_api_demo", &pubkey, raw_hwid, None, now);

    let engine = make_engine_with_license(AuthLicenseState::from_snapshot(
        raw_hwid.to_string(),
        snap,
    ));
    let addr = serve(&engine).await;

    // Unauthenticated must return 401
    let (st_unauth, _, _) = http_json(addr, "GET", "/api/v1/license/status", None, None).await;
    assert_eq!(st_unauth, 401);

    // Scoped bot bearer token must return 401
    let (st_bot, _, _) =
        http_json(addr, "GET", "/api/v1/license/status", Some(BOT_TOK), None).await;
    assert_eq!(st_bot, 401);

    // Admin bearer token returns 200 with exact schema and NEVER leaks raw HWID
    let (st_ok, raw_body, json) =
        http_json(addr, "GET", "/api/v1/license/status", Some(ADMIN_TOK), None).await;
    assert_eq!(st_ok, 200);
    assert!(
        !raw_body.contains(raw_hwid),
        "GET /api/v1/license/status must NEVER expose raw HWID"
    );
    assert_eq!(json["allowed"], true);
    assert_eq!(json["outcome"], "valid_online");
    assert_eq!(json["customer_id"], "rf_api_demo");
    assert_eq!(json["display_name"], "RF API Demo");
    assert_eq!(json["effective_max_users"], 500);
    assert_eq!(json["expires_at"], now + 14 * 86_400);
    assert_eq!(json["expiry_warning"], true);
    assert_eq!(json["days_remaining"], 14);
    assert_eq!(json["grace_cached"], false);
    assert_eq!(json["masked_hwid"], mask_hwid(raw_hwid));
    assert_eq!(json["last_checked_at"], now);
    assert!(json["message"].as_str().is_some_and(|s| !s.is_empty()));

    // Admin API POST /api/v1/worlds/0/max-users clamps against license cap (500) and >= 1
    let (st_high, _, high_json) = http_json(
        addr,
        "POST",
        "/api/v1/worlds/0/max-users",
        Some(ADMIN_TOK),
        Some(r#"{"max_users": 2532}"#),
    )
    .await;
    assert_eq!(st_high, 200);
    assert_eq!(high_json["max_users"], 500);

    let (st_zero, _, zero_json) = http_json(
        addr,
        "POST",
        "/api/v1/worlds/0/max-users",
        Some(ADMIN_TOK),
        Some(r#"{"max_users": 0}"#),
    )
    .await;
    assert_eq!(st_zero, 200);
    assert_eq!(zero_json["max_users"], 1);

    // Flip license to revoked -> /api/v1/license/status reflects revoked AND /api/v1/client/login returns 503 license.inactive
    let revoked_doc = make_doc(raw_hwid, LicenseStatus::Revoked, 0, true, 500);
    let raw_rev = to_canonical_lf_json(&revoked_doc).unwrap();
    let sig_rev = sign_bytes(&raw_rev, &seed).unwrap();
    let snap_rev = resolve_at(
        Some((&raw_rev, &sig_rev)),
        "rf_api_demo",
        &pubkey,
        raw_hwid,
        None,
        now + 21_600,
    );
    engine.apply_license_snapshot(snap_rev);

    let (st_after, _, after_json) =
        http_json(addr, "GET", "/api/v1/license/status", Some(ADMIN_TOK), None).await;
    assert_eq!(st_after, 200);
    assert_eq!(after_json["allowed"], false);
    assert_eq!(after_json["outcome"], "revoked");
    assert_eq!(after_json["effective_max_users"], 0);

    let (st_login, _, login_json) = http_json(
        addr,
        "POST",
        "/api/v1/client/login",
        None,
        Some(r#"{"account_id":"test1","password":"test1"}"#),
    )
    .await;
    assert_eq!(st_login, 503);
    assert_eq!(login_json["code"], "license.inactive");
}
