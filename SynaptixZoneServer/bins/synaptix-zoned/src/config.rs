//! TOML runtime configuration schema for `synaptix-zoned` (`zoneserver.toml` / `zoneserver.sample.toml`).

use std::collections::HashMap;
use std::net::{Ipv4Addr, SocketAddr};
use std::path::{Path, PathBuf};

use serde::{Deserialize, Serialize};
use thiserror::Error;
use zs_protocol::{
    WireMode, DEFAULT_CLIENT_VER_CHECK_KEY, MAX_PLAYER, PROTOCOL_VER_NATIVE_CLIENT_415,
    PROTOCOL_VER_DEFAULT_415,
};

#[derive(Debug, Error)]
pub enum ConfigError {
    #[error("failed reading config file `{path}`: {source}")]
    Io {
        path: PathBuf,
        source: std::io::Error,
    },
    #[error("TOML parse error in `{path}`: {source}")]
    Toml {
        path: PathBuf,
        source: Box<toml::de::Error>,
    },
    #[error("invalid world.tick_interval_ms {0} (must be 5..=1000 ms)")]
    InvalidTickInterval(u64),
    #[error("refusing to start with mock license bypass on non-loopback bind `{field} = {addr}` (bind to 127.0.0.1 for local dev)")]
    InsecurePublicMockBind {
        field: &'static str,
        addr: SocketAddr,
    },
}

#[derive(Debug, Clone, Default, Serialize, Deserialize)]
#[serde(default)]
pub struct ZoneServerConfig {
    pub world: WorldSection,
    pub network: NetworkSection,
    pub wire: WireSection,
    pub auth_link: AuthLinkSection,
    pub modsync: ModSyncSection,
    pub database: DatabaseSection,
    pub paths: PathsSection,
    pub license: LicenseSection,
    pub observability: ObservabilitySection,
    pub rates: RatesSection,
    pub gm: GmSection,
}

impl ZoneServerConfig {
    pub fn from_file(path: impl AsRef<Path>) -> Result<Self, ConfigError> {
        let p = path.as_ref().to_path_buf();
        let raw = std::fs::read_to_string(&p).map_err(|source| ConfigError::Io {
            path: p.clone(),
            source,
        })?;
        let cfg: Self = toml::from_str(&raw).map_err(|source| ConfigError::Toml {
            path: p,
            source: Box::new(source),
        })?;
        cfg.validate()?;
        Ok(cfg)
    }

    pub fn validate(&self) -> Result<(), ConfigError> {
        if !(5..=1_000).contains(&self.world.tick_interval_ms) {
            return Err(ConfigError::InvalidTickInterval(self.world.tick_interval_ms));
        }
        Ok(())
    }

    /// P0-6 security guard: refuses to start when `dev_mock_bypass` or `--dev-mock-license`
    /// is combined with any non-loopback listening socket (e.g., `0.0.0.0`).
    pub fn validate_mock_license_bind_guard(&self, cli_dev_mock: bool) -> Result<(), ConfigError> {
        if !(cli_dev_mock || self.license.dev_mock_bypass) {
            return Ok(());
        }
        if !self.network.gate_bind.ip().is_loopback() {
            return Err(ConfigError::InsecurePublicMockBind {
                field: "network.gate_bind",
                addr: self.network.gate_bind,
            });
        }
        if self.modsync.enabled && !self.modsync.bind.ip().is_loopback() {
            return Err(ConfigError::InsecurePublicMockBind {
                field: "modsync.bind",
                addr: self.modsync.bind,
            });
        }
        if !self.observability.http_bind.ip().is_loopback() {
            return Err(ConfigError::InsecurePublicMockBind {
                field: "observability.http_bind",
                addr: self.observability.http_bind,
            });
        }
        Ok(())
    }
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(default)]
pub struct WorldSection {
    pub world_name: String,
    pub world_type: u8,
    pub run_mode: u8,
    pub max_users: u32,
    pub tick_interval_ms: u64,
    pub aoi_dense_sector_threshold: usize,
    pub aoi_dense_sector_peer_cap: usize,
    pub aoi_dense_move_coalesce_ms: u64,
    pub mau_key_destroy_on_zero_hp: bool,
    /// `true` (default) follows `ReleaseType = Release` of `WorldInfo.ini`. `false` is for tests
    /// with few people: staff accounts can found a guild with two members.
    pub release_service_mode: bool,
    /// `BuyCashItemByGold` of `WorldInfo.ini`: the cash shop takes gold instead of cash.
    pub cash_items_by_gold: bool,
}

