use std::net::SocketAddr;
use std::sync::atomic::{AtomicUsize, Ordering};
use std::sync::Arc;
use std::time::Duration;

use auth_api::{build_router, build_router_with_shutdown};
use auth_config::{AuthServerConfig, WorldEntryConfig};
use auth_core::{serve_zone_listener, AuthEngine};
use auth_crypto::account_key::HASH_VERIFY;
use auth_crypto::ed25519_sign::verify_hex;
use auth_db::InMemoryAuthRepository;
use auth_proto::frame::{RfFrame, RfFrameCodec};
use auth_proto::zone_wire::{acct_sub, ctrl_sub, TYPE_ACCOUNT, TYPE_CONTROL};
use auth_proto::write_cstr;
use futures::{SinkExt, StreamExt};
use tokio::io::{AsyncReadExt, AsyncWriteExt};
use tokio::net::{TcpListener, TcpStream};
use tokio::sync::Notify;
use tokio_util::codec::Framed;

static TEST_SEQ: AtomicUsize = AtomicUsize::new(1);

fn make_api_test_engine() -> Arc<AuthEngine> {
    make_configured_api_test_engine(None)
}

fn make_configured_api_test_engine(config_path: Option<std::path::PathBuf>) -> Arc<AuthEngine> {
    let mut cfg = AuthServerConfig::default();
    let pid = std::process::id();
    let seq = TEST_SEQ.fetch_add(1, Ordering::Relaxed);
    cfg.security.api_bearer_token = "test-secret-token-123456".into();
    cfg.security.firewall_store_path = format!("{}/api_fw_{pid}_{seq}.json", std::env::temp_dir().display());
    cfg.security.audit_log_path = format!("{}/api_audit_{pid}_{seq}.jsonl", std::env::temp_dir().display());
    cfg.smtp.outbox_log_path = format!("{}/api_mail_{pid}_{seq}.jsonl", std::env::temp_dir().display());
    cfg.launcher_hub.remote_config_path = format!("{}/api_remote_{pid}_{seq}.json", std::env::temp_dir().display());
    cfg.launcher_hub.ed25519_secret_key_path = format!("{}/api_ed25519_{pid}_{seq}.key", std::env::temp_dir().display());
    cfg.worlds = vec![WorldEntryConfig {
        code: 0,
        name: "RF NOVUS".into(),
        db_ip: "127.0.0.1".into(),
        db_name: "RF_World".into(),
        world_type: 0,
        max_users: 2532,
        gate: None,
    }];
    if let Some(path) = &config_path {
        cfg.save_toml(path).unwrap();
        let raw = std::fs::read_to_string(path).unwrap();
        std::fs::write(path, format!("# operator comment\n{raw}")).unwrap();
    }
    let repo = Arc::new(InMemoryAuthRepository::new_with_dev_seed());
    AuthEngine::with_config_path(cfg, repo, config_path)
}

async fn http_req(
    addr: SocketAddr,
    method: &str,
    path: &str,
    bearer: Option<&str>,
    body: Option<&str>,
) -> (u16, String) {
    let mut s = TcpStream::connect(addr).await.unwrap();
    let payload = body.unwrap_or("");
    let auth_hdr = bearer
        .map(|t| format!("Authorization: Bearer {t}\r\n"))
        .unwrap_or_default();
    let req = format!(
        "{method} {path} HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n{auth_hdr}Content-Type: application/json\r\nContent-Length: {}\r\n\r\n{payload}",
        payload.len()
    );
    s.write_all(req.as_bytes()).await.unwrap();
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
    (status, body_part.to_owned())
}

