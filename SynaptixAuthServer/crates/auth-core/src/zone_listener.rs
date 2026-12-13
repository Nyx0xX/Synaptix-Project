//! Private ZoneServer / Account Port (`29000`) async TCP listener (`[1, x]`, `[20, 1]`, `[50, x]`).

use std::net::{IpAddr, Ipv4Addr, SocketAddr, SocketAddrV4};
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
use tokio::net::{TcpListener, TcpStream};
use tokio::sync::mpsc;
use tokio_util::codec::Framed;

use crate::engine::{AuthEngine, SessionPhase};

pub async fn serve_zone_listener(engine: Arc<AuthEngine>, listener: TcpListener) {
    loop {
        let (stream, peer) = match listener.accept().await {
            Ok(v) => v,
            Err(e) => {
                tracing::error!("Zone listener accept error: {e}");
                tokio::time::sleep(Duration::from_millis(50)).await;
                continue;
            }
        };

        let ipv4 = match peer.ip() {
            IpAddr::V4(v4) => v4,
            IpAddr::V6(v6) => v6.to_ipv4_mapped().unwrap_or(Ipv4Addr::LOCALHOST),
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

        let eng = Arc::clone(&engine);
        tokio::spawn(async move {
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
    let framed = Framed::new(stream, RfFrameCodec::new(65535));
    let (mut sink, mut stream_rx) = framed.split();
    let (tx, mut rx) = mpsc::unbounded_channel::<RfFrame>();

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

    loop {
        // A failed heartbeat write means the link is dead: stop reading now so the
        // world slot is freed at once instead of after the 120 s ping timeout.
        let res = tokio::select! {
            _ = &mut writer => {
                writer_done = true;
                tracing::warn!("ZoneServer link to {zone_ip} is no longer writable; closing");
                break;
            }
            r = stream_rx.next() => match r {
                Some(r) => r,
                None => break,
            },
        };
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
                        w.last_ping = Some(Instant::now());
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
                if !engine.key_material.verify_world_hash(&hash) {
                    let _ = tx.send(encode_open_world_failure("Invalid World Hash"));
                    engine.events.push_audit(
                        "WORLD_HASH_FAIL",
                        None,
                        Some(zone_ip.to_string()),
                        format!("ZoneServer '{world_name}' failed g_cbHashVerify"),
                    );
                    break;
                }

                let reg = {
                    let mut worlds = engine.worlds.write();
                    if let Some(w) = worlds
                        .iter_mut()
                        .find(|w| w.name.eq_ignore_ascii_case(world_name.trim()))
                    {
                        if w.open {
                            Err("World already open")
                        } else {
                            w.open = true;
                            w.service = false;
                            w.gate = None;
                            w.run_mode = run_mode;
                            w.last_ping = Some(Instant::now());
                            w.tx = Some(tx.clone());
                            Ok((w.code, w.db_name.clone(), w.db_ip.clone(), w.world_type))
                        }
                    } else {
                        Err("Unknown WorldName")
                    }
                };

                match reg {
                    Ok((code, db_name, db_ip, world_type)) => {
                        registered_world = Some(code);
                        let _ = tx.send(encode_open_world_success(
                            code,
                            &db_name,
                            &db_ip,
                            world_type,
                        ));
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
                        let _ = tx.send(encode_open_world_failure(err_msg));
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
                    if ret != 0 {
                        let _ = tx.send(encode_enter_world_result(id_local, ret));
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
                let _ = tx.send(encode_uilock_result(
                    acct_sub::UILOCK_INIT_RES,
                    code,
                    user_index,
                    &uilock_pw,
                    hint_index,
                    &hint_answer,
                ));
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
                let _ = tx.send(encode_uilock_result(
                    acct_sub::UILOCK_UPDATE_RES,
                    code,
                    user_index,
                    &uilock_pw,
                    hint_index,
                    &hint_answer,
                ));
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
                let _ = tx.send(encode_uilock_refresh_result(account_serial, code));
            }
            ZoneInbound::CashDbSettingRequest => {
                let cash = engine.config.read().cash_db_info.clone();
                let _ = tx.send(encode_cashdb_setting_result(
                    &cash.ip,
                    &cash.dsn,
                    &cash.db_name,
                    &cash.account,
                    &cash.password,
                    cash.port,
                ));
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
                let _ = tx.send(encode_user_block_result(
                    res_code,
                    ClId {
                        index: gid_target.index as u16,
                        serial: gid_target.serial,
                    },
                    cid_gm,
                    account_serial,
                    1,
                ));
            }
            ZoneInbound::FireguardBlockRequest { .. }
            | ZoneInbound::FireguardDivideBlockRequest { .. }
            | ZoneInbound::ApexBlockRequest { .. }
            | ZoneInbound::HolyQuestReport { .. }
            | ZoneInbound::HolyQuestNowReport { .. }
            | ZoneInbound::Unknown { .. } => {}
        }
    }

    drop(tx);
    if !writer_done {
        writer.abort();
        let _ = writer.await;
    }
    if let Some(wc) = registered_world {
        cleanup_disconnected_world(&engine, wc).await;
    }
}

pub async fn cleanup_disconnected_world(engine: &Arc<AuthEngine>, world_code: u8) {
    {
        let mut worlds = engine.worlds.write();
        if let Some(w) = worlds.iter_mut().find(|w| w.code == world_code) {
            w.open = false;
            w.service = false;
            w.bellato_users = 0;
            w.cora_users = 0;
            w.accretia_users = 0;
            w.tx = None;
        }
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
