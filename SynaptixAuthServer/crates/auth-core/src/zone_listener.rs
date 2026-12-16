//! Private ZoneServer / Account Port (`29000`) async TCP listener (`[1, x]`, `[20, 1]`, `[50, x]`).

use std::collections::HashMap;
use std::net::{Ipv4Addr, SocketAddr, SocketAddrV4};
use std::sync::atomic::{AtomicUsize, Ordering};
use std::sync::Arc;
use std::time::{Duration, Instant};

use auth_config::worlds::usable_gate;
use auth_db::UILockUpdateOutcome;
use auth_proto::frame::{RfFrame, RfFrameCodec};
use auth_proto::ClId;
use auth_proto::zone_wire::{
    acct_sub, decode_zone_inbound, encode_cashdb_setting_result, encode_enter_world_result,
    encode_open_world_failure, encode_open_world_success, encode_uilock_refresh_result,
    encode_uilock_result, encode_user_block_result, ZoneInbound,
};
use futures::{SinkExt, StreamExt};
use parking_lot::Mutex;
use tokio::net::{TcpListener, TcpStream};
use tokio::sync::{mpsc, Notify};
use tokio_util::codec::Framed;

use crate::engine::{AuthEngine, SessionPhase};

const MAX_ZONE_GLOBAL_CONNS: usize = 64;
const MAX_ZONE_PER_IP_CONNS: usize = 16;
const ZONE_HANDSHAKE_TIMEOUT: Duration = Duration::from_secs(15);
const ZONE_IDLE_TIMEOUT: Duration = Duration::from_secs(120);
pub const NATIVE_ZONESERVER_HARD_CAP: u32 = auth_config::MAX_WORLD_USERS;
pub const ZONE_PING_WARN_THRESHOLD: Duration = Duration::from_secs(15);

/// Clamp advertised world capacity to the native ZoneServer `0x9E4` (2532) cap
/// (and at least 1) so excess logins receive an immediate World-Full rejection
/// instead of a 120s handover stall.
#[inline]
pub fn clamp_zone_max_users(configured: u32) -> u32 {
    if configured > NATIVE_ZONESERVER_HARD_CAP {
        tracing::warn!(
            configured,
            hard_cap = NATIVE_ZONESERVER_HARD_CAP,
            "World max_users exceeds native ZoneServer 0x9E4 cap; clamping to 2532"
        );
        NATIVE_ZONESERVER_HARD_CAP
    } else if configured == 0 {
        tracing::warn!(configured, "World max_users cannot be 0; clamping to 1");
        1
    } else {
        configured
    }
}

/// Clamp advertised world capacity against both the native ZoneServer `0x9E4` (2532)
/// protocol ceiling and the active license's `effective_max_users` cap (`1..=min(2532, license_cap)`).
#[inline]
pub fn clamp_zone_max_users_with_cap(configured: u32, license_cap: u32) -> u32 {
    let base = clamp_zone_max_users(configured);
    let effective_cap = license_cap.clamp(1, NATIVE_ZONESERVER_HARD_CAP);
    if base > effective_cap {
        tracing::warn!(
            configured = base,
            license_cap = effective_cap,
            "World max_users exceeds active license cap; clamping to license limit"
        );
        effective_cap
    } else {
        base
    }
}

/// Call inside the `[20, 1]` WorldAccountPing handler to surface CMainThread stalls early
/// before `ZONE_IDLE_TIMEOUT` (120s) disconnects the world.
pub fn track_zone_ping_jitter(world_code: u8, last_ping: &mut Instant) {
    let elapsed = last_ping.elapsed();
    if elapsed > ZONE_PING_WARN_THRESHOLD {
        tracing::warn!(
            world_code,
            gap_secs = elapsed.as_secs_f32(),
            timeout_secs = ZONE_IDLE_TIMEOUT.as_secs(),
            "ZoneServer [20, 1] heartbeat delayed — inspect ZoneServer CMainThread / m_pProcess[1]"
        );
    }
    *last_ping = Instant::now();
}

struct ZoneConnLimits {
    global: AtomicUsize,
    per_ip: Mutex<HashMap<Ipv4Addr, usize>>,
}