impl Default for WorldSection {
    fn default() -> Self {
        Self {
            world_name: "Novus".to_string(),
            world_type: 0,
            run_mode: 1,
            max_users: MAX_PLAYER as u32,
            tick_interval_ms: 50,
            aoi_dense_sector_threshold: 120,
            aoi_dense_sector_peer_cap: 150,
            aoi_dense_move_coalesce_ms: 200,
            mau_key_destroy_on_zero_hp: false,
            release_service_mode: true,
            cash_items_by_gold: false,
        }
    }
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(default)]
pub struct NetworkSection {
    pub gate_bind: SocketAddr,
    pub gate_public_ipv4: Ipv4Addr,
    pub gate_public_port: u16,
    pub max_packets_per_tick: usize,
    pub enable_speed_hack_check: bool,
}

impl Default for NetworkSection {
    fn default() -> Self {
        Self {
            gate_bind: SocketAddr::from(([0, 0, 0, 0], 27780)),
            gate_public_ipv4: Ipv4Addr::LOCALHOST,
            gate_public_port: 27780,
            max_packets_per_tick: 20,
            enable_speed_hack_check: true,
        }
    }
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(default)]
pub struct WireSection {
    pub mode: WireMode,
    pub accepted_protocol_versions: Vec<u32>,
    pub client_ver_check_key: String,
    pub require_hackshield_handshake: bool,
    pub require_uilock: bool,
    pub gate_atmosphere_sync_to_modern_clients: bool,
}

impl Default for WireSection {
    fn default() -> Self {
        Self {
            mode: WireMode::Vanilla415,
            accepted_protocol_versions: vec![PROTOCOL_VER_DEFAULT_415, PROTOCOL_VER_NATIVE_CLIENT_415],
            client_ver_check_key: DEFAULT_CLIENT_VER_CHECK_KEY.to_string(),
            require_hackshield_handshake: false,
            require_uilock: false,
            gate_atmosphere_sync_to_modern_clients: true,
        }
    }
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(default)]
pub struct AuthLinkSection {
    pub auth_addr: SocketAddr,
    pub reconnect_interval_ms: u64,
    pub ping_interval_ms: u64,
    pub population_report_interval_ms: u64,
    pub account_system_bin_path: String,
}

impl Default for AuthLinkSection {
    fn default() -> Self {
        Self {
            auth_addr: SocketAddr::from(([127, 0, 0, 1], 29000)),
            reconnect_interval_ms: 12_000,
            ping_interval_ms: 10_000,
            population_report_interval_ms: 60_000,
            account_system_bin_path: String::new(),
        }
    }
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(default)]
pub struct ModSyncSection {
    pub enabled: bool,
    pub bind: SocketAddr,
    pub strict_session_auth: bool,
}

impl Default for ModSyncSection {
    fn default() -> Self {
        Self {
            enabled: true,
            bind: SocketAddr::from(([0, 0, 0, 0], 10005)),
            strict_session_auth: true,
        }
    }
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(default)]
pub struct DatabaseSection {
    pub url: String,
    pub max_connections: u32,
    pub min_connections: u32,
    pub connect_timeout_secs: u64,
    pub autosave_interval_secs: u64,
    pub allow_in_memory_fallback: bool,
}

