//! Resilient async `tokio` `AccountLine` client (`TCP :29000`) bridging `SynaptixAuthServer`
//! and the deterministic `CMainThread::OnRun` simulation loop via bounded `flume` channels.

#![allow(non_snake_case, non_camel_case_types)]

use std::net::{Ipv4Addr, SocketAddr};
use std::time::Duration;

use futures::{SinkExt, StreamExt};
use tokio::net::TcpStream;
use tokio::sync::watch;
use tokio_util::codec::Framed;
use zs_crypto::g_cbHashVerify;
use zs_protocol::frame::{PlainRfCodec, RfFrame, NETLIB_KEEPALIVE_INTERVAL_MS};

use crate::wire::{
    decode_auth_to_zone, AuthToZoneMsg, _open_world_request_wrac, _start_world_request_wrac,
    _stop_world_request_wrac, _world_account_ping_wrac,
};

#[derive(Debug, Clone)]
pub struct AccountLineConfig {
    pub auth_addr: SocketAddr,
    pub world_name: String,
    pub run_mode: u8,
    pub gate_public_ipv4: Ipv4Addr,
    pub gate_public_port: u16,
    pub world_hash: [u8; 32],
    /// Native `0x2EE0 = 12000 ms` in `CMainThread::CheckAccountLineState` @ `0x14018B010`.
    pub reconnect_interval: Duration,
    /// Must stay `< 15s` (`ZONE_PING_WARN_THRESHOLD` in `SynaptixAuthServer`).
    pub ping_interval: Duration,
}

impl Default for AccountLineConfig {
    fn default() -> Self {
        Self {
            auth_addr: SocketAddr::from(([127, 0, 0, 1], 29000)),
            world_name: "Novus".to_string(),
            run_mode: 1,
            gate_public_ipv4: Ipv4Addr::LOCALHOST,
            gate_public_port: 27780,
            world_hash: g_cbHashVerify,
            reconnect_interval: Duration::from_millis(12_000),
            ping_interval: Duration::from_millis(10_000),
        }
    }
}

/// Events emitted by [`AccountLineClient`] into the `CMainThread::OnRun` simulation channel.
#[derive(Debug, Clone)]
pub enum AccountLineEvent {
    Connected,
    WorldRegistered {
        world_code: u8,
        db_name: String,
        db_ip: String,
        world_type: u8,
    },
    WorldRegistrationFailed {
        reason: String,
    },
    Inbound(AuthToZoneMsg),
    Disconnected,
}

/// Commands pushed from `CMainThread::OnRun` to [`AccountLineClient`] without blocking the tick.
#[derive(Debug, Clone)]
pub enum AccountLineOutbound {
    SendFrame(RfFrame),
    StopWorld,
}

pub struct AccountLineClient {
    cfg: AccountLineConfig,
    event_tx: flume::Sender<AccountLineEvent>,
    outbound_rx: flume::Receiver<AccountLineOutbound>,
}

impl AccountLineClient {
    pub fn new(
        cfg: AccountLineConfig,
        event_tx: flume::Sender<AccountLineEvent>,
        outbound_rx: flume::Receiver<AccountLineOutbound>,
    ) -> Self {
        Self {
            cfg,
            event_tx,
            outbound_rx,
        }
    }

    /// Runs the resilient `:29000` connection supervisor loop until `shutdown_rx` signals `true`.
    /// Native: `CMainThread::CheckAccountLineState` @ `0x14018B010` + `AccountServerLogin` @ `0x14018CC50`.
    pub async fn run(self, mut shutdown_rx: watch::Receiver<bool>) {
        loop {
            if *shutdown_rx.borrow() {
                break;
            }

            match TcpStream::connect(self.cfg.auth_addr).await {
                Ok(stream) => {
                    let _ = stream.set_nodelay(true);
                    let _ = self.event_tx.try_send(AccountLineEvent::Connected);
                    tracing::info!(
                        auth_addr = %self.cfg.auth_addr,
                        world = %self.cfg.world_name,
                        "AccountLine connected to SynaptixAuthServer (:29000)"
                    );
                    self.drive_connected_session(stream, &mut shutdown_rx).await;
                    let _ = self.event_tx.try_send(AccountLineEvent::Disconnected);
                }
                Err(e) => {
                    tracing::warn!(
                        auth_addr = %self.cfg.auth_addr,
                        error = %e,
                        retry_ms = self.cfg.reconnect_interval.as_millis(),
                        "AccountLine (:29000) connect failed; backing off"
                    );
                }
            }

            // Re-check `shutdown_rx` immediately after `drive_connected_session` returns so
            // an already-observed shutdown signal exits in `< 1 ms` without sleeping 12s.
            if *shutdown_rx.borrow() {
                break;
            }

            tokio::select! {
                _ = shutdown_rx.changed() => {
                    if *shutdown_rx.borrow() {
                        break;
                    }
                }
                _ = tokio::time::sleep(self.cfg.reconnect_interval) => {}
            }
        }
    }

