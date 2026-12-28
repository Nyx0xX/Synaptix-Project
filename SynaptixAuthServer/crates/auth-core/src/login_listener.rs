//! Public Login Port (`10001`) async TCP listener (`[21, x]` + `[101, 0]` heartbeat).

use std::net::{Ipv4Addr, SocketAddr};
use std::sync::Arc;
use std::time::Duration;

use auth_crypto::crypt_key::{decode_cstr_field, CryptKey};
use auth_proto::frame::{RfFrame, RfFrameCodec};
use auth_proto::login_wire::{
    decode_login_inbound, encode_crypt_key_inform, encode_join_result, encode_login_result,
    encode_world_list, encode_world_list_error, login_ret, LoginInbound, LoginResultPayload,
    LOGIN_MAX_FRAME_SIZE,
};
use futures::{SinkExt, StreamExt};
use tokio::net::{TcpListener, TcpStream};
use tokio::sync::mpsc;
use tokio_util::codec::Framed;

use crate::engine::{AuthEngine, LOBBY_IDLE_SECS};
use crate::firewall::ConnectionPermit;

pub async fn serve_login_listener(engine: Arc<AuthEngine>, listener: TcpListener) {
    loop {
        let (stream, peer) = match listener.accept().await {
            Ok(v) => v,
            Err(e) => {
                tracing::error!("Login listener accept error: {e}");
                tokio::time::sleep(Duration::from_millis(50)).await;
                continue;
            }
        };

        let Some(ipv4) = crate::firewall::ip_to_ipv4_strict(peer.ip()) else {
            tracing::debug!("Rejected native IPv6 login connection from {}", peer.ip());
            drop(stream);
            continue;
        };

        match engine.firewall.try_acquire(ipv4) {
            Ok(permit) => {
                let eng = Arc::clone(&engine);
                tokio::spawn(async move {
                    handle_login_client(eng, stream, peer, ipv4, permit).await;
                });
            }
            Err(reason) => {
                tracing::debug!("TrafficGuard rejected login connection from {ipv4}: {reason}");
                drop(stream);
            }
        }
    }
}

