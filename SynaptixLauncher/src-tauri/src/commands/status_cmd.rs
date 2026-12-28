//! Live status: gate pings (every 3 s, `status://gates`) and faction counts.
use std::time::Duration;

use serde::Serialize;
use synaptix_core::config::launcher_ini::{resolve_ipv4_addr, Gate};
use synaptix_core::network::ping::{tcp_ping, PING_TIMEOUT};
use tauri::{AppHandle, Emitter, Manager, State};

use super::auth_cmd::settings;
use crate::app_state::AppState;

const GATE_PERIOD: Duration = Duration::from_secs(3);

#[derive(Debug, Clone, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct GateDto {
    pub id: String,
    pub name: String,
    pub ping_ms: Option<u32>,
}

/// Pings every gate in parallel; resolves literal IPv4 fast-path or DNS hostname.
fn ping_all(gates: &[Gate]) -> Vec<GateDto> {
    std::thread::scope(|scope| {
        let jobs: Vec<_> = gates
            .iter()
            .enumerate()
            .map(|(i, g)| {
                let addr = resolve_ipv4_addr(&g.ip, g.port);
                let handle = scope.spawn(move || addr.and_then(|a| tcp_ping(a, PING_TIMEOUT)));
                (i, g, handle)
            })
            .collect();
        jobs.into_iter()
            .map(|(i, g, h)| GateDto { id: i.to_string(), name: g.name.clone(), ping_ms: h.join().ok().flatten() })
            .collect()
    })
}

#[tauri::command]
pub async fn list_gates(state: State<'_, AppState>) -> Result<Vec<GateDto>, ()> {
    let remote = state.remote.lock().expect("remote lock").gates.clone();
    let gates = settings(&state).effective_gates(&remote);
    tauri::async_runtime::spawn_blocking(move || ping_all(&gates)).await.map_err(|_| ())
}

/// Background loop; re-reads `Launcher.ini` each round so edits apply without a restart.
pub fn start_gate_loop(app: AppHandle) {
    std::thread::spawn(move || loop {
        let exe_dir = app.state::<AppState>().exe_dir.clone();
        let remote = app.state::<AppState>().remote.lock().expect("remote lock").gates.clone();
        let dtos = ping_all(&crate::settings_source::load(&exe_dir).effective_gates(&remote));
        if app.emit("status://gates", dtos).is_err() {
            log::warn!("[Status] could not emit gate status");
        }
        std::thread::sleep(GATE_PERIOD);
    });
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::net::TcpListener;

    #[test]
    fn open_gate_has_a_ping_closed_and_bad_ones_do_not() {
        let l = TcpListener::bind("127.0.0.1:0").unwrap();
        let port = l.local_addr().unwrap().port();
        let gate = |n: &str, ip: &str, p: u16| Gate { name: n.into(), ip: ip.into(), port: p };
        let out = ping_all(&[
            gate("up", "127.0.0.1", port),
            gate("local_host", "localhost", port),
            gate("host", "nonexistent.invalid", 1),
            gate("bad", "x", 0),
        ]);
        assert!(out[0].ping_ms.is_some());
        assert!(out[1].ping_ms.is_some());
        assert!(out[2].ping_ms.is_none() && out[3].ping_ms.is_none());
        assert_eq!(out[0].id, "0");
    }
}
