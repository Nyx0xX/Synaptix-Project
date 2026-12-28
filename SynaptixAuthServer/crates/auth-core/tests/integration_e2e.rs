use std::net::{IpAddr, Ipv4Addr, SocketAddr};
use std::sync::Arc;
use std::time::Duration;

use auth_config::{AuthServerConfig, WorldEntryConfig};
use auth_core::{serve_login_listener, serve_zone_listener, AuthEngine, SessionPhase};
use auth_crypto::account_key::HASH_VERIFY;
use auth_crypto::code_key::calc_code_key;
use auth_crypto::crypt_key::{encode_plain_field, CryptKey};
use auth_db::InMemoryAuthRepository;
use auth_proto::frame::{RfFrame, RfFrameCodec};
use auth_proto::login_wire::{login_ret, sub, TYPE_LOGIN};
use auth_proto::zone_wire::{acct_sub, ctrl_sub, TYPE_ACCOUNT, TYPE_CONTROL};
use auth_proto::{write_cstr, ClId, GlbId};
use futures::{SinkExt, StreamExt};
use tokio::net::{TcpListener, TcpStream};
use tokio_util::codec::Framed;

fn make_test_engine() -> Arc<AuthEngine> {
    let mut cfg = AuthServerConfig::default();
    cfg.server.world_list_delay_ms = 0;
    cfg.security.firewall_store_path = format!(
        "{}/synaptix_fw_test_{}.json",
        std::env::temp_dir().display(),
        std::process::id()
    );
    cfg.security.audit_log_path = format!(
        "{}/synaptix_audit_test_{}.jsonl",
        std::env::temp_dir().display(),
        std::process::id()
    );
    cfg.launcher_hub.remote_config_path = format!(
        "{}/synaptix_remote_test_{}.json",
        std::env::temp_dir().display(),
        std::process::id()
    );
    cfg.launcher_hub.ed25519_secret_key_path = format!(
        "{}/synaptix_ed25519_test_{}.key",
        std::env::temp_dir().display(),
        std::process::id()
    );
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
    let repo = Arc::new(InMemoryAuthRepository::new_with_dev_seed());
    AuthEngine::new(cfg, repo)
}

async fn spawn_listeners(engine: Arc<AuthEngine>) -> (SocketAddr, SocketAddr) {
    let login_l = TcpListener::bind("127.0.0.1:0").await.unwrap();
    let login_addr = login_l.local_addr().unwrap();
    let zone_l = TcpListener::bind("127.0.0.1:0").await.unwrap();
    let zone_addr = zone_l.local_addr().unwrap();

    tokio::spawn(serve_login_listener(Arc::clone(&engine), login_l));
    tokio::spawn(serve_zone_listener(Arc::clone(&engine), zone_l));
    (login_addr, zone_addr)
}

async fn next_non_keepalive(rx: &mut futures::stream::SplitStream<Framed<TcpStream, RfFrameCodec>>) -> RfFrame {
    loop {
        let f = tokio::time::timeout(Duration::from_secs(5), rx.next())
            .await
            .expect("frame timeout")
            .expect("stream closed")
            .expect("decode ok");
        if !f.is_keepalive() {
            return f;
        }
    }
}

fn build_launcher_57_login(user: &str, pass: &str, key: CryptKey) -> RfFrame {
    let u = encode_plain_field(user);
    let p = encode_plain_field(pass);
    let mut payload = Vec::with_capacity(53);
    payload.extend_from_slice(&key.encrypt_field(&u));
    payload.extend_from_slice(&key.encrypt_field(&p));
    payload.extend_from_slice(&u);
    payload.extend_from_slice(&p);
    payload.push(0);
    RfFrame::new(TYPE_LOGIN, sub::LOGIN_REQ, payload)
}