async fn handle_login_client(
    engine: Arc<AuthEngine>,
    stream: TcpStream,
    _peer: SocketAddr,
    client_ip: Ipv4Addr,
    _permit: ConnectionPermit,
) {
    let _ = stream.set_nodelay(true);
    let conn_id = engine.next_login_conn_id();
    let framed = Framed::new(stream, RfFrameCodec::new(LOGIN_MAX_FRAME_SIZE));
    let (mut sink, mut stream_rx) = framed.split();
    let (tx, mut rx) = mpsc::channel::<RfFrame>(64);
    engine.register_login_sender(conn_id, tx.clone());
    let closer = engine.register_login_closer(conn_id);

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

    let mut crypt_key: Option<CryptKey> = None;
    let mut authed_serial: Option<u32> = None;
    let mut world_list_sent = false;
    let mut handed_off = false;
    let mut overlap_pending: Option<(String, u32)> = None;
    let mut manage_challenge_digest: Option<[u8; 32]> = None;
    let mut writer_done = false;
    // A connection that never authenticates is closed after the same 10 minutes the
    // reaper allows an idle Lobby session.
    let unauth_deadline = tokio::time::Instant::now() + Duration::from_secs(LOBBY_IDLE_SECS);

    loop {
        let res = tokio::select! {
            _ = closer.notified() => break,
            _ = &mut writer => {
                writer_done = true;
                break;
            }
            _ = tokio::time::sleep_until(unauth_deadline), if authed_serial.is_none() => break,
            r = stream_rx.next() => match r {
                Some(r) => r,
                None => break,
            },
        };
        let frame = match res {
            Ok(f) => f,
            Err(_) => {
                engine.firewall.on_malformed_packet(client_ip);
                break;
            }
        };

        if frame.is_keepalive() {
            continue;
        }

        let msg = match decode_login_inbound(&frame) {
            Ok(m) => m,
            Err(_) => {
                engine.firewall.on_malformed_packet(client_ip);
                if tx.try_send(encode_login_result(&LoginResultPayload {
                    ret_code: login_ret::WRONG_ACCOUNT_FORMAT,
                    account_serial: 0,
                    changed_pass: 0,
                    billing_type: 0,
                    is_adult: false,
                    block_reason: String::new(),
                })).is_err() {
                    break;
                }
                continue;
            }
        };

        match msg {
            LoginInbound::CryptKeyRequest => {
                let key = CryptKey::random();
                crypt_key = Some(key);
                if tx.try_send(encode_crypt_key_inform(key.plus, key.xor)).is_err() {
                    break;
                }
            }
            LoginInbound::JoinAccountRequest { enc_id, enc_pw } => {
                let Some(key) = crypt_key else {
                    break;
                };
                let dec_id = key.decrypt_field(&enc_id);
                let dec_pw = key.decrypt_field(&enc_pw);
                let (Some(id), Some(pw)) = (decode_cstr_field(&dec_id), decode_cstr_field(&dec_pw))
                else {
                    if tx.try_send(encode_join_result(28)).is_err() {
                        break;
                    }
                    continue;
                };
                let registration_open = engine.config.read().security.allow_public_registration;
                if !registration_open || !engine.firewall.try_register(client_ip) {
                    if tx.try_send(encode_join_result(1)).is_err() {
                        break;
                    }
                    continue;
                }
                match engine
                    .repo
                    .create_player_account(&id, &pw, true, std::net::IpAddr::V4(client_ip))
                    .await
                {
                    Ok(_) => {
                        if tx.try_send(encode_join_result(0)).is_err() {
                            break;
                        }
                    }
                    Err(_) => {
                        if tx.try_send(encode_join_result(1)).is_err() {
                            break;
                        }
                    }
                }
            }
            LoginInbound::LoginAccountRequest {
                enc_id,
                enc_pw,
                server_type: _,
            } => {
                let Some(key) = crypt_key else {
                    engine.firewall.on_malformed_packet(client_ip);
                    break;
                };
                let dec_id = key.decrypt_field(&enc_id);
                let dec_pw = key.decrypt_field(&enc_pw);
                let (Some(id), Some(pw)) = (decode_cstr_field(&dec_id), decode_cstr_field(&dec_pw))
                else {
                    if tx.try_send(encode_login_result(&LoginResultPayload {
                        ret_code: login_ret::WRONG_ACCOUNT_FORMAT,
                        account_serial: 0,
                        changed_pass: 0,
                        billing_type: 0,
                        is_adult: false,
                        block_reason: String::new(),
                    })).is_err() {
                        break;
                    }
                    continue;
                };

                // Optional ManageAuth challenge path
                if id.starts_with('#') {
                    let (challenge_frame, digest) = engine.start_manage_auth();
                    manage_challenge_digest = Some(digest);
                    if tx.try_send(challenge_frame).is_err() {
                        break;
                    }
                    continue;
                }

                let (reply, overlap) = engine
                    .handle_login(conn_id, std::net::IpAddr::V4(client_ip), &id, &pw)
                    .await;
                if let Some((ov_id, ov_serial)) = overlap {
                    overlap_pending = Some((ov_id, ov_serial));
                } else if reply.payload.first() == Some(&login_ret::SUCCESS) {
                    let ser = u32::from_le_bytes(reply.payload[1..5].try_into().unwrap());
                    authed_serial = Some(ser);
                    overlap_pending = None;
                }
                if tx.try_send(reply).is_err() {
                    break;
                }
            }
            LoginInbound::WorldListRequest { .. } => {
                let Some(serial) = authed_serial else {
                    if tx.try_send(encode_world_list_error(3)).is_err() {
                        break;
                    }
                    continue;
                };
                engine.touch_session(serial);
                if world_list_sent {
                    if tx.try_send(encode_world_list_error(31)).is_err() {
                        break;
                    }
                    continue;
                }
                world_list_sent = true;
                let delay_ms = engine.config.read().server.world_list_delay_ms;
                if delay_ms > 0 {
                    tokio::time::sleep(Duration::from_millis(delay_ms)).await;
                }
                let worlds = engine.build_world_list();
                if tx.try_send(encode_world_list(&worlds)).is_err() {
                    break;
                }
            }
            LoginInbound::SelectWorldRequest { world_index } => {
                let Some(serial) = authed_serial else {
                    continue;
                };
                if !world_list_sent {
                    if tx.try_send(auth_proto::login_wire::encode_select_world_result(
                        32,
                        [0; 4],
                        0,
                        [0; 4],
                    )).is_err() {
                        break;
                    }
                    continue;
                }
                let (reply, ok) = engine.handle_select_world(serial, world_index).await;
                if ok {
                    handed_off = true;
                }
                if tx.try_send(reply).is_err() {
                    break;
                }
            }
            LoginInbound::PushCloseRequest {
                enc_id,
                enc_pw,
                account_serial,
            } => {
                if overlap_pending.as_ref().map(|(_, s)| *s) != Some(account_serial) {
                    continue;
                }
                let Some(key) = crypt_key else {
                    break;
                };
                let dec_id = key.decrypt_field(&enc_id);
                let dec_pw = key.decrypt_field(&enc_pw);
                let (Some(id), Some(pw)) = (decode_cstr_field(&dec_id), decode_cstr_field(&dec_pw))
                else {
                    continue;
                };
                let reply = engine
                    .handle_push_close(std::net::IpAddr::V4(client_ip), &id, &pw, account_serial)
                    .await;
                overlap_pending = None;
                if tx.try_send(reply).is_err() {
                    break;
                }
            }
            LoginInbound::ManageAuthRequest { digest } => {
                if let Some(expected) = manage_challenge_digest.take() {
                    if tx.try_send(engine.verify_manage_auth(&expected, &digest)).is_err() {
                        break;
                    }
                }
            }
            LoginInbound::Unknown { .. } => {
                engine.firewall.on_malformed_packet(client_ip);
                break;
            }
        }
    }

    drop(tx);
    if !writer_done {
        writer.abort();
        let _ = writer.await;
    }
    engine
        .on_login_socket_closed(conn_id, authed_serial, handed_off)
        .await;
}