impl ZoneConnLimits {
    fn new() -> Arc<Self> {
        Arc::new(Self {
            global: AtomicUsize::new(0),
            per_ip: Mutex::new(HashMap::new()),
        })
    }

    fn try_acquire(self: &Arc<Self>, ip: Ipv4Addr) -> Option<ZoneConnGuard> {
        let prev = self.global.fetch_add(1, Ordering::Relaxed);
        if prev >= MAX_ZONE_GLOBAL_CONNS {
            self.global.fetch_sub(1, Ordering::Relaxed);
            return None;
        }
        let mut map = self.per_ip.lock();
        let count = map.entry(ip).or_insert(0);
        if *count >= MAX_ZONE_PER_IP_CONNS {
            self.global.fetch_sub(1, Ordering::Relaxed);
            return None;
        }
        *count += 1;
        Some(ZoneConnGuard {
            limits: Arc::clone(self),
            ip,
        })
    }
}

struct ZoneConnGuard {
    limits: Arc<ZoneConnLimits>,
    ip: Ipv4Addr,
}

impl Drop for ZoneConnGuard {
    fn drop(&mut self) {
        self.limits.global.fetch_sub(1, Ordering::Relaxed);
        let mut map = self.limits.per_ip.lock();
        if let Some(c) = map.get_mut(&self.ip) {
            *c = c.saturating_sub(1);
            if *c == 0 {
                map.remove(&self.ip);
            }
        }
    }
}

pub async fn serve_zone_listener(engine: Arc<AuthEngine>, listener: TcpListener) {
    let limits = ZoneConnLimits::new();
    loop {
        let (stream, peer) = match listener.accept().await {
            Ok(v) => v,
            Err(e) => {
                tracing::error!("Zone listener accept error: {e}");
                tokio::time::sleep(Duration::from_millis(50)).await;
                continue;
            }
        };

        let Some(ipv4) = crate::firewall::ip_to_ipv4_strict(peer.ip()) else {
            engine.events.push_audit(
                "ZONE_IP_REJECTED",
                None,
                Some(peer.ip().to_string()),
                format!("Rejected native IPv6 ZoneServer connection from {}", peer.ip()),
            );
            drop(stream);
            continue;
        };

        if !engine.firewall.is_zone_ip_allowed(ipv4) {
            engine.events.push_audit(
                "ZONE_IP_REJECTED",
                None,
                Some(ipv4.to_string()),
                format!("Rejected unauthorized ZoneServer connection from {ipv4}"),
            );
            drop(stream);
            continue;
        }

        let Some(conn_guard) = limits.try_acquire(ipv4) else {
            engine.events.push_audit(
                "ZONE_CONN_LIMIT",
                None,
                Some(ipv4.to_string()),
                format!("Rejected ZoneServer connection from {ipv4}: connection limit reached"),
            );
            drop(stream);
            continue;
        };

        let eng = Arc::clone(&engine);
        tokio::spawn(async move {
            let _guard = conn_guard;
            handle_zone_client(eng, stream, peer, ipv4).await;
        });
    }
}