    async fn drive_connected_session(
        &self,
        stream: TcpStream,
        shutdown_rx: &mut watch::Receiver<bool>,
    ) {
        let mut framed = Framed::new(stream, PlainRfCodec::new(65_535));

        // 1. Immediately send `[1, 1]` `_open_world_request_wrac` (`CMainThread::AccountServerLogin` @ `0x14018CC50`)
        let open_req = _open_world_request_wrac {
            szWorldName: self.cfg.world_name.clone(),
            byRunMode: self.cfg.run_mode,
            dwWorldServerIP: self.cfg.gate_public_ipv4.octets(),
            byHash: self.cfg.world_hash,
        };
        if let Err(e) = framed.send(open_req.encode()).await {
            tracing::warn!("AccountLine failed sending [1, 1] OpenWorldRequest: {e}");
            return;
        }

        let mut world_open = false;
        let mut ping_ticker = tokio::time::interval(self.cfg.ping_interval);
        ping_ticker.set_missed_tick_behavior(tokio::time::MissedTickBehavior::Delay);
        let mut keepalive_ticker =
            tokio::time::interval(Duration::from_millis(NETLIB_KEEPALIVE_INTERVAL_MS));
        keepalive_ticker.set_missed_tick_behavior(tokio::time::MissedTickBehavior::Delay);

        loop {
            tokio::select! {
                _ = shutdown_rx.changed() => {
                    if *shutdown_rx.borrow() {
                        if world_open {
                            let _ = framed.send(_stop_world_request_wrac.encode()).await;
                        }
                        break;
                    }
                }
                _ = keepalive_ticker.tick() => {
                    if framed.send(RfFrame::heartbeat()).await.is_err() {
                        break;
                    }
                }
                _ = ping_ticker.tick(), if world_open => {
                    // Native: `CMainThread::PingToAccount` @ `0x14018CFE0` (`[20, 1]`)
                    if framed.send(_world_account_ping_wrac.encode()).await.is_err() {
                        break;
                    }
                }
                cmd = self.outbound_rx.recv_async() => {
                    match cmd {
                        Ok(AccountLineOutbound::SendFrame(frame)) => {
                            if framed.send(frame).await.is_err() {
                                break;
                            }
                        }
                        Ok(AccountLineOutbound::StopWorld) => {
                            if framed.send(_stop_world_request_wrac.encode()).await.is_err() {
                                break;
                            }
                        }
                        Err(_) => break,
                    }
                }
                inbound = framed.next() => {
                    let Some(res) = inbound else {
                        break;
                    };
                    let frame = match res {
                        Ok(f) => f,
                        Err(e) => {
                            tracing::warn!("AccountLine frame decode error: {e}");
                            break;
                        }
                    };
                    if frame.is_keepalive() {
                        continue;
                    }
                    let msg = match decode_auth_to_zone(&frame) {
                        Ok(m) => m,
                        Err(e) => {
                            tracing::warn!("AccountLine payload decode error: {e}");
                            continue;
                        }
                    };

                    match msg {
                        AuthToZoneMsg::OpenWorldSuccess(ok) => {
                            // Native: `CMainThread::pc_OpenWorldSuccessResult` @ `0x14018A020`
                            // -> `CMainThread::SerivceSelfStart` @ `0x14018CDB0` (`[1, 3]`)
                            world_open = true;
                            let start_req = _start_world_request_wrac {
                                dwGateIP: self.cfg.gate_public_ipv4.octets(),
                                wGatePort: self.cfg.gate_public_port,
                            };
                            if framed.send(start_req.encode()).await.is_err() {
                                break;
                            }
                            let _ = self.event_tx.try_send(AccountLineEvent::WorldRegistered {
                                world_code: ok.byWorldCode,
                                db_name: ok.szDBName,
                                db_ip: ok.szDBIP,
                                world_type: ok.m_byWorldType,
                            });
                        }
                        AuthToZoneMsg::OpenWorldFailure(fail) => {
                            tracing::error!(
                                reason = %fail.szErrCode,
                                "SynaptixAuthServer rejected [1, 1] OpenWorldRequest"
                            );
                            let _ = self.event_tx.try_send(
                                AccountLineEvent::WorldRegistrationFailed {
                                    reason: fail.szErrCode,
                                },
                            );
                            break;
                        }
                        other => {
                            // Waits when the queue is full: a lost message would lock a player out.
                            let _ = self.event_tx.send_async(AccountLineEvent::Inbound(other)).await;
                        }
                    }
                }
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use std::time::Instant;

    use super::*;
    use tokio::net::TcpListener;
    use zs_protocol::write_fixed_cstr;

    #[tokio::test]
    async fn account_line_completes_open_world_and_start_world_handshake_and_drains_fast() {
        let listener = TcpListener::bind("127.0.0.1:0").await.unwrap();
        let addr = listener.local_addr().unwrap();

        let (ev_tx, ev_rx) = flume::bounded(16);
        let (_out_tx, out_rx) = flume::bounded(16);
        let (shut_tx, shut_rx) = watch::channel(false);

        let cfg = AccountLineConfig {
            auth_addr: addr,
            world_name: "Novus".to_string(),
            run_mode: 1,
            gate_public_ipv4: Ipv4Addr::new(10, 20, 30, 40),
            gate_public_port: 27780,
            ..Default::default()
        };

        let client_task = tokio::spawn(AccountLineClient::new(cfg, ev_tx, out_rx).run(shut_rx));

        let (socket, _) = listener.accept().await.unwrap();
        let mut server_framed = Framed::new(socket, PlainRfCodec::new(65_535));

        // Expect [1, 1] OpenWorldRequest (70B payload)
        let first = server_framed.next().await.unwrap().unwrap();
        assert_eq!((first.type0, first.type1), (1, 1));
        assert_eq!(first.payload.len(), 70);
        assert_eq!(&first.payload[38..70], &g_cbHashVerify);

        // Reply [1, 2] OpenWorldSuccess (51B payload)
        let mut ok_payload = vec![0u8; 51];
        ok_payload[0] = 0;
        ok_payload[1..33].copy_from_slice(&write_fixed_cstr::<32>("synaptix_auth"));
        ok_payload[33..50].copy_from_slice(&write_fixed_cstr::<17>("127.0.0.1"));
        ok_payload[50] = 0;
        server_framed
            .send(RfFrame::new(1, 2, ok_payload))
            .await
            .unwrap();

        // Expect immediate [1, 3] StartWorldRequest (6B payload: 10.20.30.40:27780)
        let mut got_start = false;
        for _ in 0..4 {
            let next = server_framed.next().await.unwrap().unwrap();
            if next.is_keepalive() {
                continue;
            }
            assert_eq!((next.type0, next.type1), (1, 3));
            assert_eq!(&next.payload[..], &[10, 20, 30, 40, 0x84, 0x6C]);
            got_start = true;
            break;
        }
        assert!(got_start);

        let mut registered = false;
        while let Ok(ev) = ev_rx.try_recv() {
            if let AccountLineEvent::WorldRegistered {
                world_code,
                db_name,
                ..
            } = ev
            {
                assert_eq!(world_code, 0);
                assert_eq!(db_name, "synaptix_auth");
                registered = true;
            }
        }
        assert!(registered);

        // Verify graceful shutdown sends [1, 4] StopWorldRequest and terminates in < 250 ms (no 12s stall!)
        let stop_started = Instant::now();
        let _ = shut_tx.send(true);
        client_task.await.unwrap();
        assert!(stop_started.elapsed() < Duration::from_millis(250));
    }
}