#[tokio::test]
async fn full_happy_path_and_world_0_disconnect_cleanup() {
    let engine = make_test_engine();
    let (login_addr, zone_addr) = spawn_listeners(Arc::clone(&engine)).await;

    // 1. Connect simulated ZoneServer (World 0: "RF NOVUS")
    let z_stream = TcpStream::connect(zone_addr).await.unwrap();
    let (mut z_tx, mut z_rx) = Framed::new(z_stream, RfFrameCodec::new(65535)).split();

    let mut open_req = vec![0u8; 70];
    open_req[0..33].copy_from_slice(&write_cstr::<33>("RF NOVUS"));
    open_req[34..38].copy_from_slice(&[127, 0, 0, 1]);
    open_req[38..70].copy_from_slice(&HASH_VERIFY);
    z_tx.send(RfFrame::new(TYPE_ACCOUNT, acct_sub::OPEN_WORLD_REQ, open_req))
        .await
        .unwrap();

    let open_ok = next_non_keepalive(&mut z_rx).await;
    assert_eq!((open_ok.type0, open_ok.type1), (TYPE_ACCOUNT, acct_sub::OPEN_WORLD_OK));
    assert_eq!(open_ok.payload.len(), 51);
    assert_eq!(open_ok.payload[0], 0); // World code 0

    let mut start_req = vec![0u8; 6];
    start_req[0..4].copy_from_slice(&[127, 0, 0, 1]);
    start_req[4..6].copy_from_slice(&27780u16.to_le_bytes());
    z_tx.send(RfFrame::new(TYPE_ACCOUNT, acct_sub::START_WORLD_REQ, start_req))
        .await
        .unwrap();

    // Send UserNumReport [50, 100]
    let mut num_rep = vec![0u8; 37];
    num_rep[8..12].copy_from_slice(&12u32.to_le_bytes()); // Bellato
    num_rep[12..16].copy_from_slice(&7u32.to_le_bytes());  // Cora
    num_rep[16..20].copy_from_slice(&9u32.to_le_bytes());  // Accretia
    z_tx.send(RfFrame::new(TYPE_CONTROL, ctrl_sub::USER_NUM_REPORT, num_rep))
        .await
        .unwrap();
    tokio::time::sleep(Duration::from_millis(50)).await;
    assert_eq!(engine.race_counts().bellato, 12);

    // 2. Connect simulated Synaptix Launcher
    let l_stream = TcpStream::connect(login_addr).await.unwrap();
    let (mut l_tx, mut l_rx) = Framed::new(l_stream, RfFrameCodec::new(4096)).split();

    l_tx.send(RfFrame::new(TYPE_LOGIN, sub::CRYPT_KEY_REQ, vec![0]))
        .await
        .unwrap();
    let ck = next_non_keepalive(&mut l_rx).await;
    assert_eq!(ck.wire_len(), 7);
    let key = CryptKey {
        plus: ck.payload[0],
        xor: u16::from_le_bytes([ck.payload[1], ck.payload[2]]),
    };

    l_tx.send(build_launcher_57_login("test1", "test1", key))
        .await
        .unwrap();
    let login_res = next_non_keepalive(&mut l_rx).await;
    assert_eq!(login_res.payload[0], login_ret::SUCCESS);
    let serial = u32::from_le_bytes(login_res.payload[1..5].try_into().unwrap());
    assert_eq!(serial, 1001);

    l_tx.send(RfFrame::new(TYPE_LOGIN, sub::WORLD_LIST_REQ, vec![0; 4]))
        .await
        .unwrap();
    let wl = next_non_keepalive(&mut l_rx).await;
    assert_eq!(wl.payload[0], 0);
    assert_eq!(wl.payload[3], 1);

    // 3. Select World 0 -> ZoneServer receives [1, 8] TransAccountInform (216B)
    l_tx.send(RfFrame::new(TYPE_LOGIN, sub::SELECT_WORLD_REQ, vec![0, 0]))
        .await
        .unwrap();

    let trans = next_non_keepalive(&mut z_rx).await;
    assert_eq!((trans.type0, trans.type1), (TYPE_ACCOUNT, acct_sub::TRANS_ACCOUNT_INFORM));
    assert_eq!(trans.payload.len(), 216);
    let gid = GlbId::from_bytes(&trans.payload[0..8]);
    let zone_dw_key = [
        u32::from_le_bytes(trans.payload[8..12].try_into().unwrap()),
        u32::from_le_bytes(trans.payload[12..16].try_into().unwrap()),
        u32::from_le_bytes(trans.payload[16..20].try_into().unwrap()),
        u32::from_le_bytes(trans.payload[20..24].try_into().unwrap()),
    ];
    let billing_type = i16::from_le_bytes([trans.payload[88], trans.payload[89]]);
    let remain_time = i32::from_le_bytes(trans.payload[97..101].try_into().unwrap());
    assert!(billing_type >= 1);
    assert!(remain_time > 0);

    // ZoneServer acks [1, 9]
    let mut ack = Vec::with_capacity(9);
    ack.extend_from_slice(&gid.to_bytes());
    ack.push(0);
    z_tx.send(RfFrame::new(TYPE_ACCOUNT, acct_sub::TRANS_ACCOUNT_REPORT, ack))
        .await
        .unwrap();

    let sel_res = next_non_keepalive(&mut l_rx).await;
    assert_eq!(sel_res.wire_len(), 28);
    assert_eq!(sel_res.payload[0], 0);
    let raw_key = [
        u32::from_le_bytes(sel_res.payload[7..11].try_into().unwrap()),
        u32::from_le_bytes(sel_res.payload[11..15].try_into().unwrap()),
        u32::from_le_bytes(sel_res.payload[15..19].try_into().unwrap()),
        u32::from_le_bytes(sel_res.payload[19..23].try_into().unwrap()),
    ];
    assert_eq!(calc_code_key(&raw_key), zone_dw_key);

    // Launcher closes Login socket after SelectWorldResult; session MUST remain!
    drop(l_tx);
    drop(l_rx);
    tokio::time::sleep(Duration::from_millis(50)).await;
    assert!(engine.sessions_by_serial.read().contains_key(&1001));

    // 4. ZoneServer sends [1, 10] EnterWorldRequest
    let mut enter = Vec::with_capacity(18);
    enter.extend_from_slice(&gid.to_bytes());
    enter.extend_from_slice(&ClId { index: 5, serial: 88 }.to_bytes());
    enter.extend_from_slice(&[127, 0, 0, 1]);
    z_tx.send(RfFrame::new(TYPE_ACCOUNT, acct_sub::ENTER_WORLD_REQ, enter))
        .await
        .unwrap();
    tokio::time::sleep(Duration::from_millis(50)).await;
    {
        let sessions = engine.sessions_by_serial.read();
        let s = sessions.get(&1001).unwrap();
        assert!(matches!(s.phase, SessionPhase::InWorld { world_code: 0, .. }));
    }

    // 5. Abrupt ZoneServer disconnect reaps World 0 sessions cleanly
    let _ = z_tx.close().await;
    drop(z_tx);
    drop(z_rx);
    for _ in 0..30 {
        if !engine.sessions_by_serial.read().contains_key(&1001) {
            break;
        }
        tokio::time::sleep(Duration::from_millis(20)).await;
    }
    assert!(!engine.sessions_by_serial.read().contains_key(&1001));
}