#[tokio::test]
async fn add_world_persists_validates_and_routes_the_configured_gate() {
    let file = std::env::temp_dir().join(format!(
        "api_world_registry_{}_{}.toml",
        std::process::id(),
        TEST_SEQ.fetch_add(1, Ordering::Relaxed)
    ));
    let engine = make_configured_api_test_engine(Some(file.clone()));
    let api_listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
    let api_addr = api_listener.local_addr().unwrap();
    let app = build_router(Arc::clone(&engine));
    tokio::spawn(async move {
        axum::serve(api_listener, app.into_make_service_with_connect_info::<SocketAddr>())
            .await
            .unwrap();
    });
    let admin = Some("test-secret-token-123456");
    let body = r#"{"name":"RF ETHER","gate":"192.0.2.7:27880","db_name":"RF_World_Ether","db_ip":"127.0.0.1"}"#;
    assert_eq!(http_req(api_addr, "POST", "/api/v1/worlds", None, Some(body)).await.0, 401);
    let invalid = body.replace(":27880", ":0");
    assert_eq!(http_req(api_addr, "POST", "/api/v1/worlds", admin, Some(&invalid)).await.0, 400);

    let (first, second) = tokio::join!(
        http_req(api_addr, "POST", "/api/v1/worlds", admin, Some(body)),
        http_req(api_addr, "POST", "/api/v1/worlds", admin, Some(body)),
    );
    let mut statuses = [first.0, second.0];
    statuses.sort();
    assert_eq!(statuses, [201, 409]);
    let duplicate_name = body.replace("RF ETHER", " rf ether ").replace(":27880", ":27881");
    assert_eq!(http_req(api_addr, "POST", "/api/v1/worlds", admin, Some(&duplicate_name)).await.0, 409);
    let duplicate_gate = body.replace("RF ETHER", "RF RIFT");
    assert_eq!(http_req(api_addr, "POST", "/api/v1/worlds", admin, Some(&duplicate_gate)).await.0, 409);
    assert!(std::fs::read_to_string(&file).unwrap().starts_with("# operator comment\n"));
    let persisted = AuthServerConfig::load_toml(&file).unwrap();
    assert_eq!(persisted.worlds.len(), 2);
    assert_eq!(persisted.worlds[1].code, 1);
    assert_eq!(persisted.worlds[1].gate.unwrap().to_string(), "192.0.2.7:27880");
    assert!(!engine.world_snapshots()[1].open);

    let zone_listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
    let zone_addr = zone_listener.local_addr().unwrap();
    tokio::spawn(serve_zone_listener(Arc::clone(&engine), zone_listener));
    let socket = TcpStream::connect(zone_addr).await.unwrap();
    let mut zone = Framed::new(socket, RfFrameCodec::new(65535));
    let mut open_req = vec![0u8; 70];
    open_req[..33].copy_from_slice(&write_cstr::<33>("RF ETHER"));
    open_req[38..70].copy_from_slice(&HASH_VERIFY);
    zone.send(RfFrame::new(TYPE_ACCOUNT, acct_sub::OPEN_WORLD_REQ, open_req)).await.unwrap();
    let open = tokio::time::timeout(Duration::from_secs(2), zone.next()).await.unwrap().unwrap().unwrap();
    assert_eq!(open.type1, acct_sub::OPEN_WORLD_OK);
    assert_eq!(open.payload[0], 1);
    assert_eq!(auth_proto::read_cstr(&open.payload[1..33]), "RF_World_Ether");
    let mut start = vec![0u8; 50];
    start[..4].copy_from_slice(&[127, 0, 0, 1]);
    start[4..6].copy_from_slice(&27780_u16.to_le_bytes());
    zone.send(RfFrame::new(TYPE_ACCOUNT, acct_sub::START_WORLD_REQ, start)).await.unwrap();
    tokio::time::timeout(Duration::from_secs(2), async {
        while !engine.world_snapshots()[1].service {
            tokio::time::sleep(Duration::from_millis(5)).await;
        }
    }).await.unwrap();

    let (status, login) = http_req(
        api_addr, "POST", "/api/v1/client/login", None,
        Some(r#"{"account_id":"test1","password":"test1"}"#),
    ).await;
    assert_eq!(status, 200);
    let login: serde_json::Value = serde_json::from_str(&login).unwrap();
    assert_eq!(login["worlds"][0]["name"], "RF NOVUS");
    assert_eq!(login["worlds"][1]["name"], "RF ETHER");
    assert_eq!(login["worlds"][1]["service"], true);
    let token = login["session_token"].as_str().unwrap();
    let ack = async {
        while let Some(Ok(frame)) = zone.next().await {
            if frame.type0 == TYPE_ACCOUNT && frame.type1 == acct_sub::TRANS_ACCOUNT_INFORM {
                let mut reply = frame.payload[..8].to_vec();
                reply.push(0);
                zone.send(RfFrame::new(TYPE_ACCOUNT, acct_sub::TRANS_ACCOUNT_REPORT, reply))
                    .await.unwrap();
                break;
            }
        }
    };
    let ((status, endpoint), ()) = tokio::time::timeout(Duration::from_secs(5), async {
        tokio::join!(
            http_req(api_addr, "POST", "/api/v1/client/select-world", Some(token), Some(r#"{"world_code":1}"#)),
            ack,
        )
    }).await.unwrap();
    assert_eq!(status, 200, "{endpoint}");
    let endpoint: serde_json::Value = serde_json::from_str(&endpoint).unwrap();
    assert_eq!(endpoint["gate_ip"], "192.0.2.7");
    assert_eq!(endpoint["gate_port"], 27880);
    let external = std::fs::read_to_string(&file).unwrap().replace("RF_World_Ether", "RF_World_Changed");
    std::fs::write(&file, &external).unwrap();
    let new_world = body.replace("RF ETHER", "RF RIFT").replace(":27880", ":27881");
    assert_eq!(http_req(api_addr, "POST", "/api/v1/worlds", admin, Some(&new_world)).await.0, 409);
    assert_eq!(std::fs::read_to_string(&file).unwrap(), external);
    assert_eq!(engine.world_snapshots().len(), 2);
    std::fs::remove_file(file).unwrap();
}

#[tokio::test]
async fn api_launcher_hub_ed25519_auth_and_broadcast_e2e() {
    let engine = make_api_test_engine();

    let api_listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
    let api_addr = api_listener.local_addr().unwrap();
    let app = build_router(Arc::clone(&engine));
    tokio::spawn(async move {
        let _ = axum::serve(api_listener, app).await;
    });

    let zone_listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
    let zone_addr = zone_listener.local_addr().unwrap();
    tokio::spawn(serve_zone_listener(Arc::clone(&engine), zone_listener));

    // Connect a simulated ZoneServer to test live race counts & broadcast
    let z_stream = TcpStream::connect(zone_addr).await.unwrap();
    let (mut z_tx, mut z_rx) = Framed::new(z_stream, RfFrameCodec::new(65535)).split();
    let mut open_req = vec![0u8; 70];
    open_req[0..33].copy_from_slice(&write_cstr::<33>("RF NOVUS"));
    open_req[38..70].copy_from_slice(&HASH_VERIFY);
    z_tx.send(RfFrame::new(TYPE_ACCOUNT, acct_sub::OPEN_WORLD_REQ, open_req))
        .await
        .unwrap();
    let _ = z_rx.next().await.unwrap().unwrap();

    let mut num_rep = vec![0u8; 37];
    num_rep[8..12].copy_from_slice(&5u32.to_le_bytes());
    num_rep[12..16].copy_from_slice(&8u32.to_le_bytes());
    num_rep[16..20].copy_from_slice(&11u32.to_le_bytes());
    z_tx.send(RfFrame::new(TYPE_CONTROL, ctrl_sub::USER_NUM_REPORT, num_rep))
        .await
        .unwrap();
    tokio::time::sleep(Duration::from_millis(40)).await;

    // 1. Public /healthz & /launcher/race-online.json
    let (st, health_body) = http_req(api_addr, "GET", "/healthz", None, None).await;
    assert_eq!(st, 200);
    assert!(health_body.contains("\"status\":\"ok\""));

    let (st, race_body) = http_req(api_addr, "GET", "/launcher/race-online.json", None, None).await;
    assert_eq!(st, 200);
    let race: serde_json::Value = serde_json::from_str(&race_body).unwrap();
    assert_eq!(race["bellato"], 5);
    assert_eq!(race["cora"], 8);
    assert_eq!(race["accretia"], 11);

    // 2. Signed /launcher/remote.json + .sig Ed25519 verification
    let (st, remote_json) = http_req(api_addr, "GET", "/launcher/remote.json", None, None).await;
    assert_eq!(st, 200);
    let (st, remote_sig) = http_req(api_addr, "GET", "/launcher/remote.json.sig", None, None).await;
    assert_eq!(st, 200);
    let pk_hex = engine.launcher_hub.read().public_key_hex.clone();
    assert!(verify_hex(remote_json.as_bytes(), remote_sig.trim(), &pk_hex).is_ok());

    // 3. Protected endpoint requires Bearer token
    let (st, _) = http_req(api_addr, "GET", "/api/v1/overview", None, None).await;
    assert_eq!(st, 401);
    let (st, ov_body) = http_req(
        api_addr,
        "GET",
        "/api/v1/overview",
        Some("test-secret-token-123456"),
        None,
    )
    .await;
    assert_eq!(st, 200);
    assert!(ov_body.contains("\"connected_worlds\":1"));

    // 4. Broadcast sends [50, 5] WorldMsgInform to connected ZoneServer
    let (st, _) = http_req(
        api_addr,
        "POST",
        "/api/v1/worlds/broadcast",
        Some("test-secret-token-123456"),
        Some(r#"{"world_code":0,"message":"Maintenance in 5m"}"#),
    )
    .await;
    assert_eq!(st, 200);

    let broadcast_frame = loop {
        let f = tokio::time::timeout(Duration::from_secs(3), z_rx.next())
            .await
            .unwrap()
            .unwrap()
            .unwrap();
        if !f.is_keepalive() {
            break f;
        }
    };
    assert_eq!((broadcast_frame.type0, broadcast_frame.type1), (TYPE_CONTROL, ctrl_sub::WORLD_MSG_INFORM));
    assert_eq!(broadcast_frame.payload.len(), 1283);

    // 5. Kick active session via API
    let (res, _) = engine
        .handle_login(77, std::net::IpAddr::V4(std::net::Ipv4Addr::LOCALHOST), "test1", "test1")
        .await;
    assert_eq!(res.payload[0], 0);
    let (st, _) = http_req(
        api_addr,
        "POST",
        "/api/v1/sessions/1001/kick",
        Some("test-secret-token-123456"),
        None,
    )
    .await;
    assert_eq!(st, 200);
    assert!(!engine.sessions_by_serial.read().contains_key(&1001));
}

#[tokio::test]
async fn api_server_shutdown_triggers_notify() {
    let engine = make_api_test_engine();
    let shutdown = Arc::new(Notify::new());

    let api_listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
    let api_addr = api_listener.local_addr().unwrap();
    let app = build_router_with_shutdown(Arc::clone(&engine), Arc::clone(&shutdown));
    tokio::spawn(async move {
        let _ = axum::serve(api_listener, app).await;
    });

    // Unauthorized request must be rejected with 401
    let (st, _) = http_req(api_addr, "POST", "/api/v1/server/shutdown", None, None).await;
    assert_eq!(st, 401);

    // Authorized shutdown request returns 200 OK and triggers the Notify
    let (st, body) = http_req(
        api_addr,
        "POST",
        "/api/v1/server/shutdown",
        Some("test-secret-token-123456"),
        None,
    )
    .await;
    assert_eq!(st, 200);
    let parsed: serde_json::Value = serde_json::from_str(&body).unwrap();
    assert_eq!(parsed["ok"], true);
    assert_eq!(parsed["shutting_down"], true);

    tokio::time::timeout(Duration::from_secs(1), shutdown.notified())
        .await
        .expect("shutdown Notify should be triggered by POST /api/v1/server/shutdown");

    let recent = engine.recent_logs(20);
    assert!(
        recent.iter().any(|l| l.category == "SERVER_SHUTDOWN_API"),
        "expected SERVER_SHUTDOWN_API audit entry in recent logs"
    );
}

#[tokio::test]
async fn api_client_login_select_world_and_billing_e2e() {
    let engine = make_api_test_engine();

    let api_listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
    let api_addr = api_listener.local_addr().unwrap();
    let app = build_router(Arc::clone(&engine));
    tokio::spawn(async move {
        let _ = axum::serve(
            api_listener,
            app.into_make_service_with_connect_info::<SocketAddr>(),
        )
        .await;
    });

    let zone_listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
    let zone_addr = zone_listener.local_addr().unwrap();
    tokio::spawn(serve_zone_listener(Arc::clone(&engine), zone_listener));

    // Simulate ZoneServer registration
    let z_stream = TcpStream::connect(zone_addr).await.unwrap();
    let (mut z_tx, mut z_rx) = Framed::new(z_stream, RfFrameCodec::new(65535)).split();
    let mut open_req = vec![0u8; 70];
    open_req[0..33].copy_from_slice(&write_cstr::<33>("RF NOVUS"));
    open_req[38..70].copy_from_slice(&HASH_VERIFY);
    z_tx.send(RfFrame::new(TYPE_ACCOUNT, acct_sub::OPEN_WORLD_REQ, open_req))
        .await
        .unwrap();
    let _ = z_rx.next().await.unwrap().unwrap();
    let mut start_req = vec![0u8; 50];
    start_req[0..4].copy_from_slice(&[127, 0, 0, 1]);
    start_req[4..6].copy_from_slice(&27780u16.to_le_bytes());
    z_tx.send(RfFrame::new(TYPE_ACCOUNT, acct_sub::START_WORLD_REQ, start_req))
        .await
        .unwrap();
    let _ = z_rx.next().await.unwrap().unwrap();
    tokio::time::sleep(Duration::from_millis(40)).await;

    // 1. Wrong password returns 401 login.wrongPassword
    let (st, err_body) = http_req(
        api_addr,
        "POST",
        "/api/v1/client/login",
        None,
        Some(r#"{"account_id":"test1","password":"wrong"}"#),
    )
    .await;
    assert_eq!(st, 401);
    assert!(err_body.contains("login.wrongPassword"));

    // 2. Valid login returns session_token and worlds
    let (st, login_body) = http_req(
        api_addr,
        "POST",
        "/api/v1/client/login",
        None,
        Some(r#"{"account_id":"test1","password":"test1"}"#),
    )
    .await;
    assert_eq!(st, 200);
    let login_json: serde_json::Value = serde_json::from_str(&login_body).unwrap();
    let sess_tok = login_json["session_token"].as_str().unwrap().to_owned();
    assert_eq!(login_json["account_serial"], 1001);
    assert_eq!(login_json["worlds"].as_array().unwrap().len(), 1);

    // 3. Select world -> ZoneServer receives [1, 8] -> we ack [1, 9] -> HTTP returns gate + master_keys
    let z_ack_task = tokio::spawn(async move {
        while let Some(Ok(frame)) = z_rx.next().await {
            if (frame.type0, frame.type1) == (TYPE_ACCOUNT, acct_sub::TRANS_ACCOUNT_INFORM) {
                let gid_bytes = &frame.payload[0..8];
                let mut rep = Vec::with_capacity(9);
                rep.extend_from_slice(gid_bytes);
                rep.push(0);
                z_tx.send(RfFrame::new(TYPE_ACCOUNT, acct_sub::TRANS_ACCOUNT_REPORT, rep))
                    .await
                    .unwrap();
                let mut dw_key = [0u32; 4];
                for (i, k) in dw_key.iter_mut().enumerate() {
                    *k = u32::from_le_bytes(frame.payload[8 + i * 4..12 + i * 4].try_into().unwrap());
                }
                return (frame.payload.len(), dw_key);
            }
        }
        (0, [0u32; 4])
    });

    let (st, sel_body) = http_req(
        api_addr,
        "POST",
        "/api/v1/client/select-world",
        Some(&sess_tok),
        Some(r#"{"world_code":0}"#),
    )
    .await;
    assert_eq!(st, 200);
    let sel_json: serde_json::Value = serde_json::from_str(&sel_body).unwrap();
    assert_eq!(sel_json["gate_ip"], "127.0.0.1");
    assert_eq!(sel_json["gate_port"], 27780);
    let http_keys: Vec<u32> = sel_json["master_keys"]
        .as_array()
        .unwrap()
        .iter()
        .map(|v| v.as_u64().unwrap() as u32)
        .collect();
    assert_eq!(http_keys.len(), 4);
    let (inform_len, zone_dw_key) = z_ack_task.await.unwrap();
    assert_eq!(inform_len, 216);
    // The ZoneServer was sent calc_code_key(raw); the client must receive the same raw keys.
    let raw: [u32; 4] = http_keys.try_into().unwrap();
    assert_eq!(auth_crypto::code_key::calc_code_key(&raw), zone_dw_key);

    // 4. Billing wallet topup, idempotency, spend, and insufficient funds rejection
    let admin = Some("test-secret-token-123456");
    let (st, w1) = http_req(
        api_addr,
        "POST",
        "/api/v1/billing/1001/wallet",
        admin,
        Some(r#"{"tx_type":"TOPUP","delta":1000,"reference_id":"inv-001"}"#),
    )
    .await;
    assert_eq!(st, 200);
    let w1_j: serde_json::Value = serde_json::from_str(&w1).unwrap();
    assert_eq!(w1_j["cash_balance"], 6000);

    // Idempotent replay of same reference_id must keep balance at 6000
    let (st, w_dup) = http_req(
        api_addr,
        "POST",
        "/api/v1/billing/1001/wallet",
        admin,
        Some(r#"{"tx_type":"TOPUP","delta":1000,"reference_id":"inv-001"}"#),
    )
    .await;
    assert_eq!(st, 200);
    let w_dup_j: serde_json::Value = serde_json::from_str(&w_dup).unwrap();
    assert_eq!(w_dup_j["cash_balance"], 6000);

    // Overspend rejected with 400
    let (st, _) = http_req(
        api_addr,
        "POST",
        "/api/v1/billing/1001/wallet",
        admin,
        Some(r#"{"tx_type":"PURCHASE","delta":-999999}"#),
    )
    .await;
    assert_eq!(st, 400);

    // Activate premium 30 days
    let (st, prem) = http_req(
        api_addr,
        "POST",
        "/api/v1/billing/1001/premium",
        admin,
        Some(r#"{"days":30}"#),
    )
    .await;
    assert_eq!(st, 200);
    let prem_j: serde_json::Value = serde_json::from_str(&prem).unwrap();
    assert_eq!(prem_j["billing_type"], 2);
}

#[tokio::test]
async fn api_self_service_resolve_and_history_e2e() {
    let engine = make_api_test_engine();
    let api_listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
    let api_addr = api_listener.local_addr().unwrap();
    let app = build_router(Arc::clone(&engine));
    tokio::spawn(async move {
        let _ = axum::serve(
            api_listener,
            app.into_make_service_with_connect_info::<SocketAddr>(),
        )
        .await;
    });

    // 1. Public registration
    let (st, reg_body) = http_req(
        api_addr,
        "POST",
        "/api/v1/client/register",
        None,
        Some(r#"{"account_id":"newplayer1","password":"initialPassword99!","email":"np@example.com"}"#),
    )
    .await;
    assert_eq!(st, 201);
    let reg_j: serde_json::Value = serde_json::from_str(&reg_body).unwrap();
    assert_eq!(reg_j["account_id"], "newplayer1");
    let serial = reg_j["serial"].as_u64().unwrap();

    // Duplicate registration rejected with 409 account.exists
    let (st, dup_body) = http_req(
        api_addr,
        "POST",
        "/api/v1/client/register",
        None,
        Some(r#"{"account_id":"newplayer1","password":"initialPassword99!"}"#),
    )
    .await;
    assert_eq!(st, 409);
    assert!(dup_body.contains("account.exists"));

    // 2. Self-service password change (wrong old password rejected)
    let (st, bad_pw) = http_req(
        api_addr,
        "POST",
        "/api/v1/client/change-password",
        None,
        Some(r#"{"account_id":"newplayer1","old_password":"wrong","new_password":"updatedPassword123!"}"#),
    )
    .await;
    assert_eq!(st, 400);
    assert!(bad_pw.contains("account.wrong_password"));

    let (st, ok_pw) = http_req(
        api_addr,
        "POST",
        "/api/v1/client/change-password",
        None,
        Some(r#"{"account_id":"newplayer1","old_password":"initialPassword99!","new_password":"updatedPassword123!"}"#),
    )
    .await;
    assert_eq!(st, 200);
    assert!(ok_pw.contains("\"ok\":true"));

    // 3. Login with new password & fetch /api/v1/client/profile
    let (st, login_body) = http_req(
        api_addr,
        "POST",
        "/api/v1/client/login",
        None,
        Some(r#"{"account_id":"newplayer1","password":"updatedPassword123!"}"#),
    )
    .await;
    assert_eq!(st, 200);
    let login_j: serde_json::Value = serde_json::from_str(&login_body).unwrap();
    let sess_tok = login_j["session_token"].as_str().unwrap();

    let (st, prof_body) = http_req(api_addr, "GET", "/api/v1/client/profile", Some(sess_tok), None).await;
    assert_eq!(st, 200);
    let prof_j: serde_json::Value = serde_json::from_str(&prof_body).unwrap();
    assert_eq!(prof_j["account_serial"], serial);
    assert_eq!(prof_j["cash_balance"], 0);

    // 4. Protected resolve + history endpoints
    let admin = Some("test-secret-token-123456");
    let (st, res_body) = http_req(api_addr, "GET", "/api/v1/accounts/resolve?q=newplayer1", admin, None).await;
    assert_eq!(st, 200);
    let res_j: serde_json::Value = serde_json::from_str(&res_body).unwrap();
    assert_eq!(res_j["serial"], serial);

    for ep in [
        "/api/v1/history/sessions",
        "/api/v1/history/bans",
        "/api/v1/history/push-closes",
        "/api/v1/history/population",
    ] {
        let (st, _) = http_req(api_addr, "GET", ep, admin, None).await;
        assert_eq!(st, 200, "endpoint {ep} should return 200");
    }
}

#[tokio::test]
async fn api_wave2_ban_kick_db_blocks_reset_pin_metrics_patches_announce_e2e() {
    let engine = make_api_test_engine();

    let api_listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
    let api_addr = api_listener.local_addr().unwrap();
    let app = build_router(Arc::clone(&engine));
    tokio::spawn(async move {
        let _ = axum::serve(
            api_listener,
            app.into_make_service_with_connect_info::<SocketAddr>(),
        )
        .await;
    });

    let zone_listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
    let zone_addr = zone_listener.local_addr().unwrap();
    tokio::spawn(serve_zone_listener(Arc::clone(&engine), zone_listener));

    // Connect simulated ZoneServer for world announce & race metrics
    let z_stream = TcpStream::connect(zone_addr).await.unwrap();
    let (mut z_tx, mut z_rx) = Framed::new(z_stream, RfFrameCodec::new(65535)).split();
    let mut open_req = vec![0u8; 70];
    open_req[0..33].copy_from_slice(&write_cstr::<33>("RF NOVUS"));
    open_req[38..70].copy_from_slice(&HASH_VERIFY);
    z_tx.send(RfFrame::new(TYPE_ACCOUNT, acct_sub::OPEN_WORLD_REQ, open_req))
        .await
        .unwrap();
    let _ = z_rx.next().await.unwrap().unwrap();

    let mut num_rep = vec![0u8; 37];
    num_rep[8..12].copy_from_slice(&3u32.to_le_bytes());
    num_rep[12..16].copy_from_slice(&4u32.to_le_bytes());
    num_rep[16..20].copy_from_slice(&5u32.to_le_bytes());
    z_tx.send(RfFrame::new(TYPE_CONTROL, ctrl_sub::USER_NUM_REPORT, num_rep))
        .await
        .unwrap();
    tokio::time::sleep(Duration::from_millis(40)).await;

    let admin = Some("test-secret-token-123456");

    // 1. Instant Ban Enforcement: login session active -> POST /api/v1/accounts/1001/ban (kind=0) kicks immediately
    let (res, _) = engine
        .handle_login(88, std::net::IpAddr::V4(std::net::Ipv4Addr::LOCALHOST), "test1", "test1")
        .await;
    assert_eq!(res.payload[0], 0);
    assert!(engine.sessions_by_serial.read().contains_key(&1001));

    let (st, ban_body) = http_req(
        api_addr,
        "POST",
        "/api/v1/accounts/1001/ban",
        admin,
        Some(r#"{"period_hours":24,"kind":0,"reason":"E2E ban test","writer":"Tester"}"#),
    )
    .await;
    assert_eq!(st, 200);
    let ban_j: serde_json::Value = serde_json::from_str(&ban_body).unwrap();
    assert_eq!(ban_j["ok"], true);
    assert_eq!(ban_j["kicked"], true);
    assert!(!engine.sessions_by_serial.read().contains_key(&1001));

    // Verify ACCOUNT_BANNED audit event was emitted
    let mut rx = engine.events.subscribe();
    let (st, _) = http_req(
        api_addr,
        "POST",
        "/api/v1/accounts/1001/ban",
        admin,
        Some(r#"{"period_hours":1,"kind":1,"reason":"Chat mute","writer":"Tester"}"#),
    )
    .await;
    assert_eq!(st, 200);
    let mut saw_account_banned = false;
    for _ in 0..5 {
        if let Ok(Ok(auth_core::events::LivePushEvent::Audit(ev))) =
            tokio::time::timeout(Duration::from_millis(200), rx.recv()).await
        {
            if ev.kind == "ACCOUNT_BANNED" {
                saw_account_banned = true;
                break;
            }
        }
    }
    assert!(saw_account_banned, "expected ACCOUNT_BANNED audit event");

    // 2. Persistent ip_blocklist CRUD (/api/v1/firewall/db-blocks)
    let (st, add_blk) = http_req(
        api_addr,
        "POST",
        "/api/v1/firewall/db-blocks",
        admin,
        Some(r#"{"ip_cidr":"203.0.113.0/24","reason":"DDoS","expires_hours":12}"#),
    )
    .await;
    assert_eq!(st, 200);
    let blk_j: serde_json::Value = serde_json::from_str(&add_blk).unwrap();
    assert_eq!(blk_j["ip_cidr"], "203.0.113.0/24");
    assert!(engine
        .repo
        .is_db_ip_blocked(std::net::IpAddr::V4(std::net::Ipv4Addr::new(203, 0, 113, 42)))
        .await
        .unwrap());

    let (st, list_blk) = http_req(api_addr, "GET", "/api/v1/firewall/db-blocks", admin, None).await;
    assert_eq!(st, 200);
    let list_j: serde_json::Value = serde_json::from_str(&list_blk).unwrap();
    assert_eq!(list_j.as_array().unwrap().len(), 1);

    let (st, del_blk) = http_req(
        api_addr,
        "DELETE",
        "/api/v1/firewall/db-blocks",
        admin,
        Some(r#"{"ip_cidr":"203.0.113.0/24"}"#),
    )
    .await;
    assert_eq!(st, 200);
    let del_j: serde_json::Value = serde_json::from_str(&del_blk).unwrap();
    assert_eq!(del_j["removed"], true);
    assert!(!engine
        .repo
        .is_db_ip_blocked(std::net::IpAddr::V4(std::net::Ipv4Addr::new(203, 0, 113, 42)))
        .await
        .unwrap());

    // 3. Self-service Fireguard PIN reset (POST /api/v1/client/reset-pin)
    let _ = engine.repo.uilock_init(1001, "1234", 1, "pet").await.unwrap();
    let _ = engine.repo.uilock_refresh(1001, 3, 2).await.unwrap();

    let (st, bad_pin) = http_req(
        api_addr,
        "POST",
        "/api/v1/client/reset-pin",
        None,
        Some(r#"{"account_id":"test1","password":"wrong"}"#),
    )
    .await;
    assert_eq!(st, 400);
    assert!(bad_pin.contains("account.wrong_password"));

    let (st, ok_pin) = http_req(
        api_addr,
        "POST",
        "/api/v1/client/reset-pin",
        None,
        Some(r#"{"account_id":"test1","password":"test1"}"#),
    )
    .await;
    assert_eq!(st, 200);
    assert!(ok_pin.contains("\"ok\":true"));

    // Unban 1001 so we can verify authenticate() sees uilock == 0
    engine.repo.unban_account(1001).await.unwrap();
    let auth_out = engine
        .repo
        .authenticate("test1", "test1", std::net::IpAddr::V4(std::net::Ipv4Addr::LOCALHOST))
        .await
        .unwrap();
    match auth_out {
        auth_db::AuthOutcome::Success(acc) => {
            assert_eq!(acc.uilock, 0);
            assert_eq!(acc.uilock_pw, "");
            assert_eq!(acc.uilock_failcnt, 0);
            assert_eq!(acc.uilock_find_pass_fail_cnt, 0);
        }
        other => panic!("expected Success, got {other:?}"),
    }

    // 4. Prometheus /metrics
    let metrics_tok = engine.config.read().security.api_bearer_token.clone();
    let (st, metrics_body) = http_req(api_addr, "GET", "/metrics", Some(&metrics_tok), None).await;
    assert_eq!(st, 200);
    for needle in [
        "synaptix_online_players 12",
        "synaptix_race_players{race=\"bellato\"} 3",
        "synaptix_race_players{race=\"cora\"} 4",
        "synaptix_race_players{race=\"accretia\"} 5",
        "synaptix_login_attempts_total ",
        "synaptix_firewall_rejected_total ",
        "synaptix_uptime_seconds ",
        "synaptix_db_healthy 1",
    ] {
        assert!(
            metrics_body.contains(needle),
            "metrics output missing '{needle}':\n{metrics_body}"
        );
    }

    // 5. /patches/* traversal rejection
    for bad in [
        "/patches/../authserver.toml",
        "/patches/sub/../../Cargo.toml",
        "/patches/..\\authserver.toml",
    ] {
        let (st, _) = http_req(api_addr, "GET", bad, None, None).await;
        assert!(st == 403 || st == 400 || st == 404, "unexpected status {st} for {bad}");
        assert_ne!(st, 200, "traversal path {bad} must never return 200");
    }

    // 6. POST /api/v1/worlds/0/announce alias
    let (st, ann_body) = http_req(
        api_addr,
        "POST",
        "/api/v1/worlds/0/announce",
        admin,
        Some(r#"{"message":"Server event starting"}"#),
    )
    .await;
    assert_eq!(st, 200);
    let ann_j: serde_json::Value = serde_json::from_str(&ann_body).unwrap();
    assert_eq!(ann_j["sent_to"], 1);

    let frame = loop {
        let f = tokio::time::timeout(Duration::from_secs(3), z_rx.next())
            .await
            .unwrap()
            .unwrap()
            .unwrap();
        if !f.is_keepalive() {
            break f;
        }
    };
    assert_eq!((frame.type0, frame.type1), (TYPE_CONTROL, ctrl_sub::WORLD_MSG_INFORM));
}

#[tokio::test]
async fn api_wave3_identity_email_forgot_2fa_e2e() {
    let engine = make_api_test_engine();
    let api_listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
    let api_addr = api_listener.local_addr().unwrap();
    let app = build_router(Arc::clone(&engine));
    tokio::spawn(async move {
        let _ = axum::serve(
            api_listener,
            app.into_make_service_with_connect_info::<SocketAddr>(),
        )
        .await;
    });
    let admin = Some("test-secret-token-123456");

    // 1. Register with email + birthday
    let (st, _) = http_req(
        api_addr,
        "POST",
        "/api/v1/client/register",
        None,
        Some(r#"{"account_id":"wave3user","password":"Wave3Pass!1","email":"w3@synaptix.local","birth_date":"1998-04-20"}"#),
    )
    .await;
    assert_eq!(st, 201);

    let (st, res_body) = http_req(
        api_addr,
        "GET",
        "/api/v1/accounts/resolve?q=wave3user",
        admin,
        None,
    )
    .await;
    assert_eq!(st, 200);
    let res_j: serde_json::Value = serde_json::from_str(&res_body).unwrap();
    assert_eq!(res_j["birth_date"], "1998-04-20");
    assert_eq!(res_j["email_verified"], false);
    assert_eq!(res_j["totp_enabled"], false);

    // 2. Verify email using OTP from /api/v1/mail/outbox
    let (st, outbox_body) = http_req(api_addr, "GET", "/api/v1/mail/outbox?limit=10", admin, None).await;
    assert_eq!(st, 200);
    let outbox_j: Vec<serde_json::Value> = serde_json::from_str(&outbox_body).unwrap();
    let verify_otp = outbox_j
        .iter()
        .find(|e| e["purpose"] == "EMAIL_VERIFY" && e["account_id"] == "wave3user")
        .unwrap()["code"]
        .as_str()
        .unwrap()
        .to_owned();

    let (st, ver_body) = http_req(
        api_addr,
        "POST",
        "/api/v1/client/email/verify",
        None,
        Some(&format!(r#"{{"account_id":"wave3user","code":"{verify_otp}"}}"#)),
    )
    .await;
    assert_eq!(st, 200);
    assert!(ver_body.contains(r#""email_verified":true"#));

    // 3. Forgot password + Reset password
    let (st, _) = http_req(
        api_addr,
        "POST",
        "/api/v1/client/forgot-password",
        None,
        Some(r#"{"identifier":"wave3user","birth_date":"1998-04-20"}"#),
    )
    .await;
    assert_eq!(st, 200);

    let (_, outbox_body) = http_req(api_addr, "GET", "/api/v1/mail/outbox?limit=10", admin, None).await;
    let outbox_j: Vec<serde_json::Value> = serde_json::from_str(&outbox_body).unwrap();
    let reset_otp = outbox_j
        .iter()
        .find(|e| e["purpose"] == "PASSWORD_RESET" && e["account_id"] == "wave3user")
        .unwrap()["code"]
        .as_str()
        .unwrap()
        .to_owned();

    let (st, _) = http_req(
        api_addr,
        "POST",
        "/api/v1/client/reset-password",
        None,
        Some(&format!(
            r#"{{"account_id":"wave3user","code":"{reset_otp}","new_password":"Wave3Pass!2"}}"#
        )),
    )
    .await;
    assert_eq!(st, 200);

    // 4. Setup & Confirm TOTP 2FA + Login with 2FA & Backup Code
    let (st, setup_body) = http_req(
        api_addr,
        "POST",
        "/api/v1/client/2fa/setup",
        None,
        Some(r#"{"account_id":"wave3user","password":"Wave3Pass!2"}"#),
    )
    .await;
    assert_eq!(st, 200);
    let setup_j: serde_json::Value = serde_json::from_str(&setup_body).unwrap();
    let secret = setup_j["secret"].as_str().unwrap();
    let now_secs = std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .unwrap()
        .as_secs();
    let totp = auth_crypto::totp::totp_code(secret, now_secs).unwrap();

    let (st, conf_body) = http_req(
        api_addr,
        "POST",
        "/api/v1/client/2fa/confirm",
        None,
        Some(&format!(
            r#"{{"account_id":"wave3user","password":"Wave3Pass!2","code":"{totp}"}}"#
        )),
    )
    .await;
    assert_eq!(st, 200);
    let conf_j: serde_json::Value = serde_json::from_str(&conf_body).unwrap();
    let backup0 = conf_j["backup_codes"][0].as_str().unwrap().to_owned();

    // Login without 2FA must return 401 login.2fa_required
    let (st, need2fa) = http_req(
        api_addr,
        "POST",
        "/api/v1/client/login",
        None,
        Some(r#"{"account_id":"wave3user","password":"Wave3Pass!2"}"#),
    )
    .await;
    assert_eq!(st, 401);
    assert!(need2fa.contains("login.2fa_required"));

    // Login with backup code succeeds once, fails on reuse
    let (st, _) = http_req(
        api_addr,
        "POST",
        "/api/v1/client/login",
        None,
        Some(&format!(
            r#"{{"account_id":"wave3user","password":"Wave3Pass!2","totp_code":"{backup0}"}}"#
        )),
    )
    .await;
    assert_eq!(st, 200);
    let (st, _) = http_req(
        api_addr,
        "POST",
        "/api/v1/client/login",
        None,
        Some(&format!(
            r#"{{"account_id":"wave3user","password":"Wave3Pass!2","totp_code":"{backup0}"}}"#
        )),
    )
    .await;
    assert_eq!(st, 401);
}

#[tokio::test]
async fn launcher_and_patch_no_store_cache_headers() {
    async fn get_raw_headers(addr: SocketAddr, path: &str) -> (u16, String) {
        let mut s = TcpStream::connect(addr).await.unwrap();
        let req = format!("GET {path} HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n");
        s.write_all(req.as_bytes()).await.unwrap();
        let mut raw = Vec::new();
        s.read_to_end(&mut raw).await.unwrap();
        let text = String::from_utf8_lossy(&raw).into_owned();
        let head = text.split("\r\n\r\n").next().unwrap_or(&text).to_owned();
        let status = head
            .lines()
            .next()
            .and_then(|l| l.split_whitespace().nth(1))
            .and_then(|c| c.parse::<u16>().ok())
            .unwrap_or(0);
        (status, head.to_ascii_lowercase())
    }

    let engine = make_api_test_engine();
    let api_listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
    let api_addr = api_listener.local_addr().unwrap();
    let router = build_router(Arc::clone(&engine));
    tokio::spawn(async move {
        let _ = axum::serve(api_listener, router).await;
    });

    for path in ["/launcher/remote.json", "/launcher/remote.json.sig"] {
        let (st, hdrs) = get_raw_headers(api_addr, path).await;
        assert_eq!(st, 200, "expected 200 for {path}");
        assert!(
            hdrs.contains("cache-control: no-store"),
            "missing Cache-Control: no-store on {path}: {hdrs}"
        );
    }

    let patches_dir = std::path::PathBuf::from("./patches");
    let created_dir = !patches_dir.exists();
    if created_dir {
        let _ = std::fs::create_dir_all(&patches_dir);
    }
    let test_files = [
        ("manifest.json", r#"{"schema":2,"generated":"2026-12-31T00:00:00Z","revision":1,"expires_at":1893456000,"files":[]}"#),
        ("manifest.json.sig", "00"),
        ("SynaptixLauncher.exe", "MZ"),
    ];
    let mut created_files = Vec::new();
    for (name, content) in test_files {
        let p = patches_dir.join(name);
        if !p.exists() {
            std::fs::write(&p, content).unwrap();
            created_files.push(p);
        }
    }

    for path in [
        "/patches/manifest.json",
        "/patches/manifest.json.sig",
        "/patches/SynaptixLauncher.exe",
    ] {
        let (st, hdrs) = get_raw_headers(api_addr, path).await;
        assert_eq!(st, 200, "expected 200 for {path}");
        assert!(
            hdrs.contains("cache-control: no-store"),
            "missing Cache-Control: no-store on {path}: {hdrs}"
        );
    }

    let (st, versioned_hdrs) = get_raw_headers(api_addr, "/patches/SynaptixLauncher.exe?v=0.5.4").await;
    assert_eq!(st, 200);
    assert!(
        !versioned_hdrs.contains("cache-control: no-store"),
        "versioned SynaptixLauncher.exe?v=... should not force no-store: {versioned_hdrs}"
    );

    for p in created_files {
        let _ = std::fs::remove_file(p);
    }
    if created_dir {
        let _ = std::fs::remove_dir(&patches_dir);
    }
}

#[tokio::test]
async fn patch_launcher_hub_news_updates_only_news_bumps_revision_and_resigns() {
    let engine = make_api_test_engine();
    let api_listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
    let api_addr = api_listener.local_addr().unwrap();
    let router = build_router(Arc::clone(&engine));
    tokio::spawn(async move {
        let _ = axum::serve(api_listener, router).await;
    });
    let token = "test-secret-token-123456";

    // Seed launcher_update and patch_url via PUT
    let seed_body = r#"{
        "theme": "ether-of-heaven",
        "news": [{"tag": "OLD", "date": "2026-01-01", "title": "Old", "body": "Old body", "url": ""}],
        "gates": [{"name": "Main Gate", "ip": "play.reforgedfaith.id", "port": 10001}],
        "login_ip": "play.reforgedfaith.id",
        "login_port": 10001,
        "patch_url": "https://api.reforgedfaith.id/patches",
        "launcher_version": "0.5.4",
        "launcher_update": {
            "version": "0.5.4",
            "url": "https://api.reforgedfaith.id/patches/SynaptixLauncher.exe?v=0.5.4",
            "size": 4860928,
            "sha256": "b9c16ba72786960c9b4cc654f385eb6f5aed46015ae2f7c619553897c2f833d7"
        }
    }"#;
    let (st, put_body) = http_req(
        api_addr,
        "PUT",
        "/api/v1/launcher-hub/config",
        Some(token),
        Some(seed_body),
    )
    .await;
    assert_eq!(st, 200, "PUT seed failed: {put_body}");
    let put_json: serde_json::Value = serde_json::from_str(&put_body).unwrap();
    let rev_before = put_json["config"]["revision"].as_u64().unwrap();

    // Unauthenticated PATCH is rejected
    let (st, _) = http_req(
        api_addr,
        "PATCH",
        "/api/v1/launcher-hub/news",
        None,
        Some(r#"{"news":[]}"#),
    )
    .await;
    assert_eq!(st, 401);

    // Unsafe URL scheme is rejected
    let (st, _) = http_req(
        api_addr,
        "PATCH",
        "/api/v1/launcher-hub/news",
        Some(token),
        Some(r#"{"news":[{"tag":"WEB","date":"2027-01-01","title":"Bad","body":"x","url":"javascript:alert(1)"}]}"#),
    )
    .await;
    assert_eq!(st, 400);

    // >10 items rejected
    let too_many: Vec<serde_json::Value> = (0..11)
        .map(|i| serde_json::json!({"tag":"NEWS","date":"2027-01-01","title":format!("Item {i}"),"body":"Body","url":""}))
        .collect();
    let (st, _) = http_req(
        api_addr,
        "PATCH",
        "/api/v1/launcher-hub/news",
        Some(token),
        Some(&serde_json::json!({"news": too_many}).to_string()),
    )
    .await;
    assert_eq!(st, 400);

    // Valid PATCH replaces only news, bumps revision, preserves launcher_update, and re-signs validly
    let patch_body = r#"{
        "news": [
            {"tag": "UPDATE", "date": "2027-01-01", "title": "  Patch 1.2 Live  ", "body": "New raid open.", "url": "https://reforgedfaith.id/news/patch-1-2"},
            {"tag": "EVENT", "date": "2027-01-02", "title": "Chip War Bonus", "body": "2x drop weekend.", "url": ""}
        ]
    }"#;
    let (st, resp_body) = http_req(
        api_addr,
        "PATCH",
        "/api/v1/launcher-hub/news",
        Some(token),
        Some(patch_body),
    )
    .await;
    assert_eq!(st, 200, "PATCH failed: {resp_body}");
    let resp: serde_json::Value = serde_json::from_str(&resp_body).unwrap();
    assert_eq!(resp["config"]["revision"].as_u64().unwrap(), rev_before + 1);
    assert_eq!(resp["config"]["news"].as_array().unwrap().len(), 2);
    assert_eq!(resp["config"]["news"][0]["title"], "Patch 1.2 Live");
    assert_eq!(resp["config"]["launcher_version"], "0.5.4");
    assert_eq!(
        resp["config"]["launcher_update"]["sha256"],
        "b9c16ba72786960c9b4cc654f385eb6f5aed46015ae2f7c619553897c2f833d7"
    );
    assert_eq!(resp["config"]["patch_url"], "https://api.reforgedfaith.id/patches");

    // Verify public /launcher/remote.json + .sig match the updated signature
    let (st, remote_json) = http_req(api_addr, "GET", "/launcher/remote.json", None, None).await;
    assert_eq!(st, 200);
    let (st, remote_sig) = http_req(api_addr, "GET", "/launcher/remote.json.sig", None, None).await;
    assert_eq!(st, 200);
    let pk_hex = resp["public_key_hex"].as_str().unwrap();
    assert!(verify_hex(remote_json.as_bytes(), remote_sig.trim(), pk_hex).is_ok());
    assert!(remote_json.contains("Patch 1.2 Live"));
    assert!(remote_json.contains("SynaptixLauncher.exe?v=0.5.4"));
}
