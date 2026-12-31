//! Regression tests for the security audit findings (2FA bypasses, rate-limit
//! gaps, forwarded-IP spoofing, one-time-code brute force, account-lookup
//! confusion, and unauthenticated zone opcodes).

use std::net::{IpAddr, Ipv4Addr, SocketAddr};
use std::sync::atomic::{AtomicUsize, Ordering};
use std::sync::Arc;
use std::time::Duration;

use auth_api::build_router;
use auth_config::{AuthServerConfig, WorldEntryConfig};
use auth_core::{serve_login_listener, serve_zone_listener, AuthEngine};
use auth_crypto::crypt_key::{encode_plain_field, CryptKey};
use auth_crypto::totp::{sha256_hex, totp_code};
use auth_db::{AuthRepository, InMemoryAuthRepository};
use auth_proto::frame::{RfFrame, RfFrameCodec};
use auth_proto::zone_wire::{acct_sub, ctrl_sub, TYPE_ACCOUNT, TYPE_CONTROL};
use futures::{SinkExt, StreamExt};
use tokio::io::{AsyncReadExt, AsyncWriteExt};
use tokio::net::{TcpListener, TcpStream};
use tokio_util::codec::Framed;

static TEST_SEQ: AtomicUsize = AtomicUsize::new(1);
const ADMIN: &str = "test-secret-token-123456";

fn make_engine(tweak: impl FnOnce(&mut AuthServerConfig)) -> (Arc<AuthEngine>, Arc<InMemoryAuthRepository>) {
    let mut cfg = AuthServerConfig::default();
    let pid = std::process::id();
    let seq = TEST_SEQ.fetch_add(1, Ordering::Relaxed);
    let tmp = std::env::temp_dir().display().to_string();
    cfg.security.api_bearer_token = ADMIN.into();
    cfg.security.firewall_store_path = format!("{tmp}/sec_fw_{pid}_{seq}.json");
    cfg.security.audit_log_path = format!("{tmp}/sec_audit_{pid}_{seq}.jsonl");
    cfg.smtp.outbox_log_path = format!("{tmp}/sec_mail_{pid}_{seq}.jsonl");
    cfg.launcher_hub.remote_config_path = format!("{tmp}/sec_remote_{pid}_{seq}.json");
    cfg.launcher_hub.ed25519_secret_key_path = format!("{tmp}/sec_ed25519_{pid}_{seq}.key");
    cfg.worlds = vec![WorldEntryConfig {
        code: 0,
        name: "RF NOVUS".into(),
        db_ip: "127.0.0.1".into(),
        db_name: "RF_World".into(),
        world_type: 0,
        max_users: 2532,
        gate: None,
    }];
    tweak(&mut cfg);
    let repo = Arc::new(InMemoryAuthRepository::new_with_dev_seed());
    let engine = AuthEngine::new(cfg, Arc::clone(&repo) as Arc<dyn AuthRepository>);
    (engine, repo)
}

async fn serve_api(engine: &Arc<AuthEngine>) -> SocketAddr {
    let listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
    let addr = listener.local_addr().unwrap();
    let app = build_router(Arc::clone(engine));
    tokio::spawn(async move {
        let _ = axum::serve(listener, app.into_make_service_with_connect_info::<SocketAddr>()).await;
    });
    addr
}