#[tokio::test]
async fn cross_ip_overlap_push_close_and_dev_ip_guard() {
    let engine = make_test_engine();

    // Verify Dev-Account ('!') IP Whitelist Guard blocks non-whitelisted IP
    let (denied, _) = engine
        .handle_login(99, IpAddr::V4(Ipv4Addr::new(8, 8, 8, 8)), "!gm", "gmpw")
        .await;
    assert_eq!(denied.payload[0], login_ret::BLOCKED_OR_DENIED);

    // Maintenance mode blocks normal user, allows whitelisted '!gm'
    engine
        .maintenance_mode
        .store(true, std::sync::atomic::Ordering::Relaxed);
    let (maint_block, _) = engine
        .handle_login(100, IpAddr::V4(Ipv4Addr::LOCALHOST), "test2", "test2")
        .await;
    assert_eq!(maint_block.payload[0], login_ret::BLOCKED_OR_DENIED);

    let (gm_ok, _) = engine
        .handle_login(101, IpAddr::V4(Ipv4Addr::LOCALHOST), "!gm", "gmpw")
        .await;
    assert_eq!(gm_ok.payload[0], login_ret::SUCCESS);
    engine
        .maintenance_mode
        .store(false, std::sync::atomic::Ordering::Relaxed);

    // Cross-IP overlap on regular player returns ret_code = 5 and PushClose clears old session
    let (p_ok, _) = engine
        .handle_login(102, IpAddr::V4(Ipv4Addr::LOCALHOST), "test1", "test1")
        .await;
    assert_eq!(p_ok.payload[0], login_ret::SUCCESS);

    let (ov, ov_pending) = engine
        .handle_login(103, IpAddr::V4(Ipv4Addr::new(10, 0, 0, 50)), "test1", "test1")
        .await;
    assert_eq!(ov.payload[0], login_ret::ALREADY_LOGGED_IN);
    assert!(ov_pending.is_some());

    let push_res = engine
        .handle_push_close(IpAddr::V4(Ipv4Addr::new(10, 0, 0, 50)), "test1", "test1", 1001)
        .await;
    assert_eq!(push_res.payload, vec![0]);
    assert!(!engine.sessions_by_serial.read().contains_key(&1001));
}