impl Default for DatabaseSection {
    fn default() -> Self {
        Self {
            url: "postgres://synaptix_user:CHANGE_ME_IN_LOCAL_TOML@127.0.0.1:5432/synaptix_auth"
                .to_string(),
            max_connections: 24,
            min_connections: 4,
            connect_timeout_secs: 10,
            autosave_interval_secs: 60,
            allow_in_memory_fallback: false,
        }
    }
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(default)]
pub struct PathsSection {
    pub rf_bin_dir: PathBuf,
}

impl Default for PathsSection {
    fn default() -> Self {
        Self {
            rf_bin_dir: PathBuf::from("../RFO_AoP_415/Server/Zoneserver/RF_Bin"),
        }
    }
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(default)]
pub struct LicenseSection {
    pub customer_id: String,
    pub license_url: String,
    pub cache_dir: String,
    pub refresh_interval_secs: u64,
    pub dev_mock_bypass: bool,
}

impl Default for LicenseSection {
    fn default() -> Self {
        Self {
            customer_id: "synaptix-dev".to_string(),
            license_url: String::new(),
            cache_dir: "./license_cache".to_string(),
            refresh_interval_secs: 21_600,
            dev_mock_bypass: false,
        }
    }
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(default)]
pub struct ObservabilitySection {
    pub http_bind: SocketAddr,
    pub log_filter: String,
    pub json_logs: bool,
    /// Optional persistent log file path (default `"logs/synaptix-zoned.log"`; empty disables file logging).
    pub log_file: String,
}

impl Default for ObservabilitySection {
    fn default() -> Self {
        Self {
            http_bind: SocketAddr::from(([127, 0, 0, 1], 28180)),
            log_filter: "info,synaptix_zoned=debug".to_string(),
            json_logs: false,
            log_file: "logs/synaptix-zoned.log".to_string(),
        }
    }
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(default)]
pub struct RatesSection {
    pub exp_rate: f32,
    pub animus_exp_rate: f32,
    pub pt_rate: f32,
    pub skill_force_rate: f32,
    pub drop_rate: f32,
    pub mining_rate: f32,
}

impl Default for RatesSection {
    fn default() -> Self {
        Self {
            exp_rate: 1.0,
            animus_exp_rate: 1.0,
            pt_rate: 1.0,
            skill_force_rate: 1.0,
            drop_rate: 1.0,
            mining_rate: 1.0,
        }
    }
}

#[derive(Debug, Clone, Default, Serialize, Deserialize)]
#[serde(default)]
pub struct GmSection {
    /// Custom GM command aliases (`alias = "canonical"`), e.g. `tp = "move"`.
    pub aliases: HashMap<String, String>,
    /// Minimum GM degree overrides (`canonical = 1..=4`), e.g. `chipwar = 3`.
    pub min_dgr: HashMap<String, u8>,
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn sample_toml_deserializes_and_validates_cleanly() {
        let sample_path = Path::new(env!("CARGO_MANIFEST_DIR"))
            .parent()
            .unwrap()
            .parent()
            .unwrap()
            .join("zoneserver.sample.toml");
        let cfg = ZoneServerConfig::from_file(&sample_path).unwrap();
        assert_eq!(cfg.world.max_users, 2532);
        assert_eq!(cfg.world.aoi_dense_sector_threshold, 120);
        assert_eq!(cfg.world.aoi_dense_sector_peer_cap, 150);
        assert_eq!(cfg.world.aoi_dense_move_coalesce_ms, 200);
        assert!(!cfg.world.mau_key_destroy_on_zero_hp);
        assert!(cfg.wire.gate_atmosphere_sync_to_modern_clients);
        assert_eq!(cfg.network.gate_public_port, 27780);
        assert_eq!(cfg.auth_link.auth_addr.port(), 29000);
        assert_eq!(cfg.modsync.bind.port(), 10005);
        assert_eq!(cfg.observability.log_file, "logs/synaptix-zoned.log");
    }
}
