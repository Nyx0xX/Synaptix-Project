//! `Synaptix/Launcher/Launcher.ini`: where the LoginServer is and how the world is overridden.
//! Same keys as the legacy launcher so an existing file keeps working.
use std::net::SocketAddr;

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

    /// The LoginServer address; `None` when `LoginIP` is not an IP literal.
    pub fn login_addr(&self) -> Option<SocketAddr> {
        format!("{}:{}", self.login_ip, self.login_port).parse().ok()
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    const REAL: &str = "; Synaptix Launcher Configuration\n[SETTINGS]\nCustCode=SYN-X\nLoginIP=127.0.0.1\nLoginPort=10001\nWorldIP=127.0.0.1\nWorldPort=27780\nNation=PH\nGameDir=D:\\Game\nOverrideWorld=true\n;gate1=Main,127.0.0.1,10001\n";

    #[test]
    fn reads_the_shipped_file() {
        let s = LauncherSettings::parse(REAL);
        assert_eq!(s.login_addr().unwrap().to_string(), "127.0.0.1:10001");
        assert_eq!((s.world_port, s.override_world, s.nation.as_str()), (27780, true, "PH"));
        assert_eq!(s.game_dir, r"D:\Game");
    }

    #[test]
    fn keys_are_case_insensitive_and_bad_values_keep_defaults() {
        let s = LauncherSettings::parse("loginip = 10.0.0.5\nLOGINPORT=abc\nOverrideWorld=0\n");
        assert_eq!(s.login_ip, "10.0.0.5");
        assert_eq!(s.login_port, 10001);
        assert!(!s.override_world);
    }

    #[test]
    fn hostname_is_not_an_address() {
        let s = LauncherSettings::parse("LoginIP=play.example.com");
        assert!(s.login_addr().is_none());
    }

    #[test]
    fn empty_file_gives_one_default_gate_and_no_theme() {
        let s = LauncherSettings::parse("");
        assert_eq!((s.gates.len(), s.gates[0].name.as_str(), s.theme.clone()), (1, "Main Gateway", None));
    }

    #[test]
    fn reads_theme_engine_and_gates_in_order() {
        let s = LauncherSettings::parse("Theme=ether-of-heaven\nClientEngine=NextGenX64\ngate10=C,3.3.3.3,3\ngate2=B,2.2.2.2,2\ngate1=A,1.1.1.1,1\ngate3=Broken\n;gate4=X,4.4.4.4,4\n");
        assert_eq!((s.theme.as_deref(), s.client_engine), (Some("ether-of-heaven"), ClientEngine::NextGenX64));
        assert_eq!(s.gates.iter().map(|g| g.name.as_str()).collect::<Vec<_>>(), ["A", "B", "C"]);
        assert_eq!(s.gates[0], Gate { name: "A".into(), ip: "1.1.1.1".into(), port: 1 });
        assert_eq!(LauncherSettings::parse("ClientEngine=Classic").client_engine, ClientEngine::Classic);
    }

    #[test]
    fn gate_precedence_is_file_then_remote_then_default() {
        let remote = [
            GateEntry { name: "Remote".into(), ip: "9.9.9.9".into(), port: 5 },
            GateEntry { name: " ".into(), ip: "1.1.1.1".into(), port: 5 },
            GateEntry { name: "NoPort".into(), ip: "1.1.1.1".into(), port: 0 },
        ];
        let plain = LauncherSettings::parse("LoginIP=2.2.2.2");
        assert_eq!(plain.effective_gates(&[]).len(), 1);
        let from_remote = plain.effective_gates(&remote);
        assert_eq!((from_remote.len(), from_remote[0].name.as_str()), (1, "Remote"));
        assert_eq!(LauncherSettings::parse("gate1=Mine,3.3.3.3,7").effective_gates(&remote)[0].name, "Mine");
    }
}