#[tokio::test]
async fn traffic_guard_drops_malformed_and_bans_ip() {
    let engine = make_test_engine();
    let bad_ip = Ipv4Addr::new(203, 0, 113, 10);
    assert!(engine.firewall.try_acquire(bad_ip).is_ok());
    assert!(!engine.firewall.on_malformed_packet(bad_ip));
    assert!(!engine.firewall.on_malformed_packet(bad_ip));
    assert!(engine.firewall.on_malformed_packet(bad_ip)); // 3rd strike -> temp ban
    assert!(engine.firewall.try_acquire(bad_ip).is_err());
    assert!(engine.firewall.is_zone_ip_allowed(Ipv4Addr::LOCALHOST));
    assert!(!engine.firewall.is_zone_ip_allowed(IpAddr::V4(bad_ip).to_string().parse::<IpAddr>().unwrap()));
}

#[tokio::test]
async fn in_world_push_close_sends_force_close_and_waits_for_zone_logout() {
    let engine = make_test_engine();
    let (_login_addr, zone_addr) = spawn_listeners(Arc::clone(&engine)).await;

    // 1. Register World 0
    let z_stream = TcpStream::connect(zone_addr).await.unwrap();
    let (mut z_tx, mut z_rx) = Framed::new(z_stream, RfFrameCodec::new(65535)).split();
    let mut open_req = vec![0u8; 70];
    open_req[0..33].copy_from_slice(&write_cstr::<33>("RF NOVUS"));
    open_req[38..70].copy_from_slice(&HASH_VERIFY);
    z_tx.send(RfFrame::new(TYPE_ACCOUNT, acct_sub::OPEN_WORLD_REQ, open_req))
        .await
        .unwrap();
    let _ = next_non_keepalive(&mut z_rx).await;

    // 2. Log in test1 from 127.0.0.1 and transition directly to InWorld
    let (ok, _) = engine
        .handle_login(500, IpAddr::V4(Ipv4Addr::LOCALHOST), "test1", "test1")
        .await;
    assert_eq!(ok.payload[0], login_ret::SUCCESS);
    let gid = engine.sessions_by_serial.read().get(&1001).unwrap().gid_global;
    {
        let mut sessions = engine.sessions_by_serial.write();
        sessions.get_mut(&1001).unwrap().phase = SessionPhase::InWorld {
            world_code: 0,
            zone_clid: ClId { index: 42, serial: 999 },
            entered_at: std::time::Instant::now(),
            char_name: Some("Tester".into()),
            avator_serial: 1,
            level: 50,
        };
    }

    // 3. Second IP initiates PushClose -> spawns async task
    let eng_clone = Arc::clone(&engine);
    let push_task = tokio::spawn(async move {
        eng_clone
            .handle_push_close(IpAddr::V4(Ipv4Addr::new(10, 0, 0, 77)), "test1", "test1", 1001)
            .await
    });

    // 4. ZoneServer receives [1, 7] ForceCloseCommand (12B payload -> 16B frame)
    let fc = next_non_keepalive(&mut z_rx).await;
    assert_eq!((fc.type0, fc.type1), (TYPE_ACCOUNT, acct_sub::FORCE_CLOSE_CMD));
    assert_eq!(fc.wire_len(), 16);
    assert_eq!(ClId::from_bytes(&fc.payload[0..6]), ClId { index: 42, serial: 999 });
    assert_eq!(&fc.payload[8..12], &[10, 0, 0, 77]);

    // 5. ZoneServer replies [1, 5] LogoutAccountRequest -> PushClose resolves with 0!
    z_tx.send(RfFrame::new(TYPE_ACCOUNT, acct_sub::LOGOUT_REQ, gid.to_bytes().to_vec()))
        .await
        .unwrap();

    let push_res = tokio::time::timeout(Duration::from_secs(3), push_task)
        .await
        .unwrap()
        .unwrap();
    assert_eq!((push_res.type0, push_res.type1), (TYPE_LOGIN, sub::PUSH_CLOSE_RES));
    assert_eq!(push_res.payload, vec![0]);
    assert!(!engine.sessions_by_serial.read().contains_key(&1001));
}

