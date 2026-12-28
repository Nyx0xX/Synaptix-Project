//! `Synaptix/Launcher/Launcher.ini`: where the LoginServer is and how the world is overridden.
//! Same keys as the legacy launcher so an existing file keeps working.
use std::net::{Ipv4Addr, SocketAddr, SocketAddrV4, ToSocketAddrs};

use serde::{Deserialize, Serialize};

use super::remote::GateEntry;

const DEFAULT_IP: &str = "127.0.0.1";
const DEFAULT_LOGIN_PORT: u16 = 10001;

#[derive(Debug, Clone, Copy, Default, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub enum ClientEngine {
    #[default]
    Classic,
    NextGenX64,
}

impl ClientEngine {
    pub fn parse(value: &str) -> Self {
        let v = value.trim();
        if v.eq_ignore_ascii_case("nextgenx64") || v.eq_ignore_ascii_case("nextgen") || v.eq_ignore_ascii_case("x64") {
            Self::NextGenX64
        } else {
            Self::Classic
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct LauncherSettings {
    pub login_ip: String,
    pub login_port: u16,
    pub override_world: bool,
    pub world_ip: String,
    pub world_port: u16,
    /// Two-letter country (`PH`) or a hex code; resolved in `process::default_set`.
    pub nation: String,
    /// Folder holding `RF_Online.bin`; empty means the launcher's own folder.
    pub game_dir: String,
    /// Theme pack id (`Theme=`); `None` means the default pack.
    pub theme: Option<String>,
    /// `RemoteConfigUrl=` of the signed remote config; `None` disables remote config.
    pub remote_url: Option<String>,
    /// `PatchUrl=`: base of the signed patch server (a remote config `patch_url` wins).
    pub patch_url: Option<String>,
    /// `PatchRequired=1`: refuse to start the game while the patch server is unreachable.
    pub patch_required: bool,
    /// `gateN=Name,IP,Port` lines in file order; one default gate when the file has none.
    pub gates: Vec<Gate>,
    /// True when the file itself lists `gateN=` lines (they then beat the remote config).
    pub gates_explicit: bool,
    /// `ClientEngine=Classic|NextGenX64`; defaults to `Classic`.
    pub client_engine: ClientEngine,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Gate {
    pub name: String,
    pub ip: String,
    pub port: u16,
}

impl Gate {
    fn parse(value: &str) -> Option<Self> {
        let mut parts = value.splitn(3, ',').map(str::trim);
        let (name, ip, port) = (parts.next()?, parts.next()?, parts.next()?);
        Some(Self { name: name.to_owned(), ip: ip.to_owned(), port: port.parse().ok()? })
    }
}

fn is_gate_key(key: &str) -> bool {
    key.strip_prefix("GATE").is_some_and(|n| !n.is_empty() && n.bytes().all(|b| b.is_ascii_digit()))
}

impl Default for LauncherSettings {
    fn default() -> Self {
        Self {
            login_ip: DEFAULT_IP.into(),
            login_port: DEFAULT_LOGIN_PORT,
            override_world: false,
            world_ip: DEFAULT_IP.into(),
            world_port: 0,
            nation: "PH".into(),
            game_dir: String::new(),
            theme: None,
            remote_url: None,
            patch_url: None,
            patch_required: false,
            gates: Vec::new(),
            gates_explicit: false,
            client_engine: ClientEngine::Classic,
        }
    }
}

/// Resolves a literal IPv4 address or DNS hostname to an IPv4 `SocketAddr` (IPv4 literal fast-path).
pub fn resolve_ipv4_addr(host: &str, port: u16) -> Option<SocketAddr> {
    let trimmed = host.trim();
    if trimmed.is_empty() || port == 0 {
        return None;
    }
    if let Ok(ip) = trimmed.parse::<Ipv4Addr>() {
        return Some(SocketAddr::V4(SocketAddrV4::new(ip, port)));
    }
    (trimmed, port).to_socket_addrs().ok()?.find(SocketAddr::is_ipv4)
}

/// Resolves a literal IPv4 address or DNS hostname to an `Ipv4Addr` (IPv4 literal fast-path).
pub fn resolve_ipv4(host: &str) -> Option<Ipv4Addr> {
    let trimmed = host.trim();
    if trimmed.is_empty() {
        return None;
    }
    if let Ok(ip) = trimmed.parse::<Ipv4Addr>() {
        return Some(ip);
    }
    (trimmed, 0u16).to_socket_addrs().ok()?.find_map(|a| match a {
        SocketAddr::V4(v4) => Some(*v4.ip()),
        SocketAddr::V6(_) => None,
    })
}

impl LauncherSettings {
    /// Lenient like the legacy reader: comments and unknown or malformed lines are ignored.
    pub fn parse(text: &str) -> Self {
        let mut s = Self::default();
        let mut gates: Vec<(u32, Gate)> = Vec::new();
        for line in text.lines().map(str::trim).filter(|l| !l.is_empty() && !l.starts_with([';', '['])) {
            let Some((key, value)) = line.split_once('=') else { continue };
            let value = value.trim();
            let key = key.trim().to_ascii_uppercase();
            if is_gate_key(&key) {
                if let (Ok(n), Some(g)) = (key[4..].parse(), Gate::parse(value)) {
                    gates.push((n, g));
                }
                continue;
            }
            match key.as_str() {
                "LOGINIP" => s.login_ip = value.to_owned(),
                "LOGINPORT" => s.login_port = value.parse().unwrap_or(s.login_port),
                "OVERRIDEWORLD" => s.override_world = value == "1" || value.eq_ignore_ascii_case("true"),
                "WORLDIP" => s.world_ip = value.to_owned(),
                "WORLDPORT" => s.world_port = value.parse().unwrap_or(s.world_port),
                "NATION" => s.nation = value.to_owned(),
                "GAMEDIR" => s.game_dir = value.to_owned(),
                "PATCHURL" if !value.is_empty() => s.patch_url = Some(value.to_owned()),
                "PATCHREQUIRED" => s.patch_required = value == "1" || value.eq_ignore_ascii_case("true"),
                "REMOTECONFIGURL" if !value.is_empty() => s.remote_url = Some(value.to_owned()),
                "THEME" if !value.is_empty() => s.theme = Some(value.to_owned()),
                "CLIENTENGINE" => s.client_engine = ClientEngine::parse(value),
                _ => {}
            }
        }
        gates.sort_by_key(|(n, _)| *n);
        s.gates = gates.into_iter().map(|(_, g)| g).collect();
        s.gates_explicit = !s.gates.is_empty();
        if s.gates.is_empty() {
            s.gates.push(Gate { name: "Main Gateway".into(), ip: s.login_ip.clone(), port: s.login_port });
        }
        s
    }

    /// Gates to show: the file's own `gateN=` lines win, then the signed remote config's list,
    /// then the single default gate. Remote entries without a name or port are dropped.
    pub fn effective_gates(&self, remote: &[GateEntry]) -> Vec<Gate> {
        let from_remote: Vec<Gate> = remote
            .iter()
            .filter(|g| !g.name.trim().is_empty() && g.port != 0)
            .map(|g| Gate { name: g.name.trim().to_owned(), ip: g.ip.trim().to_owned(), port: g.port })
            .collect();
        if self.gates_explicit || from_remote.is_empty() { self.gates.clone() } else { from_remote }
    }

    /// The LoginServer address, supporting literal IPv4 fast-path and DNS hostname resolution.
    pub fn login_addr(&self) -> Option<SocketAddr> {
        resolve_ipv4_addr(&self.login_ip, self.login_port)
    }
}

#[cfg(test)]
#[path = "launcher_ini_tests.rs"]
mod tests;