/// Minimal HTTP/1.1 client. `xff` sets `X-Forwarded-For` (the test peer is
/// loopback, which is a trusted proxy by default).
async fn req(
    addr: SocketAddr,
    method: &str,
    path: &str,
    bearer: Option<&str>,
    xff: Option<&str>,
    body: Option<&str>,
) -> (u16, serde_json::Value) {
    let mut s = TcpStream::connect(addr).await.unwrap();
    let payload = body.unwrap_or("");
    let auth = bearer.map(|t| format!("Authorization: Bearer {t}\r\n")).unwrap_or_default();
    let fwd = xff.map(|v| format!("X-Forwarded-For: {v}\r\n")).unwrap_or_default();
    let raw_req = format!(
        "{method} {path} HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n{auth}{fwd}Content-Type: application/json\r\nContent-Length: {}\r\n\r\n{payload}",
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
    (status, json)
}

fn now_secs() -> u64 {
    std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .unwrap()
        .as_secs()
}

/// Enables 2FA on a seeded account directly in the repository and returns the secret.
async fn enable_2fa(repo: &InMemoryAuthRepository, serial: u32) -> String {
    let secret = auth_crypto::totp::generate_totp_secret();
    repo.enable_totp(serial, &secret, &[sha256_hex("AAAA-BBBB")]).await.unwrap();
    secret
}

// ---- Item 1: 2FA must not be bypassable on the legacy TCP login --------------

#[tokio::test]
async fn tcp_login_and_push_close_refuse_2fa_accounts() {
    let (engine, repo) = make_engine(|_| {});
    enable_2fa(&repo, 1001).await;

    let ip = IpAddr::V4(Ipv4Addr::new(10, 1, 1, 1));
    let (reply, overlap) = engine.handle_login(1, ip, "test1", "test1").await;
    assert_eq!(reply.payload[0], 4, "2FA account must be refused (ret 4) on port 10001");
    assert!(overlap.is_none());
    assert!(engine.sessions_by_serial.read().is_empty(), "no session may be created");

    let push = engine.handle_push_close(ip, "test1", "test1", 1001).await;
    assert_eq!(push.payload[0], 27);

    // An account without 2FA still logs in over TCP.
    let (reply, _) = engine.handle_login(2, ip, "test2", "test2").await;
    assert_eq!(reply.payload[0], 0);
}

// ---- Item 2: password alone must not replace or bypass 2FA --------------------

#[tokio::test]
async fn enabled_2fa_cannot_be_replaced_or_skipped_with_password_only() {
    let (engine, repo) = make_engine(|_| {});
    let addr = serve_api(&engine).await;
    let secret = enable_2fa(&repo, 1001).await;
    let creds = r#""account_id":"test1","password":"test1""#;

    let (st, body) = req(addr, "POST", "/api/v1/client/2fa/setup", None, Some("20.0.0.1"), Some(&format!("{{{creds}}}"))).await;
    assert_eq!(st, 401);
    assert_eq!(body["code"], "login.2fa_required");
    let (_, _, pending) = repo.get_totp_state(1001).await.unwrap();
    assert!(pending.is_none(), "no pending secret may be planted without the current code");

    let (st, body) = req(
        addr, "POST", "/api/v1/client/change-password", None, Some("20.0.0.2"),
        Some(r#"{"account_id":"test1","old_password":"test1","new_password":"NewPass123"}"#),
    ).await;
    assert_eq!(st, 401);
    assert_eq!(body["code"], "login.2fa_required");

    let (st, body) = req(addr, "POST", "/api/v1/client/reset-pin", None, Some("20.0.0.3"), Some(&format!("{{{creds}}}"))).await;
    assert_eq!(st, 401);
    assert_eq!(body["code"], "login.2fa_required");

    // With the current code the same request is accepted.
    let code = totp_code(&secret, now_secs()).unwrap();
    let (st, _) = req(
        addr, "POST", "/api/v1/client/reset-pin", None, Some("20.0.0.4"),
        Some(&format!(r#"{{{creds},"totp_code":"{code}"}}"#)),
    ).await;
    assert_eq!(st, 200);

    // ...and that code cannot be replayed.
    let (st, body) = req(
        addr, "POST", "/api/v1/client/reset-pin", None, Some("20.0.0.5"),
        Some(&format!(r#"{{{creds},"totp_code":"{code}"}}"#)),
    ).await;
    assert_eq!(st, 401);
    assert_eq!(body["code"], "login.2fa_reused");
}

// ---- Items 3 & 6: every credential route counts failures; success never resets -

#[tokio::test]
async fn wrong_passwords_on_side_routes_ban_the_ip_and_success_does_not_reset() {
    let (engine, _repo) = make_engine(|c| c.security.max_auth_attempts_per_min = 3);
    let addr = serve_api(&engine).await;
    let ip = Some("30.0.0.1");
    let bad = r#"{"account_id":"test1","password":"nope","code":"000000","birth_date":"2000-01-01"}"#;

    let (st, body) = req(addr, "POST", "/api/v1/client/2fa/disable", None, ip, Some(bad)).await;
    assert_eq!(st, 401);
    assert_eq!(body["code"], "account.wrong_password");
    let (st, _) = req(addr, "POST", "/api/v1/client/profile/birthday", None, ip, Some(bad)).await;
    assert_eq!(st, 401);

    // A successful login in between must not wipe the two failures above.
    let (st, _) = req(addr, "POST", "/api/v1/client/login", None, ip, Some(r#"{"account_id":"test2","password":"test2"}"#)).await;
    assert_eq!(st, 200);

    let (st, _) = req(addr, "POST", "/api/v1/client/2fa/confirm", None, ip, Some(bad)).await;
    assert_eq!(st, 401, "third failure is still answered, then the ban applies");
    let (st, body) = req(addr, "POST", "/api/v1/client/2fa/disable", None, ip, Some(bad)).await;
    assert_eq!(st, 403);
    assert_eq!(body["code"], "account.blocked");

    // Unknown account and wrong password are indistinguishable on these routes.
    let other = Some("30.0.0.2");
    let (st_a, body_a) = req(addr, "POST", "/api/v1/client/reset-pin", None, other, Some(r#"{"account_id":"nosuchacct","password":"x"}"#)).await;
    let (st_b, body_b) = req(addr, "POST", "/api/v1/client/reset-pin", None, other, Some(r#"{"account_id":"test1","password":"x"}"#)).await;
    assert_eq!((st_a, &body_a), (st_b, &body_b));
}

// ---- Item 4: a client-supplied X-Forwarded-For prefix must not pick the IP -----

#[tokio::test]
async fn spoofed_forwarded_for_prefix_does_not_evade_the_ip_ban() {
    let (engine, _repo) = make_engine(|c| c.security.max_auth_attempts_per_min = 3);
    let addr = serve_api(&engine).await;
    let bad = r#"{"account_id":"test1","password":"nope"}"#;

    // The proxy appends the real peer (40.0.0.9); the attacker rotates the prefix.
    for i in 1..=3 {
        let xff = format!("1.2.3.{i}, 40.0.0.9");
        let (st, _) = req(addr, "POST", "/api/v1/client/login", None, Some(&xff), Some(bad)).await;
        assert_eq!(st, 401);
    }
    let (st, _) = req(addr, "POST", "/api/v1/client/login", None, Some("1.2.3.99, 40.0.0.9"), Some(bad)).await;
    assert_eq!(st, 429, "the real client address is banned regardless of the spoofed prefix");

    // Claiming to be loopback must not satisfy the staff IP guard either.
    let (st, body) = req(
        addr, "POST", "/api/v1/client/login", None, Some("127.0.0.1, 40.0.0.10"),
        Some(r#"{"account_id":"!gm","password":"gmpw"}"#),
    ).await;
    assert_eq!(st, 403);
    assert_eq!(body["message"], "Unauthorized Dev IP");
}

// ---- Item 7: staff credentials cannot be probed from outside the whitelist -----

#[tokio::test]
async fn staff_credentials_are_ip_guarded_on_self_service_routes() {
    let (engine, _repo) = make_engine(|_| {});
    let addr = serve_api(&engine).await;
    let (st, body) = req(
        addr, "POST", "/api/v1/client/email/send-verify", None, Some("50.0.0.1"),
        Some(r#"{"account_id":"!gm","password":"gmpw"}"#),
    ).await;
    assert_eq!(st, 403, "correct staff password from a non-whitelisted IP must not be confirmed");
    assert_eq!(body["message"], "Unauthorized Dev IP");
}

// ---- Item 5: emailed one-time codes are capped per token ----------------------

#[tokio::test]
async fn password_reset_code_is_burned_after_five_wrong_guesses() {
    let (engine, repo) = make_engine(|c| {
        // Keep the per-IP and per-account limits out of the way: this test is
        // about the token's own attempt cap.
        c.security.max_auth_attempts_per_min = 1000;
        c.security.max_auth_fails_per_account = 0;
    });
    let addr = serve_api(&engine).await;
    repo.create_player_account_ex("victim", "VictimPass1", Some("victim@example.com"), true, IpAddr::V4(Ipv4Addr::LOCALHOST))
        .await
        .unwrap();

    let (st, _) = req(addr, "POST", "/api/v1/client/forgot-password", None, Some("60.0.0.1"), Some(r#"{"identifier":"victim"}"#)).await;
    assert_eq!(st, 200);
    let real_code = engine
        .mailer
        .recent_outbox(5)
        .into_iter()
        .find(|m| m.purpose == "PASSWORD_RESET")
        .and_then(|m| m.code)
        .expect("dev outbox keeps the code when SMTP is disabled");

    let wrong = if real_code == "000000" { "111111" } else { "000000" };
    for i in 0..5 {
        let xff = format!("60.0.1.{i}");
        let (st, body) = req(
            addr, "POST", "/api/v1/client/reset-password", None, Some(&xff),
            Some(&format!(r#"{{"account_id":"victim","code":"{wrong}","new_password":"Attacker123"}}"#)),
        ).await;
        assert_eq!(st, 400);
        assert_eq!(body["code"], "token.invalid");
    }

    let (st, body) = req(
        addr, "POST", "/api/v1/client/reset-password", None, Some("60.0.2.1"),
        Some(&format!(r#"{{"account_id":"victim","code":"{real_code}","new_password":"Attacker123"}}"#)),
    ).await;
    assert_eq!(st, 400, "the right code is useless once the token is burned");
    assert_eq!(body["code"], "token.invalid");

    let (st, _) = req(addr, "POST", "/api/v1/client/login", None, Some("60.0.3.1"), Some(r#"{"account_id":"victim","password":"VictimPass1"}"#)).await;
    assert_eq!(st, 200, "the original password still works");
}

// ---- Item 8: a numeric account ID must never resolve to another serial --------

#[tokio::test]
async fn numeric_account_id_never_resolves_to_another_accounts_serial() {
    let (engine, repo) = make_engine(|_| {});
    let addr = serve_api(&engine).await;
    let victim_serial = repo
        .create_player_account_ex("victim", "VictimPass1", Some("victim@example.com"), true, IpAddr::V4(Ipv4Addr::LOCALHOST))
        .await
        .unwrap();
    // The attacker registers an account whose ID is the victim's serial.
    let attacker_id = victim_serial.to_string();
    let attacker_serial = repo
        .create_player_account_ex(&attacker_id, "AttackerPass1", None, true, IpAddr::V4(Ipv4Addr::LOCALHOST))
        .await
        .unwrap();
    assert_ne!(victim_serial, attacker_serial);

    let (st, login) = req(
        addr, "POST", "/api/v1/client/login", None, Some("70.0.0.1"),
        Some(&format!(r#"{{"account_id":"{attacker_id}","password":"AttackerPass1"}}"#)),
    ).await;
    assert_eq!(st, 200);
    let tok = login["session_token"].as_str().unwrap().to_owned();

    let (st, profile) = req(addr, "GET", "/api/v1/client/profile", Some(&tok), Some("70.0.0.1"), None).await;
    assert_eq!(st, 200);
    assert_eq!(profile["account_serial"], attacker_serial);
    assert!(profile["email"].is_null(), "the victim's email must not leak: {profile}");

    // Operator lookup: an exact account-ID match wins over a serial match.
    let resolved = repo.resolve_account(&attacker_id).await.unwrap().unwrap();
    assert_eq!(resolved.serial, attacker_serial);
    // Player-facing lookup never matches by serial or email.
    assert!(repo.find_account_by_id("victim@example.com").await.unwrap().is_none());
    assert!(repo.find_account_by_id(&attacker_serial.to_string()).await.unwrap().is_none());
}

// ---- Item 9: zone opcodes are ignored until a world has registered ------------

#[tokio::test]
async fn zone_opcodes_before_open_world_are_ignored() {
    let (engine, repo) = make_engine(|_| {});
    let listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
    let zone_addr = listener.local_addr().unwrap();
    tokio::spawn(serve_zone_listener(Arc::clone(&engine), listener));

    let stream = TcpStream::connect(zone_addr).await.unwrap();
    let (mut tx, mut rx) = Framed::new(stream, RfFrameCodec::new(65535)).split();

    // [1, 31] cash-DB credentials request, with no prior OpenWorld.
    tx.send(RfFrame::new(TYPE_ACCOUNT, acct_sub::CASHDB_SETTING_REQ, vec![0u8; 4])).await.unwrap();
    // [50, 110] ban request for test1 (serial 1001).
    let mut block = vec![0u8; 87];
    block[1..5].copy_from_slice(&999i32.to_le_bytes());
    block[83..87].copy_from_slice(&1001u32.to_le_bytes());
    tx.send(RfFrame::new(TYPE_CONTROL, ctrl_sub::USER_BLOCK_REQ, block)).await.unwrap();
    // [1, 19] UILock refresh with fail_cnt = 5 (would auto-ban).
    let mut refresh = vec![0u8; 14];
    refresh[0..4].copy_from_slice(&1002u32.to_le_bytes());
    refresh[4] = 5;
    tx.send(RfFrame::new(TYPE_ACCOUNT, acct_sub::UILOCK_REFRESH_REQ, refresh)).await.unwrap();

    // Only heartbeats may come back; never a [1, 32] or [50, 111] reply.
    let deadline = tokio::time::Instant::now() + Duration::from_millis(600);
    while let Ok(Some(Ok(frame))) = tokio::time::timeout_at(deadline, rx.next()).await {
        assert!(frame.is_keepalive(), "unexpected reply [{}, {}] to an unregistered connection", frame.type0, frame.type1);
    }
    assert!(repo.list_bans().await.unwrap().is_empty(), "no account may be banned");
}

#[tokio::test]
async fn zone_allowlist_defaults_to_loopback_and_empty_list_denies() {
    let (engine, _) = make_engine(|_| {});
    assert!(engine.firewall.is_zone_ip_allowed(Ipv4Addr::LOCALHOST));
    assert!(!engine.firewall.is_zone_ip_allowed(Ipv4Addr::new(10, 0, 0, 5)));
    assert!(!engine.firewall.is_zone_ip_allowed(Ipv4Addr::new(192, 168, 1, 5)));

    let (engine, _) = make_engine(|c| c.security.zone_allowed_cidrs = vec!["not-a-cidr".into()]);
    assert!(!engine.firewall.is_zone_ip_allowed(Ipv4Addr::LOCALHOST), "an unusable allowlist must deny, not allow all");
}

// ---- Item 10: [21, 1] JOIN respects the registration switch --------------------

#[tokio::test]
async fn tcp_join_respects_allow_public_registration() {
    let (engine, repo) = make_engine(|c| c.security.allow_public_registration = false);
    let listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
    let login_addr = listener.local_addr().unwrap();
    tokio::spawn(serve_login_listener(Arc::clone(&engine), listener));

    let stream = TcpStream::connect(login_addr).await.unwrap();
    let (mut tx, mut rx) = Framed::new(stream, RfFrameCodec::new(4096)).split();
    tx.send(RfFrame::new(21, 12, vec![])).await.unwrap();
    let key = loop {
        let f = rx.next().await.unwrap().unwrap();
        if (f.type0, f.type1) == (21, 13) {
            break CryptKey { plus: f.payload[0], xor: u16::from_le_bytes([f.payload[1], f.payload[2]]) };
        }
    };
    let mut payload = Vec::new();
    payload.extend_from_slice(&key.encrypt_field(&encode_plain_field("joiner")));
    payload.extend_from_slice(&key.encrypt_field(&encode_plain_field("JoinPass12")));
    tx.send(RfFrame::new(21, 1, payload)).await.unwrap();
    let ret = loop {
        let f = rx.next().await.unwrap().unwrap();
        if (f.type0, f.type1) == (21, 2) {
            break f.payload[0];
        }
    };
    assert_ne!(ret, 0, "JOIN must be refused while public registration is disabled");
    assert!(repo.find_account_by_id("joiner").await.unwrap().is_none());
}

// ---- Item 11: minimum password length; registration has its own bucket ---------

#[tokio::test]
async fn registration_enforces_password_length_and_hourly_allowance() {
    let (engine, _repo) = make_engine(|c| c.security.max_registrations_per_hour = 2);
    let addr = serve_api(&engine).await;
    let ip = Some("80.0.0.1");

    let (st, body) = req(addr, "POST", "/api/v1/client/register", None, ip, Some(r#"{"account_id":"shortpw","password":"abc"}"#)).await;
    assert_eq!(st, 400);
    assert_eq!(body["code"], "account.invalid_format");

    // The rejected attempt above used one of the two hourly slots.
    let (st, _) = req(addr, "POST", "/api/v1/client/register", None, ip, Some(r#"{"account_id":"reguser1","password":"GoodPass1"}"#)).await;
    assert_eq!(st, 201);
    let (st, body) = req(addr, "POST", "/api/v1/client/register", None, ip, Some(r#"{"account_id":"reguser2","password":"GoodPass1"}"#)).await;
    assert_eq!(st, 429, "a successful registration must not refill the allowance");
    assert_eq!(body["code"], "account.rate_limited");

    // Registering did not consume the login-failure budget of that address.
    let (st, _) = req(addr, "POST", "/api/v1/client/login", None, ip, Some(r#"{"account_id":"reguser1","password":"GoodPass1"}"#)).await;
    assert_eq!(st, 200);
}

// ---- Admin token is not accepted from the query string on REST routes ----------

#[tokio::test]
async fn admin_token_in_query_string_is_rejected_on_rest_routes() {
    let (engine, _repo) = make_engine(|_| {});
    let addr = serve_api(&engine).await;
    let (st, _) = req(addr, "GET", &format!("/api/v1/overview?token={ADMIN}"), None, None, None).await;
    assert_eq!(st, 401);
    let (st, _) = req(addr, "GET", "/api/v1/overview", Some(ADMIN), None, None).await;
    assert_eq!(st, 200);
}

// ---- Discord link codes prove ownership of the account's email -----------------

#[tokio::test]
async fn discord_link_requires_the_emailed_code() {
    let (engine, repo) = make_engine(|_| {});
    let addr = serve_api(&engine).await;
    repo.create_player_account_ex("linkme", "LinkPass12", Some("owner@example.com"), true, IpAddr::V4(Ipv4Addr::LOCALHOST))
        .await
        .unwrap();

    let (st, _) = req(addr, "POST", "/api/v1/accounts/link-code/request", None, None, Some(r#"{"account_id":"linkme"}"#)).await;
    assert_eq!(st, 401, "link-code routes are admin-only");
    let (st, _) = req(addr, "POST", "/api/v1/accounts/link-code/request", Some(ADMIN), None, Some(r#"{"account_id":"linkme"}"#)).await;
    assert_eq!(st, 200);
    let code = engine
        .mailer
        .recent_outbox(5)
        .into_iter()
        .find(|m| m.purpose == "DISCORD_LINK")
        .and_then(|m| m.code)
        .unwrap();

    let wrong = if code == "000000" { "111111" } else { "000000" };
    let (st, _) = req(addr, "POST", "/api/v1/accounts/link-code/confirm", Some(ADMIN), None, Some(&format!(r#"{{"account_id":"linkme","code":"{wrong}"}}"#))).await;
    assert_eq!(st, 400);
    let (st, body) = req(addr, "POST", "/api/v1/accounts/link-code/confirm", Some(ADMIN), None, Some(&format!(r#"{{"account_id":"linkme","code":"{code}"}}"#))).await;
    assert_eq!(st, 200);
    assert_eq!(body["account_id"], "linkme");
}

// ---- Item 15: an abandoned push-close session is reaped ------------------------

#[tokio::test]
async fn orphaned_closing_for_push_session_is_reaped() {
    use auth_core::engine::SessionPhase;
    let (engine, _repo) = make_engine(|_| {});
    let ip = IpAddr::V4(Ipv4Addr::new(10, 9, 9, 9));
    let (reply, _) = engine.handle_login(1, ip, "test2", "test2").await;
    assert_eq!(reply.payload[0], 0);

    let old = std::time::Instant::now()
        .checked_sub(Duration::from_secs(45))
        .expect("monotonic clock is older than 45 s");
    engine.sessions_by_serial.write().get_mut(&1002).unwrap().phase = SessionPhase::ClosingForPush {
        world_code: Some(0),
        started_at: old,
        pusher_ip: ip,
        waiter: None,
    };

    let reaper = auth_core::spawn_reaper(Arc::clone(&engine));
    tokio::time::sleep(Duration::from_millis(1500)).await;
    reaper.abort();
    assert!(
        !engine.sessions_by_serial.read().contains_key(&1002),
        "a ClosingForPush session nobody is waiting on must not block the account forever"
    );
    let (reply, _) = engine.handle_login(2, ip, "test2", "test2").await;
    assert_eq!(reply.payload[0], 0, "the account can sign in again");
}

// ---- Security Audit v2 Regressions ------------------------------------------

#[tokio::test]
async fn ipv6_xff_supported_and_rate_limited_per_address() {
    let (engine, repo) = make_engine(|cfg| {
        cfg.security.max_auth_attempts_per_min = 2;
    });
    repo.create_player_account_ex("loopbacku", "LoopPass12", None, true, IpAddr::V4(Ipv4Addr::LOCALHOST))
        .await
        .unwrap();
    let api = serve_api(&engine).await;

    // 1. Invalid X-Forwarded-For hop fails closed (400) instead of falling back to 127.0.0.1
    let (st, _) = req(
        api,
        "POST",
        "/api/v1/client/login",
        None,
        Some("not-an-ip"),
        Some(r#"{"account_id":"test1","password":"wrong"}"#),
    )
    .await;
    assert_eq!(st, 400);

    // 2. Native IPv6 in XFF succeeds for normal accounts and still enforces Dev-IP Guard for '!' staff
    let (st, _) = req(
        api,
        "POST",
        "/api/v1/client/login",
        None,
        Some("2001:db8::1"),
        Some(r#"{"account_id":"test1","password":"test1"}"#),
    )
    .await;
    assert_eq!(st, 200);

    let (st, body) = req(
        api,
        "POST",
        "/api/v1/client/login",
        None,
        Some("2001:db8::1"),
        Some(r#"{"account_id":"!gm","password":"gmpw"}"#),
    )
    .await;
    assert_eq!(st, 403);
    assert_eq!(body["code"], "login.devIpDenied");

    // 3. Wrong passwords from native IPv6 are rate-limited per IPv6 without affecting peers
    for _ in 0..2 {
        let (st, _) = req(
            api,
            "POST",
            "/api/v1/client/login",
            None,
            Some("2001:db8::99"),
            Some(r#"{"account_id":"test1","password":"wrong"}"#),
        )
        .await;
        assert_eq!(st, 401);
    }
    let (st, _) = req(
        api,
        "POST",
        "/api/v1/client/login",
        None,
        Some("2001:db8::99"),
        Some(r#"{"account_id":"test1","password":"test1"}"#),
    )
    .await;
    assert_eq!(st, 429);

    let (st, _) = req(
        api,
        "POST",
        "/api/v1/client/login",
        None,
        Some("2001:db8::98"),
        Some(r#"{"account_id":"test2","password":"test2"}"#),
    )
    .await;
    assert_eq!(st, 200);

    // 4. IPv4-mapped IPv6 in XFF is normalized to IPv4 and tracked per normalized IP
    let (st, _) = req(
        api,
        "POST",
        "/api/v1/client/login",
        None,
        Some("::ffff:198.51.100.7, ::ffff:127.0.0.1"),
        Some(r#"{"account_id":"test1","password":"wrong"}"#),
    )
    .await;
    assert_eq!(st, 401);

    let (st, _) = req(
        api,
        "POST",
        "/api/v1/client/login",
        None,
        Some("198.51.100.7"),
        Some(r#"{"account_id":"test1","password":"wrong"}"#),
    )
    .await;
    assert_eq!(st, 401);

    // 3rd attempt from normalized 198.51.100.7 is banned
    let (st, _) = req(
        api,
        "POST",
        "/api/v1/client/login",
        None,
        Some("::ffff:198.51.100.7"),
        Some(r#"{"account_id":"test1","password":"test1"}"#),
    )
    .await;
    assert_eq!(st, 429);

    // 5. ::1 in XFF maps to 127.0.0.1 and is allowed
    let (st, _) = req(
        api,
        "POST",
        "/api/v1/client/login",
        None,
        Some("::1"),
        Some(r#"{"account_id":"loopbacku","password":"LoopPass12"}"#),
    )
    .await;
    assert_eq!(st, 200);
}

#[tokio::test]
async fn two_fa_enforced_on_set_birthday_and_email_send_verify() {
    let (engine, repo) = make_engine(|_| {});
    let serial = repo
        .create_player_account_ex("twofauser", "PassWord123", Some("twofa@example.com"), true, IpAddr::V4(Ipv4Addr::LOCALHOST))
        .await
        .unwrap();
    let secret = auth_crypto::totp::generate_totp_secret();
    let enc = engine.encrypt_totp_secret(serial, &secret).unwrap();
    repo.enable_totp(serial, &enc, &[sha256_hex("BACKUP-01")]).await.unwrap();
    let api = serve_api(&engine).await;

    // Without totp_code, both endpoints must reject
    let (st, j) = req(
        api,
        "POST",
        "/api/v1/client/profile/birthday",
        None,
        None,
        Some(r#"{"account_id":"twofauser","password":"PassWord123","birth_date":"1995-05-05"}"#),
    )
    .await;
    assert_eq!(st, 401);
    assert_eq!(j["code"], "login.2fa_required");

    let (st, j) = req(
        api,
        "POST",
        "/api/v1/client/email/send-verify",
        None,
        None,
        Some(r#"{"account_id":"twofauser","password":"PassWord123"}"#),
    )
    .await;
    assert_eq!(st, 401);
    assert_eq!(j["code"], "login.2fa_required");

    // With valid totp_code (using backup code so step isn't consumed across the two calls)
    let (st, _) = req(
        api,
        "POST",
        "/api/v1/client/profile/birthday",
        None,
        None,
        Some(r#"{"account_id":"twofauser","password":"PassWord123","birth_date":"1995-05-05","totp_code":"BACKUP-01"}"#),
    )
    .await;
    assert_eq!(st, 200);

    let now = std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .unwrap()
        .as_secs();
    let code = totp_code(&secret, now).unwrap();
    let body = format!(
        r#"{{"account_id":"twofauser","password":"PassWord123","totp_code":"{code}"}}"#
    );
    let (st, _) = req(api, "POST", "/api/v1/client/email/send-verify", None, None, Some(&body)).await;
    assert_eq!(st, 200);
}

#[tokio::test]
async fn scoped_tokens_and_ws_ticket_origin_check() {
    let (engine, _repo) = make_engine(|cfg| {
        cfg.security.bot_bearer_token = "bot-scoped-token-123".into();
        cfg.security.metrics_bearer_token = "metrics-scoped-token-456".into();
    });
    let api = serve_api(&engine).await;

    // Bot token can read overview, cannot access admin-only logs/shutdown
    let (st, _) = req(api, "GET", "/api/v1/overview", Some("bot-scoped-token-123"), None, None).await;
    assert_eq!(st, 200);
    let (st, _) = req(api, "GET", "/api/v1/logs", Some("bot-scoped-token-123"), None, None).await;
    assert_eq!(st, 401);

    // /metrics requires metrics or admin token
    let (st, _) = req(api, "GET", "/metrics", None, None, None).await;
    assert_eq!(st, 401);
    let (st, _) = req(api, "GET", "/metrics", Some("bot-scoped-token-123"), None, None).await;
    assert_eq!(st, 401);
    let (st, _) = req(api, "GET", "/metrics", Some("metrics-scoped-token-456"), None, None).await;
    assert_eq!(st, 200);

    // Issue one-time WS ticket
    let (st, j) = req(api, "POST", "/api/v1/ws/ticket", Some(ADMIN), None, None).await;
    assert_eq!(st, 200);
    let ticket = j["ticket"].as_str().unwrap().to_owned();

    // Disallowed Origin is rejected with 403
    let mut s = TcpStream::connect(api).await.unwrap();
    let ws_bad_origin = format!(
        "GET /ws/v1/live?ticket={ticket} HTTP/1.1\r\nHost: 127.0.0.1\r\nOrigin: https://evil.example\r\nConnection: Upgrade\r\nUpgrade: websocket\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\n\r\n"
    );
    s.write_all(ws_bad_origin.as_bytes()).await.unwrap();
    let mut buf = [0u8; 256];
    let n = s.read(&mut buf).await.unwrap();
    let head = String::from_utf8_lossy(&buf[..n]);
    assert!(head.starts_with("HTTP/1.1 403"), "unexpected head: {head}");

    // Valid ticket + allowed Origin succeeds (101 Switching Protocols)
    let mut s2 = TcpStream::connect(api).await.unwrap();
    let ws_ok = format!(
        "GET /ws/v1/live?ticket={ticket} HTTP/1.1\r\nHost: 127.0.0.1\r\nOrigin: http://127.0.0.1:5175\r\nConnection: Upgrade\r\nUpgrade: websocket\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\n\r\n"
    );
    s2.write_all(ws_ok.as_bytes()).await.unwrap();
    let n2 = s2.read(&mut buf).await.unwrap();
    let head2 = String::from_utf8_lossy(&buf[..n2]);
    assert!(head2.starts_with("HTTP/1.1 101"), "unexpected head: {head2}");

    // Reusing the same one-time ticket fails (401)
    let mut s3 = TcpStream::connect(api).await.unwrap();
    s3.write_all(ws_ok.as_bytes()).await.unwrap();
    let n3 = s3.read(&mut buf).await.unwrap();
    let head3 = String::from_utf8_lossy(&buf[..n3]);
    assert!(head3.starts_with("HTTP/1.1 401"), "unexpected head: {head3}");
}

#[tokio::test]
async fn max_users_clamped_to_2532() {
    let (engine, _repo) = make_engine(|_| {});
    let api = serve_api(&engine).await;
    let (st, j) = req(
        api,
        "POST",
        "/api/v1/worlds/0/max-users",
        Some(ADMIN),
        None,
        Some(r#"{"max_users": 9999}"#),
    )
    .await;
    assert_eq!(st, 200);
    assert_eq!(j["max_users"], 2532);
}

#[tokio::test]
async fn persistent_totp_last_step_prevents_replay_across_engines() {
    let (engine1, repo) = make_engine(|_| {});
    repo.create_player_account_ex("replayu", "PassWord123", None, true, IpAddr::V4(Ipv4Addr::LOCALHOST))
        .await
        .unwrap();
    let api1 = serve_api(&engine1).await;

    let (st, setup_j) = req(
        api1,
        "POST",
        "/api/v1/client/2fa/setup",
        None,
        None,
        Some(r#"{"account_id":"replayu","password":"PassWord123"}"#),
    )
    .await;
    assert_eq!(st, 200);
    let secret = setup_j["secret"].as_str().unwrap().to_owned();
    let now = std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .unwrap()
        .as_secs();
    let code = totp_code(&secret, now).unwrap();

    let (st, _) = req(
        api1,
        "POST",
        "/api/v1/client/2fa/confirm",
        None,
        None,
        Some(&format!(
            r#"{{"account_id":"replayu","password":"PassWord123","code":"{code}"}}"#
        )),
    )
    .await;
    assert_eq!(st, 200);

    // Replaying the same code on a brand-new AuthEngine sharing the same repo must fail
    let mut cfg2 = engine1.config.read().clone();
    cfg2.security.api_bearer_token = ADMIN.into();
    let engine2 = AuthEngine::new(cfg2, Arc::clone(&repo) as Arc<dyn AuthRepository>);
    let api2 = serve_api(&engine2).await;
    let (st, j) = req(
        api2,
        "POST",
        "/api/v1/client/login",
        None,
        None,
        Some(&format!(
            r#"{{"account_id":"replayu","password":"PassWord123","totp_code":"{code}"}}"#
        )),
    )
    .await;
    assert_eq!(st, 401);
    assert_eq!(j["code"], "login.2fa_reused");
}

#[tokio::test]
async fn max_windows_per_hwid_enforces_cap_reconnect_logout_and_exemptions() {
    let (engine, repo) = make_engine(|cfg| {
        cfg.security.max_windows_per_hwid = 1;
        cfg.security.require_client_hwid = false;
        cfg.security.dev_hwid_exempt = true;
    });
    let ip = IpAddr::V4(Ipv4Addr::LOCALHOST);
    for id in ["winu1", "winu2", "winu3", "winu4"] {
        repo.create_player_account_ex(id, "PassWord123", None, true, ip)
            .await
            .unwrap();
    }
    let api = serve_api(&engine).await;
    let hwid_a = "a".repeat(64);
    let hwid_b = "b".repeat(64);

    // 1. max=1: first account succeeds, second account on same HWID is blocked (429).
    let (st, j1) = req(
        api,
        "POST",
        "/api/v1/client/login",
        None,
        None,
        Some(&format!(
            r#"{{"account_id":"winu1","password":"PassWord123","client_hwid_hash":"{hwid_a}"}}"#
        )),
    )
    .await;
    assert_eq!(st, 200, "first login on hwid_a failed: {j1}");
    let tok1 = j1["session_token"].as_str().unwrap().to_owned();

    let (st, j2) = req(
        api,
        "POST",
        "/api/v1/client/login",
        None,
        None,
        Some(&format!(
            r#"{{"account_id":"winu2","password":"PassWord123","client_hwid_hash":"{hwid_a}"}}"#
        )),
    )
    .await;
    assert_eq!(st, 429);
    assert_eq!(j2["code"], "login.maxWindowsReached");

    // 2. Masked HWID is exposed on /api/v1/sessions (never raw 64-hex hash).
    let (st, sess_json) = req(api, "GET", "/api/v1/sessions", Some(ADMIN), None, None).await;
    assert_eq!(st, 200);
    let sess_str = sess_json.to_string();
    assert!(!sess_str.contains(&hwid_a), "raw client HWID must never leak in sessions API");
    assert!(sess_str.contains("************aaaaaa"), "masked HWID missing: {sess_str}");

    // 3. Same-account reconnect on the same HWID is allowed.
    let (st, j1_re) = req(
        api,
        "POST",
        "/api/v1/client/login",
        None,
        None,
        Some(&format!(
            r#"{{"account_id":"winu1","password":"PassWord123","client_hwid_hash":"{hwid_a}"}}"#
        )),
    )
    .await;
    assert_eq!(st, 200, "same-account reconnect must succeed: {j1_re}");
    let tok1_re = j1_re["session_token"].as_str().unwrap().to_owned();
    let _ = tok1;

    // 4. Different HWID is isolated and allowed.
    let (st, j_other) = req(
        api,
        "POST",
        "/api/v1/client/login",
        None,
        None,
        Some(&format!(
            r#"{{"account_id":"winu2","password":"PassWord123","client_hwid_hash":"{hwid_b}"}}"#
        )),
    )
    .await;
    assert_eq!(st, 200, "different HWID must be allowed: {j_other}");

    // 5. After winu1 logs out, winu3 can use hwid_a.
    let mut s = TcpStream::connect(api).await.unwrap();
    let logout_req = format!(
        "POST /api/v1/client/logout HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\nAuthorization: Bearer {tok1_re}\r\nContent-Length: 0\r\n\r\n"
    );
    s.write_all(logout_req.as_bytes()).await.unwrap();
    let mut raw = Vec::new();
    s.read_to_end(&mut raw).await.unwrap();

    let (st, j3) = req(
        api,
        "POST",
        "/api/v1/client/login",
        None,
        None,
        Some(&format!(
            r#"{{"account_id":"winu3","password":"PassWord123","client_hwid_hash":"{hwid_a}"}}"#
        )),
    )
    .await;
    assert_eq!(st, 200, "after logout, slot on hwid_a must free up: {j3}");

    // 6. Malformed HWID rejected with 400 login.hwidRequired.
    let (st, j_bad) = req(
        api,
        "POST",
        "/api/v1/client/login",
        None,
        None,
        Some(r#"{"account_id":"winu1","password":"PassWord123","client_hwid_hash":"not-hex"}"#),
    )
    .await;
    assert_eq!(st, 400);
    assert_eq!(j_bad["code"], "login.hwidRequired");

    // 7. Admin-only GET/PUT /api/v1/firewall/window-limit updates policy live and rejects unauthenticated.
    let (st, _) = req(api, "GET", "/api/v1/firewall/window-limit", None, None, None).await;
    assert_eq!(st, 401);

    let (st, wl) = req(
        api,
        "PUT",
        "/api/v1/firewall/window-limit",
        Some(ADMIN),
        None,
        Some(r#"{"max_windows_per_hwid":2,"require_client_hwid":true,"dev_hwid_exempt":true}"#),
    )
    .await;
    assert_eq!(st, 200);
    assert_eq!(wl["max_windows_per_hwid"], 2);
    assert_eq!(wl["require_client_hwid"], true);

    // max=2: winu3 is already on hwid_a, so winu1 is allowed (2/2) and winu4 is blocked (429).
    let (st, _) = req(
        api,
        "POST",
        "/api/v1/client/login",
        None,
        None,
        Some(&format!(
            r#"{{"account_id":"winu1","password":"PassWord123","client_hwid_hash":"{hwid_a}"}}"#
        )),
    )
    .await;
    assert_eq!(st, 200);

    let (st, j4_block) = req(
        api,
        "POST",
        "/api/v1/client/login",
        None,
        None,
        Some(&format!(
            r#"{{"account_id":"winu4","password":"PassWord123","client_hwid_hash":"{hwid_a}"}}"#
        )),
    )
    .await;
    assert_eq!(st, 429, "3rd window must be blocked when max=2: {j4_block}");
    assert_eq!(j4_block["code"], "login.maxWindowsReached");

    // Missing HWID on HTTP rejected when require_client_hwid=true (403 login.hwidRequired).
    let (st, j_miss) = req(
        api,
        "POST",
        "/api/v1/client/login",
        None,
        None,
        Some(r#"{"account_id":"winu2","password":"PassWord123"}"#),
    )
    .await;
    assert_eq!(st, 403);
    assert_eq!(j_miss["code"], "login.hwidRequired");

    // Legacy TCP login returns ret_code=4 (NEVER 6) when require_client_hwid=true.
    let (tcp_denied, _) = engine.handle_login(99, ip, "winu2", "PassWord123").await;
    assert_eq!(tcp_denied.payload[0], 4);
    assert_ne!(tcp_denied.payload[0], 6);

    // Staff/GM ('!') is exempt from both window limit and HWID requirement.
    let (st, j_staff) = req(
        api,
        "POST",
        "/api/v1/client/login",
        None,
        None,
        Some(r#"{"account_id":"!gm","password":"gmpw"}"#),
    )
    .await;
    assert_eq!(st, 200, "staff account must be exempt: {j_staff}");

    // max=0 (unlimited): 3rd+ account on hwid_a succeeds even without hitting cap.
    let (st, _) = req(
        api,
        "PUT",
        "/api/v1/firewall/window-limit",
        Some(ADMIN),
        None,
        Some(r#"{"max_windows_per_hwid":0,"require_client_hwid":false,"dev_hwid_exempt":true}"#),
    )
    .await;
    assert_eq!(st, 200);
    let (st, j_unlim) = req(
        api,
        "POST",
        "/api/v1/client/login",
        None,
        None,
        Some(&format!(
            r#"{{"account_id":"winu4","password":"PassWord123","client_hwid_hash":"{hwid_a}"}}"#
        )),
    )
    .await;
    assert_eq!(st, 200, "max=0 must allow unlimited windows: {j_unlim}");
}