#[tokio::test]
async fn same_ip_in_world_reconnect_waits_for_zone_logout() {
    let engine = make_test_engine();
    let (_login_addr, zone_addr) = spawn_listeners(Arc::clone(&engine)).await;

    // 1. Register World 0
    let z_stream = TcpStream::connect(zone_addr).await.unwrap();
    let (mut z_tx, mut z_rx) = Framed::new(z_stream, RfFrameCodec::new(65535)).split();
    let mut open_req = vec![0u8; 70];
    open_req[0..33].copy_from_slice(&write_cstr::<33>("RF NOVUS"));
    open_req[38..70].copy_from_slice(&HASH_VERIFY);
    z_tx.send(RfFrame::new(TYPE_ACCOUNT, acct_sub::OPEN_WORLD_REQ, open_req))
        .await
        .unwrap();
    let _ = next_non_keepalive(&mut z_rx).await;

    // 2. Log in test1 from 127.0.0.1 and transition directly to InWorld
    let (ok, _) = engine
        .handle_login(600, IpAddr::V4(Ipv4Addr::LOCALHOST), "test1", "test1")
        .await;
    assert_eq!(ok.payload[0], login_ret::SUCCESS);
    let old_gid = engine.sessions_by_serial.read().get(&1001).unwrap().gid_global;
    {
        let mut sessions = engine.sessions_by_serial.write();
        sessions.get_mut(&1001).unwrap().phase = SessionPhase::InWorld {
            world_code: 0,
            zone_clid: ClId { index: 17, serial: 333 },
            entered_at: std::time::Instant::now(),
            char_name: Some("ReconnectHero".into()),
            avator_serial: 7,
            level: 55,
        };
    }

    // 3. Same IP logs in again while InWorld -> must wait for ZoneServer logout before SUCCESS
    let eng_clone = Arc::clone(&engine);
    let login_task = tokio::spawn(async move {
        eng_clone
            .handle_login(601, IpAddr::V4(Ipv4Addr::LOCALHOST), "test1", "test1")
            .await
    });

    // 4. ZoneServer receives [1, 7] ForceCloseCommand (12B payload -> 16B frame)
    let fc = next_non_keepalive(&mut z_rx).await;
    assert_eq!((fc.type0, fc.type1), (TYPE_ACCOUNT, acct_sub::FORCE_CLOSE_CMD));
    assert_eq!(fc.wire_len(), 16);
    assert_eq!(ClId::from_bytes(&fc.payload[0..6]), ClId { index: 17, serial: 333 });
    assert_eq!(&fc.payload[8..12], &[127, 0, 0, 1]);

    // 5. Confirm handle_login has NOT returned yet while waiting for [1, 5]
    tokio::time::sleep(Duration::from_millis(50)).await;
    assert!(!login_task.is_finished());
    {
        let sessions = engine.sessions_by_serial.read();
        let s = sessions.get(&1001).unwrap();
        assert!(matches!(s.phase, SessionPhase::ClosingForPush { world_code: Some(0), .. }));
    }

    // 6. ZoneServer finishes saving character and sends [1, 5] LogoutAccountRequest
    z_tx.send(RfFrame::new(TYPE_ACCOUNT, acct_sub::LOGOUT_REQ, old_gid.to_bytes().to_vec()))
        .await
        .unwrap();

    // 7. handle_login now resolves with SUCCESS and new Lobby session
    let (reply, overlap) = tokio::time::timeout(Duration::from_secs(3), login_task)
        .await
        .unwrap()
        .unwrap();
    assert_eq!(reply.payload[0], login_ret::SUCCESS);
    assert!(overlap.is_none());
    {
        let sessions = engine.sessions_by_serial.read();
        let s = sessions.get(&1001).unwrap();
        assert!(matches!(s.phase, SessionPhase::Lobby { login_conn_id: 601 }));
        assert_ne!(s.gid_global, old_gid);
    }
}

#[tokio::test]
async fn smtp_failure_redacts_otp_and_returns_err() {
    let engine = make_test_engine();
    let mut smtp = engine.config.read().smtp.clone();
    smtp.enabled = true;
    smtp.host = "127.0.0.1".into();
    smtp.port = 1; // closed port -> SMTP error
    smtp.outbox_log_path = String::new();

    let res = engine
        .mailer
        .send_code_email(
            &smtp,
            "player@example.com",
            Some("test1"),
            "EMAIL_VERIFY",
            "Verify",
            Some("654321"),
            "Your code is 654321",
        )
        .await;
    assert!(res.is_err());

    let entries = engine.mailer.recent_outbox(5);
    assert_eq!(entries.len(), 1);
    assert_eq!(entries[0].code, None);
    assert!(!entries[0].body.contains("654321"));
}