async fn handle_zone_client(
    engine: Arc<AuthEngine>,
    stream: TcpStream,
    _peer: SocketAddr,
    zone_ip: Ipv4Addr,
) {
    let _ = stream.set_nodelay(true);
    let conn_id = engine.next_login_conn_id();
    let closer = Arc::new(Notify::new());
    let framed = Framed::new(stream, RfFrameCodec::new(65535));
    let (mut sink, mut stream_rx) = framed.split();
    let (tx, mut rx) = mpsc::channel::<RfFrame>(64);

    let mut writer = tokio::spawn(async move {
        loop {
            match tokio::time::timeout(Duration::from_millis(2500), rx.recv()).await {
                Ok(Some(frame)) => {
                    if sink.send(frame).await.is_err() {
                        break;
                    }
                }
                Ok(None) => break,
                Err(_) => {
                    if sink.send(RfFrame::heartbeat()).await.is_err() {
                        break;
                    }
                }
            }
        }
    });

    let mut registered_world: Option<u8> = None;
    let mut writer_done = false;
    let mut warned_unregistered = false;
    let handshake_deadline = tokio::time::Instant::now() + ZONE_HANDSHAKE_TIMEOUT;
    let mut idle_deadline = tokio::time::Instant::now() + ZONE_IDLE_TIMEOUT;

    loop {
        // A failed heartbeat write means the link is dead: stop reading now so the
        // world slot is freed at once instead of after the 120 s ping timeout.
        let res = tokio::select! {
            _ = closer.notified() => {
                tracing::warn!("ZoneServer link to {zone_ip} (conn_id={conn_id}) closed by server");
                break;
            }
            _ = &mut writer => {
                writer_done = true;
                tracing::warn!("ZoneServer link to {zone_ip} is no longer writable; closing");
                break;
            }
            _ = tokio::time::sleep_until(handshake_deadline), if registered_world.is_none() => {
                tracing::warn!("ZoneServer {zone_ip} handshake timeout (no OpenWorld within 15s)");
                break;
            }
            _ = tokio::time::sleep_until(idle_deadline) => {
                tracing::warn!("ZoneServer {zone_ip} idle read timeout (>120s)");
                break;
            }
            r = stream_rx.next() => match r {
                Some(r) => r,
                None => break,
            },
        };
        idle_deadline = tokio::time::Instant::now() + ZONE_IDLE_TIMEOUT;
        let frame = match res {
            Ok(f) => f,
            Err(e) => {
                tracing::warn!("ZoneServer frame error from {zone_ip}: {e}");
                break;
            }
        };

        if frame.is_keepalive() {
            continue;
        }

        let msg = match decode_zone_inbound(&frame) {
            Ok(m) => m,
            Err(e) => {
                tracing::warn!("ZoneServer decode error from {zone_ip}: {e}");
                continue;
            }
        };

        // Until `[1, 1]` OpenWorld has registered this connection as a world, nothing
        // but Ping and OpenWorld is honoured. Native ZoneServer sends `[1, 1]` first
        // (AccountServerLogin), so a well-behaved server never trips this.
        if registered_world.is_none()
            && !matches!(msg, ZoneInbound::Ping | ZoneInbound::OpenWorldRequest { .. })
        {
            if !warned_unregistered {
                warned_unregistered = true;
                engine.events.push_audit(
                    "ZONE_UNREGISTERED_OPCODE",
                    None,
                    Some(zone_ip.to_string()),
                    format!(
                        "Ignored [{}, {}] from {zone_ip}: connection has not registered a world",
                        frame.type0, frame.type1
                    ),
                );
            }
            continue;
        }

        match msg {
            ZoneInbound::Ping => {
                if let Some(wc) = registered_world {
                    if let Some(w) = engine.worlds.write().iter_mut().find(|w| w.code == wc) {
                        match w.last_ping.as_mut() {
                            Some(last_ping) => track_zone_ping_jitter(wc, last_ping),
                            None => w.last_ping = Some(Instant::now()),
                        }
                    }
                }
            }
            ZoneInbound::OpenWorldRequest { .. } if registered_world.is_some() => {
                tracing::warn!("Ignored repeated OpenWorld from already-registered {zone_ip}");
            }
            ZoneInbound::OpenWorldRequest {
                world_name,
                run_mode,
                world_server_ip: _,
                hash,
            } => {
                let hash_override = engine.config.read().security.zone_hash_verify_override;
                if !engine.key_material.verify_world_hash(&hash) && !hash_override {
                    let _ = tx.try_send(encode_open_world_failure("Invalid World Hash"));
                    engine.events.push_audit(
                        "WORLD_HASH_FAIL",
                        None,
                        Some(zone_ip.to_string()),
                        format!("ZoneServer '{world_name}' failed g_cbHashVerify"),
                    );
                    break;
                }
                if hash_override && !engine.key_material.verify_world_hash(&hash) {
                    tracing::warn!("ZoneServer '{world_name}' accepted via zone_hash_verify_override");
                }

                let mut old_closer: Option<Arc<Notify>> = None;
                let license_cap = engine.world_max_users_cap();
                let reg = {
                    let mut worlds = engine.worlds.write();
                    if let Some(w) = worlds
                        .iter_mut()
                        .find(|w| w.name.eq_ignore_ascii_case(world_name.trim()))
                    {
                        let dead_prev = w.open && w.tx.as_ref().is_some_and(|t| t.is_closed());
                        if w.open && !dead_prev {
                            Err("World already open")
                        } else {
                            if dead_prev {
                                old_closer = w.closer.take();
                            }
                            w.open = true;
                            w.service = false;
                            w.gate = None;
                            w.run_mode = run_mode;
                            w.max_users = clamp_zone_max_users_with_cap(w.configured_max_users, license_cap);
                            w.last_ping = Some(Instant::now());
                            w.conn_id = Some(conn_id);
                            w.closer = Some(Arc::clone(&closer));
                            w.tx = Some(tx.clone());
                            Ok((w.code, w.db_name.clone(), w.db_ip.clone(), w.world_type))
                        }
                    } else {
                        Err("Unknown WorldName")
                    }
                };
                if let Some(c) = old_closer {
                    c.notify_waiters();
                }

                match reg {
                    Ok((code, db_name, db_ip, world_type)) => {
                        registered_world = Some(code);
                        if tx.try_send(encode_open_world_success(
                            code,
                            &db_name,
                            &db_ip,
                            world_type,
                        )).is_err() {
                            break;
                        }
                        let _ = engine.repo.log_world_state(code, true).await;
                        engine.events.push_audit(
                            "WORLD_OPEN",
                            None,
                            Some(zone_ip.to_string()),
                            format!("World {code} ('{world_name}') registered"),
                        );
                        engine.events.notify_state_changed("world_open");
                    }
                    Err(err_msg) => {
                        let _ = tx.try_send(encode_open_world_failure(err_msg));
                        break;
                    }
                }
            }
            ZoneInbound::StartWorldRequest { gate_ip, gate_port } => {
                if let Some(wc) = registered_world {
                    let advertised = SocketAddrV4::new(Ipv4Addr::from(gate_ip), gate_port);
                    let (gate, accepted) = {
                        let mut worlds = engine.worlds.write();
                        let Some(index) = worlds.iter().position(|w| {
                            w.code == wc && w.open && w.tx.as_ref().is_some_and(|current| current.same_channel(&tx))
                        }) else {
                            break;
                        };
                        let gate = worlds[index].configured_gate.unwrap_or(advertised);
                        let accepted = usable_gate(gate) && !worlds.iter().any(|w| {
                            w.code != wc && w.configured_gate.or(w.gate) == Some(gate)
                        });
                        let w = &mut worlds[index];
                        w.service = accepted;
                        w.gate = accepted.then_some(gate);
                        w.last_ping = Some(Instant::now());
                        (gate, accepted)
                    };
                    engine.events.push_audit(
                        if accepted { "WORLD_START" } else { "WORLD_GATE_REJECTED" },
                        None,
                        Some(zone_ip.to_string()),
                        if accepted {
                            format!("World {wc} started game gate {gate} (advertised {advertised})")
                        } else {
                            format!("World {wc} stays offline: invalid or duplicate game gate {gate}")
                        },
                    );
                    engine.events.notify_state_changed("world_start");
                }
            }
            ZoneInbound::StopWorldRequest => {
                if let Some(wc) = registered_world {
                    if let Some(w) = engine.worlds.write().iter_mut().find(|w| w.code == wc) {
                        w.service = false;
                    }
                    engine.events.notify_state_changed("world_stop");
                }
            }
            ZoneInbound::TransAccountReport {
                gid_global,
                ret_code,
            } => {
                if registered_world.is_some_and(|wc| engine.gid_belongs_to_world(wc, gid_global)) {
                    engine.on_trans_account_report(gid_global, ret_code);
                }
            }
            ZoneInbound::EnterWorldRequest {
                gid_global,
                id_local,
                connect_ip: _,
            } => {
                if let Some(wc) = registered_world {
                    let ret = engine.on_enter_world(wc, gid_global, id_local);
                    if ret != 0 && tx.try_send(encode_enter_world_result(id_local, ret)).is_err() {
                        break;
                    }
                }
            }
            ZoneInbound::LogoutAccountRequest { gid_global } => {
                // A world may only log out sessions that are its own.
                if registered_world.is_some_and(|wc| engine.gid_belongs_to_world(wc, gid_global)) {
                    engine.on_logout_by_gid(gid_global).await;
                }
            }
            ZoneInbound::SelectAvatorReport {
                gid_global,
                char_name,
                avator_serial,
                level,
            } => {
                if registered_world.is_some_and(|wc| engine.gid_belongs_to_world(wc, gid_global)) {
                    engine.on_select_avator_report(gid_global, char_name, avator_serial, level);
                }
            }
            ZoneInbound::EnterLobbyReport { gid_global }
                if !registered_world.is_some_and(|wc| engine.gid_belongs_to_world(wc, gid_global)) => {}
            ZoneInbound::EnterLobbyReport { gid_global } => {
                if let Some(sess) = engine
                    .sessions_by_serial
                    .write()
                    .values_mut()
                    .find(|s| s.gid_global.index == gid_global.index)
                {
                    if let SessionPhase::InWorld { char_name, .. } = &mut sess.phase {
                        *char_name = None;
                    }
                }
            }
            ZoneInbound::UILockInitRequest {
                user_index,
                account_serial,
                uilock_pw,
                hint_index,
                hint_answer,
            } => {
                let res = engine
                    .repo
                    .uilock_init(account_serial, &uilock_pw, hint_index, &hint_answer)
                    .await;
                let code = match res {
                    Ok(UILockUpdateOutcome::Success) => 0,
                    Ok(UILockUpdateOutcome::AlreadyInitialized) => 1,
                    Ok(UILockUpdateOutcome::NotFound) => 2,
                    _ => 24,
                };
                if tx.try_send(encode_uilock_result(
                    acct_sub::UILOCK_INIT_RES,
                    code,
                    user_index,
                    &uilock_pw,
                    hint_index,
                    &hint_answer,
                )).is_err() {
                    break;
                }
            }
            ZoneInbound::UILockUpdateRequest {
                user_index,
                account_serial,
                uilock_pw,
                hint_index,
                hint_answer,
            } => {
                let res = engine
                    .repo
                    .uilock_update(account_serial, &uilock_pw, hint_index, &hint_answer)
                    .await;
                let code = match res {
                    Ok(UILockUpdateOutcome::Success) => 0,
                    Ok(UILockUpdateOutcome::NotInitialized) => 1,
                    Ok(UILockUpdateOutcome::NotFound) => 2,
                    _ => 24,
                };
                if tx.try_send(encode_uilock_result(
                    acct_sub::UILOCK_UPDATE_RES,
                    code,
                    user_index,
                    &uilock_pw,
                    hint_index,
                    &hint_answer,
                )).is_err() {
                    break;
                }
            }
            ZoneInbound::UILockRefreshRequest {
                account_serial,
                fail_cnt,
                find_pass_fail_cnt,
                gid_global: _,
            } => {
                let res = engine
                    .repo
                    .uilock_refresh(account_serial, fail_cnt, find_pass_fail_cnt)
                    .await;
                let too_many_failures = fail_cnt >= 5
                    || find_pass_fail_cnt >= 5
                    || matches!(res, Ok(UILockUpdateOutcome::TooManyFailures));
                let code = match res {
                    Ok(UILockUpdateOutcome::Success) => 0,
                    Ok(UILockUpdateOutcome::NotInitialized) => 1,
                    Ok(UILockUpdateOutcome::TooManyFailures) => 3,
                    _ => 2,
                };
                if too_many_failures {
                    let _ = engine
                        .repo
                        .ban_account(account_serial, 24, 0, "UILock failed 5 times", "System")
                        .await;
                    let _ = engine.force_kick_serial(account_serial).await;
                    engine.events.push_audit(
                        "UILOCK_AUTO_BAN",
                        None,
                        Some(zone_ip.to_string()),
                        format!(
                            "Auto-banned account serial {account_serial} for 24h after UILock failures (fail_cnt={fail_cnt}, find_pass_fail_cnt={find_pass_fail_cnt})"
                        ),
                    );
                }
                if tx.try_send(encode_uilock_refresh_result(account_serial, code)).is_err() {
                    break;
                }
            }
            ZoneInbound::CashDbSettingRequest => {
                let cash = engine.config.read().cash_db_info.clone();
                if tx.try_send(encode_cashdb_setting_result(
                    &cash.ip,
                    &cash.dsn,
                    &cash.db_name,
                    &cash.account,
                    &cash.password,
                    cash.port,
                )).is_err() {
                    break;
                }
            }
            ZoneInbound::WorldServiceReport { before: _, after } => {
                if let Some(wc) = registered_world {
                    if let Some(w) = engine.worlds.write().iter_mut().find(|w| w.code == wc) {
                        w.service = after;
                    }
                    engine.events.notify_state_changed("world_service_report");
                }
            }
            ZoneInbound::UserNumReport {
                avg,
                max,
                bellato,
                cora,
                accretia,
                log_date: _,
            } => {
                if let Some(wc) = registered_world {
                    let world_name = {
                        let mut worlds = engine.worlds.write();
                        if let Some(w) = worlds.iter_mut().find(|w| w.code == wc) {
                            w.bellato_users = bellato;
                            w.cora_users = cora;
                            w.accretia_users = accretia;
                            w.last_ping = Some(Instant::now());
                            w.name.clone()
                        } else {
                            format!("World-{wc}")
                        }
                    };
                    let _ = engine
                        .repo
                        .log_population(avg, max, bellato, cora, accretia, &world_name)
                        .await;
                }
            }
            ZoneInbound::UserBlockRequest {
                block_type,
                period,
                gid_target,
                cid_gm,
                reason,
                writer,
                account_serial,
            } => {
                let kind = if block_type == 1 { 1 } else { 0 };
                let ok = engine
                    .repo
                    .ban_account(account_serial, period, kind, &reason, &writer)
                    .await
                    .is_ok();
                let res_code = if ok { 0 } else { 1 };
                if tx.try_send(encode_user_block_result(
                    res_code,
                    ClId {
                        index: gid_target.index as u16,
                        serial: gid_target.serial,
                    },
                    cid_gm,
                    account_serial,
                    1,
                )).is_err() {
                    break;
                }
            }
            ZoneInbound::FireguardBlockRequest { .. }
            | ZoneInbound::FireguardDivideBlockRequest { .. }
            | ZoneInbound::ApexBlockRequest { .. }
            | ZoneInbound::HolyQuestReport { .. }
            | ZoneInbound::HolyQuestNowReport { .. }
            | ZoneInbound::Unknown { .. } => {}
        }
    }

    if !writer_done {
        writer.abort();
        let _ = writer.await;
    }
    if let Some(wc) = registered_world {
        cleanup_disconnected_world(&engine, wc, Some(conn_id), Some(&tx)).await;
    }
    drop(tx);
}

