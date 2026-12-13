//! Background reaper for handover timeouts (`120s`), idle lobby sessions (`600s`),
//! abandoned push-close sessions (`30s`), idle HTTP tokens, silent `ZoneServer`
//! ping timeouts (`120s`), and stale firewall counters.

use std::collections::HashSet;
use std::sync::Arc;
use std::time::{Duration, Instant};

use auth_proto::login_wire::encode_server_notify;
use tokio::task::JoinHandle;

use crate::engine::{AuthEngine, SessionPhase, LOBBY_IDLE_SECS};
use crate::zone_listener::cleanup_disconnected_world;

/// A push-close normally completes within 15 s; anything older lost its waiter.
const CLOSING_FOR_PUSH_MAX: Duration = Duration::from_secs(30);

pub fn spawn_reaper(engine: Arc<AuthEngine>) -> JoinHandle<()> {
    tokio::spawn(async move {
        let mut ticker = tokio::time::interval(Duration::from_secs(1));
        let mut tick: u64 = 0;
        loop {
            ticker.tick().await;
            tick = tick.wrapping_add(1);
            let now = Instant::now();
            let lobby_idle = Duration::from_secs(LOBBY_IDLE_SECS);

            // 1. Reap expired HandoverToWorld (120s), idle Lobby (600s), and
            //    ClosingForPush sessions whose waiter went away (30s).
            let expired_serials: Vec<u32> = {
                let sessions = engine.sessions_by_serial.read();
                sessions
                    .iter()
                    .filter_map(|(&ser, s)| match &s.phase {
                        SessionPhase::HandoverToWorld { selected_at, .. }
                            if now.duration_since(*selected_at) > Duration::from_secs(120) =>
                        {
                            Some(ser)
                        }
                        SessionPhase::Lobby { .. }
                            if now.duration_since(s.last_activity) > lobby_idle =>
                        {
                            Some(ser)
                        }
                        SessionPhase::ClosingForPush { started_at, .. }
                            if now.duration_since(*started_at) > CLOSING_FOR_PUSH_MAX =>
                        {
                            Some(ser)
                        }
                        _ => None,
                    })
                    .collect()
            };

            if !expired_serials.is_empty() {
                let mut removed = Vec::new();
                {
                    let mut sessions = engine.sessions_by_serial.write();
                    for ser in expired_serials {
                        if let Some(s) = sessions.remove(&ser) {
                            removed.push(s);
                        }
                    }
                }
                let removed_serials: HashSet<u32> =
                    removed.iter().map(|s| s.account_serial).collect();
                // A token whose Lobby session is gone can no longer select a world.
                engine
                    .http_sessions
                    .write()
                    .retain(|_, hs| hs.handed_off || !removed_serials.contains(&hs.account_serial));
                for s in removed {
                    if let SessionPhase::Lobby { login_conn_id } = s.phase {
                        if let Some(tx) = engine.login_senders.write().remove(&login_conn_id) {
                            let _ = tx.try_send(encode_server_notify(5));
                        }
                        engine.close_login_conn(login_conn_id);
                    }
                    let _ = engine.repo.set_user_online_state(s.account_serial, false).await;
                }
                engine.events.notify_state_changed("reaper");
            }

            // 2. Reap idle HTTP client sessions, together with the Lobby session of
            //    any token that never handed off to a world.
            let stale_lobby_serials: Vec<u32> = {
                let mut http = engine.http_sessions.write();
                let mut stale = Vec::new();
                http.retain(|_, hs| {
                    let keep = now.duration_since(hs.last_used) <= lobby_idle;
                    if !keep && !hs.handed_off {
                        stale.push(hs.account_serial);
                    }
                    keep
                });
                stale
            };
            for serial in stale_lobby_serials {
                let removed = {
                    let mut sessions = engine.sessions_by_serial.write();
                    match sessions.get(&serial) {
                        Some(s) if matches!(s.phase, SessionPhase::Lobby { .. }) => {
                            sessions.remove(&serial)
                        }
                        _ => None,
                    }
                };
                if removed.is_some() {
                    let _ = engine.repo.set_user_online_state(serial, false).await;
                    engine.events.notify_state_changed("reaper");
                }
            }

            // 3. Check silent ZoneServers (>120s without [20, 1] Ping)
            let timed_out_worlds: Vec<(u8, Option<u64>)> = {
                let worlds = engine.worlds.read();
                worlds
                    .iter()
                    .filter(|w| {
                        w.open
                            && w.last_ping
                                .map_or(false, |t| now.duration_since(t) > Duration::from_secs(120))
                    })
                    .map(|w| (w.code, w.conn_id))
                    .collect()
            };

            for (wc, conn_id) in timed_out_worlds {
                tracing::warn!("World {wc} timed out on ping (>120s); closing world");
                cleanup_disconnected_world(&engine, wc, conn_id, None).await;
            }

            // 4. Once a minute, drop idle firewall counters.
            if tick % 60 == 0 {
                engine.firewall.prune();
            }
        }
    })
}