#[test]
fn aead_totp_encrypt_decrypt_aad_and_legacy_compat() {
    let engine = make_test_engine();
    let plain = "JBSWY3DPEHPK3PXP";
    let enc = engine.encrypt_totp_secret(42, plain).unwrap();
    assert!(enc.starts_with("enc:v1:"));
    assert!(!enc.contains(plain));

    // Correct AAD decrypts
    assert_eq!(engine.decrypt_totp_secret(42, &enc).unwrap(), plain);
    // Wrong account_serial AAD fails
    assert!(engine.decrypt_totp_secret(43, &enc).is_err());
    // Legacy unencrypted row is read transparently
    assert_eq!(engine.decrypt_totp_secret(42, plain).unwrap(), plain);
}

#[tokio::test]
async fn stale_zoneserver_disconnect_does_not_clobber_new_connection() {
    let engine = make_test_engine();
    let (_login_addr, zone_addr) = spawn_listeners(Arc::clone(&engine)).await;

    // 1. ZoneServer A connects and opens world 0
    let mut z1 = Framed::new(
        TcpStream::connect(zone_addr).await.unwrap(),
        RfFrameCodec::new(65535),
    );
    let mut open_payload = vec![0u8; 70];
    open_payload[0..33].copy_from_slice(&write_cstr::<33>("RF NOVUS"));
    open_payload[34..38].copy_from_slice(&[127, 0, 0, 1]);
    open_payload[38..70].copy_from_slice(&HASH_VERIFY);
    z1.send(RfFrame::new(TYPE_ACCOUNT, acct_sub::OPEN_WORLD_REQ, open_payload.clone()))
        .await
        .unwrap();
    let r1 = z1.next().await.unwrap().unwrap();
    assert_eq!((r1.type0, r1.type1), (TYPE_ACCOUNT, acct_sub::OPEN_WORLD_OK));

    let (conn1_id, tx1) = {
        let worlds = engine.worlds.read();
        (worlds[0].conn_id, worlds[0].tx.clone().unwrap())
    };

    // 2. Simulate reaper ping timeout closing world 0 for conn1_id
    auth_core::zone_listener::cleanup_disconnected_world(&engine, 0, conn1_id, None).await;
    assert!(!engine.worlds.read()[0].open);

    // 3. ZoneServer B connects and opens world 0
    let mut z2 = Framed::new(
        TcpStream::connect(zone_addr).await.unwrap(),
        RfFrameCodec::new(65535),
    );
    z2.send(RfFrame::new(TYPE_ACCOUNT, acct_sub::OPEN_WORLD_REQ, open_payload))
        .await
        .unwrap();
    let r2 = z2.next().await.unwrap().unwrap();
    assert_eq!(r2.payload[0], 0);

    // 4. Stale disconnect from ZoneServer A must NOT clobber ZoneServer B
    auth_core::zone_listener::cleanup_disconnected_world(&engine, 0, conn1_id, Some(&tx1)).await;
    let worlds = engine.worlds.read();
    assert!(worlds[0].open);
    assert_ne!(worlds[0].conn_id, conn1_id);
}

#[test]
fn population_sums_use_saturating_add() {
    let engine = make_test_engine();
    {
        let mut worlds = engine.worlds.write();
        worlds[0].open = true;
        worlds[0].bellato_users = u32::MAX - 1;
        worlds[0].cora_users = 10;
        worlds[0].accretia_users = 10;
    }
    let counts = engine.race_counts();
    assert_eq!(counts.bellato, u32::MAX - 1);
    assert_eq!(counts.cora, 10);
    assert_eq!(counts.accretia, 10);
    let snaps = engine.world_snapshots();
    assert_eq!(snaps[0].online_users, u32::MAX);
}