pub async fn cleanup_disconnected_world(
    engine: &Arc<AuthEngine>,
    world_code: u8,
    expected_conn_id: Option<u64>,
    expected_tx: Option<&mpsc::Sender<RfFrame>>,
) {
    let old_closer = {
        let mut worlds = engine.worlds.write();
        let Some(w) = worlds.iter_mut().find(|w| w.code == world_code) else {
            return;
        };
        if !w.open {
            return;
        }
        if let Some(cid) = expected_conn_id {
            if w.conn_id != Some(cid) {
                return;
            }
        }
        if let Some(tx) = expected_tx {
            if !w.tx.as_ref().is_some_and(|cur| cur.same_channel(tx)) {
                return;
            }
        }
        w.open = false;
        w.service = false;
        w.bellato_users = 0;
        w.cora_users = 0;
        w.accretia_users = 0;
        w.tx = None;
        w.conn_id = None;
        w.closer.take()
    };
    if let Some(c) = old_closer {
        c.notify_waiters();
    }
    let orphaned: Vec<_> = {
        let mut sessions = engine.sessions_by_serial.write();
        let keys: Vec<u32> = sessions
            .iter()
            .filter_map(|(&ser, s)| match &s.phase {
                SessionPhase::InWorld { world_code: wc, .. } if *wc == world_code => Some(ser),
                SessionPhase::HandoverToWorld { world_code: wc, .. } if *wc == world_code => {
                    Some(ser)
                }
                _ => None,
            })
            .collect();
        keys.into_iter().filter_map(|k| sessions.remove(&k)).collect()
    };
    for sess in orphaned {
        let _ = engine.repo.set_user_online_state(sess.account_serial, false).await;
    }
    let _ = engine.repo.log_world_state(world_code, false).await;
    engine.events.push_audit(
        "WORLD_CLOSE",
        None,
        None,
        format!("World {world_code} disconnected; cleaned up world sessions"),
    );
    engine.events.notify_state_changed("world_close");
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::sync::atomic::AtomicUsize;

    struct WarnCounter {
        last_msg: Arc<Mutex<Option<String>>>,
    }

    impl tracing::field::Visit for WarnCounter {
        fn record_debug(&mut self, field: &tracing::field::Field, value: &dyn std::fmt::Debug) {
            if field.name() == "message" {
                *self.last_msg.lock() = Some(format!("{value:?}"));
            }
        }
    }

    struct WarnSubscriber {
        count: Arc<AtomicUsize>,
        last_msg: Arc<Mutex<Option<String>>>,
    }

    impl tracing::Subscriber for WarnSubscriber {
        fn enabled(&self, metadata: &tracing::Metadata<'_>) -> bool {
            *metadata.level() <= tracing::Level::WARN
        }
        fn new_span(&self, _span: &tracing::span::Attributes<'_>) -> tracing::span::Id {
            tracing::span::Id::from_u64(1)
        }
        fn record(&self, _span: &tracing::span::Id, _values: &tracing::span::Record<'_>) {}
        fn record_follows_from(&self, _span: &tracing::span::Id, _follows: &tracing::span::Id) {}
        fn event(&self, event: &tracing::Event<'_>) {
            if *event.metadata().level() == tracing::Level::WARN {
                self.count.fetch_add(1, Ordering::Relaxed);
                let mut visitor = WarnCounter {
                    last_msg: Arc::clone(&self.last_msg),
                };
                event.record(&mut visitor);
            }
        }
        fn enter(&self, _span: &tracing::span::Id) {}
        fn exit(&self, _span: &tracing::span::Id) {}
    }

    fn with_warn_capture<F: FnOnce()>(f: F) -> (usize, Option<String>) {
        let count = Arc::new(AtomicUsize::new(0));
        let last_msg = Arc::new(Mutex::new(None));
        let sub = WarnSubscriber {
            count: Arc::clone(&count),
            last_msg: Arc::clone(&last_msg),
        };
        tracing::subscriber::with_default(sub, f);
        let msg = last_msg.lock().clone();
        (count.load(Ordering::Relaxed), msg)
    }

    #[test]
    fn clamp_zone_max_users_enforces_2532_cap_and_warns_on_overflow() {
        let (warns_ok, _) = with_warn_capture(|| {
            assert_eq!(clamp_zone_max_users(2532), 2532);
            assert_eq!(clamp_zone_max_users(1000), 1000);
        });
        assert_eq!(warns_ok, 0);

        let (warns_over, msg_over) = with_warn_capture(|| {
            assert_eq!(clamp_zone_max_users(4032), 2532);
        });
        assert_eq!(warns_over, 1);
        assert!(msg_over.unwrap_or_default().contains("0x9E4"));

        let (warns_zero, _) = with_warn_capture(|| {
            assert_eq!(clamp_zone_max_users(0), 1);
        });
        assert_eq!(warns_zero, 1);
    }

    #[test]
    fn track_zone_ping_jitter_warns_only_above_threshold_and_resets_timestamp() {
        let mut recent = Instant::now() - Duration::from_secs(5);
        let (warns_recent, _) = with_warn_capture(|| {
            track_zone_ping_jitter(0, &mut recent);
        });
        assert_eq!(warns_recent, 0);
        assert!(recent.elapsed() < Duration::from_secs(1));

        let mut delayed = Instant::now() - Duration::from_secs(20);
        let (warns_delayed, msg_delayed) = with_warn_capture(|| {
            track_zone_ping_jitter(0, &mut delayed);
        });
        assert_eq!(warns_delayed, 1);
        assert!(msg_delayed
            .unwrap_or_default()
            .contains("ZoneServer [20, 1] heartbeat delayed"));
        assert!(delayed.elapsed() < Duration::from_secs(1));
    }
}