#[tokio::test]
async fn world_capacity_clamped_to_2532_rejects_excess_logins_immediately_and_ping_updates_heartbeat() {
    let engine = make_test_engine();
    // Simulate an un-clamped legacy 4032 world entry before ZoneServer OpenWorld registration.
    engine.worlds.write()[0].max_users = 4032;
    let (login_addr, zone_addr) = spawn_listeners(Arc::clone(&engine)).await;

    // 1. Connect ZoneServer and register World 0 ("RF NOVUS")
    let z_stream = TcpStream::connect(zone_addr).await.unwrap();
    let (mut z_tx, mut z_rx) = Framed::new(z_stream, RfFrameCodec::new(65535)).split();

    let mut open_req = vec![0u8; 70];
    open_req[0..33].copy_from_slice(&write_cstr::<33>("RF NOVUS"));
    open_req[34..38].copy_from_slice(&[127, 0, 0, 1]);
    open_req[38..70].copy_from_slice(&HASH_VERIFY);
    z_tx.send(RfFrame::new(TYPE_ACCOUNT, acct_sub::OPEN_WORLD_REQ, open_req))
        .await
        .unwrap();
    let open_ok = next_non_keepalive(&mut z_rx).await;
    assert_eq!((open_ok.type0, open_ok.type1), (TYPE_ACCOUNT, acct_sub::OPEN_WORLD_OK));
    assert_eq!(engine.worlds.read()[0].max_users, 2532);

    let mut start_req = vec![0u8; 6];
    start_req[0..4].copy_from_slice(&[127, 0, 0, 1]);
    start_req[4..6].copy_from_slice(&27780u16.to_le_bytes());
    z_tx.send(RfFrame::new(TYPE_ACCOUNT, acct_sub::START_WORLD_REQ, start_req))
        .await
        .unwrap();

    // 2. Report 2,532 active players (1000 + 1000 + 532) — matching ZoneServer 0x9E4 hard cap
    let mut num_rep = vec![0u8; 37];
    num_rep[8..12].copy_from_slice(&1000u32.to_le_bytes());
    num_rep[12..16].copy_from_slice(&1000u32.to_le_bytes());
    num_rep[16..20].copy_from_slice(&532u32.to_le_bytes());
    z_tx.send(RfFrame::new(TYPE_CONTROL, ctrl_sub::USER_NUM_REPORT, num_rep))
        .await
        .unwrap();
    tokio::time::sleep(Duration::from_millis(50)).await;

    // 3. Send [20, 1] Ping and confirm world stays open and heartbeat refreshes
    let prev_ping = engine.worlds.read()[0].last_ping.unwrap();
    tokio::time::sleep(Duration::from_millis(20)).await;
    z_tx.send(RfFrame::new(auth_proto::zone_wire::TYPE_PING, 1, vec![0]))
        .await
        .unwrap();
    tokio::time::sleep(Duration::from_millis(30)).await;
    assert!(engine.worlds.read()[0].open);
    assert!(engine.worlds.read()[0].last_ping.unwrap() > prev_ping);

    // 4. Player #2,533 login + SelectWorld must be rejected immediately (ret = 8, World Full)
    //    without transitioning into SessionPhase::HandoverToWorld.
    let l_stream = TcpStream::connect(login_addr).await.unwrap();
    let (mut l_tx, mut l_rx) = Framed::new(l_stream, RfFrameCodec::new(4096)).split();
    l_tx.send(RfFrame::new(TYPE_LOGIN, sub::CRYPT_KEY_REQ, vec![0]))
        .await
        .unwrap();
    let ck = next_non_keepalive(&mut l_rx).await;
    let key = CryptKey {
        plus: ck.payload[0],
        xor: u16::from_le_bytes([ck.payload[1], ck.payload[2]]),
    };
    l_tx.send(build_launcher_57_login("test1", "test1", key))
        .await
        .unwrap();
    let login_res = next_non_keepalive(&mut l_rx).await;
    assert_eq!(login_res.payload[0], login_ret::SUCCESS);

    l_tx.send(RfFrame::new(TYPE_LOGIN, sub::WORLD_LIST_REQ, vec![0; 4]))
        .await
        .unwrap();
    let _wl = next_non_keepalive(&mut l_rx).await;

    l_tx.send(RfFrame::new(TYPE_LOGIN, sub::SELECT_WORLD_REQ, vec![0, 0]))
        .await
        .unwrap();
    let sel_res = next_non_keepalive(&mut l_rx).await;
    assert_eq!((sel_res.type0, sel_res.type1), (TYPE_LOGIN, sub::SELECT_WORLD_RES));
    assert_eq!(sel_res.payload[0], 8);
    assert!(matches!(
        engine.sessions_by_serial.read().get(&1001).unwrap().phase,
        SessionPhase::Lobby { .. }
    ));
}
