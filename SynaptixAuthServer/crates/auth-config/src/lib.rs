//! Configuration schema (`authserver.toml`), legacy C++ `.ini` importer,
//! persistent `TrafficGuard` firewall rules, and Launcher Hub `remote.json` store.

pub mod ini_import;
pub mod stores;
pub mod worlds;

use std::net::SocketAddrV4;
use std::path::Path;

use rand::RngCore;
use serde::{Deserialize, Serialize};
use thiserror::Error;

#[derive(Debug, Error)]
pub enum ConfigError {
    #[error("I/O error: {0}")]
    Io(#[from] std::io::Error),
    #[error("TOML parse error: {0}")]
    TomlDe(#[from] toml::de::Error),
    #[error("TOML serialize error: {0}")]
    TomlSer(#[from] toml::ser::Error),
    #[error("JSON error: {0}")]
    Json(#[from] serde_json::Error),
    #[error("Crypto error: {0}")]
    Crypto(#[from] auth_crypto::CryptoError),
    #[error("Launcher signing key {0} is not a valid Ed25519 secret; restore it from backup, or delete it to generate a new key (a new key invalidates every deployed launcher)")]
    InvalidKeyFile(String),
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(default)]
pub struct AuthServerConfig {
    pub server: ServerSection,
    pub security: SecuritySection,
    pub database: DatabaseSection,
    pub cash_db_info: CashDbInfoSection,
    pub worlds: Vec<WorldEntryConfig>,
    pub launcher_hub: LauncherHubSection,
    pub alerts: AlertsSection,
    pub smtp: SmtpSection,
    pub license: LicenseConfig,
}

impl Default for AuthServerConfig {
    fn default() -> Self {
        Self {
            server: ServerSection::default(),
            security: SecuritySection::default(),
            database: DatabaseSection::default(),
            cash_db_info: CashDbInfoSection::default(),
            worlds: vec![WorldEntryConfig::default()],
            launcher_hub: LauncherHubSection::default(),
            alerts: AlertsSection::default(),
            smtp: SmtpSection::default(),
            license: LicenseConfig::default(),
        }
    }
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(default)]
pub struct ServerSection {
    pub nation_code: String,
    pub login_bind: String,
    pub zone_bind: String,
    pub api_bind: String,
    pub legacy_control_bind: String,
    pub enable_legacy_control: bool,
    pub external_login_open: bool,
    pub maintenance_mode: bool,
    pub world_list_delay_ms: u64,
    pub max_login_clients: usize,
    pub max_accounts: usize,
    pub account_key_path: String,
}

impl Default for ServerSection {
    fn default() -> Self {
        Self {
            nation_code: "RU".into(),
            login_bind: "0.0.0.0:10001".into(),
            zone_bind: "127.0.0.1:29000".into(),
            api_bind: "127.0.0.1:28080".into(),
            legacy_control_bind: "127.0.0.1:28000".into(),
            enable_legacy_control: false,
            external_login_open: true,
            maintenance_mode: false,
            world_list_delay_ms: 50,
            max_login_clients: 5120,
            max_accounts: 100_000,
            account_key_path: String::new(),
        }
    }
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(default)]
pub struct SecuritySection {
    pub api_bearer_token: String,
    pub bot_bearer_token: String,
    pub metrics_bearer_token: String,
    pub zone_hash_verify_override: bool,
    pub zone_allowed_cidrs: Vec<String>,
    pub dev_account_allowed_cidrs: Vec<String>,
    pub require_dev_ip_whitelist: bool,
    pub check_db_block_ip: bool,
    pub max_conns_per_ip: usize,
    pub max_conns_loopback: usize,
    pub max_accepts_per_sec: u32,
    pub max_auth_attempts_per_min: u32,
    pub auto_ban_minutes: u64,
    pub malformed_packet_ban_strikes: u32,
    pub firewall_store_path: String,
    pub audit_log_path: String,
    pub allow_public_registration: bool,
    pub trusted_proxy_cidrs: Vec<String>,
    pub max_auth_fails_per_account: u32,
    pub max_registrations_per_hour: u32,
    pub max_recovery_requests_per_hour: u32,
    pub cors_allowed_origins: Vec<String>,
    pub audit_log_max_bytes: u64,
    pub totp_encryption_key: String,
    /// Max simultaneous active game windows allowed per client HWID hash (`0` = unlimited).
    pub max_windows_per_hwid: usize,
    /// Require a valid client HWID hash on login when `max_windows_per_hwid > 0`.
    pub require_client_hwid: bool,
    /// Exempt staff/GM accounts (`!` prefix or `user_code == 1`) from window limits and HWID requirement.
    pub dev_hwid_exempt: bool,
}

impl Default for SecuritySection {
    fn default() -> Self {
        Self {
            api_bearer_token: String::new(),
            bot_bearer_token: String::new(),
            metrics_bearer_token: String::new(),
            zone_hash_verify_override: false,
            zone_allowed_cidrs: vec!["127.0.0.1/32".into()],
            dev_account_allowed_cidrs: vec!["127.0.0.1/32".into()],
            require_dev_ip_whitelist: true,
            check_db_block_ip: false,
            max_conns_per_ip: 15,
            max_conns_loopback: 64,
            max_accepts_per_sec: 30,
            max_auth_attempts_per_min: 20,
            auto_ban_minutes: 5,
            malformed_packet_ban_strikes: 3,
            firewall_store_path: "./Initialize/firewall_rules.json".into(),
            audit_log_path: "./logs/audit.jsonl".into(),
            allow_public_registration: true,
            trusted_proxy_cidrs: vec!["127.0.0.1/32".into()],
            max_auth_fails_per_account: 10,
            max_registrations_per_hour: 5,
            max_recovery_requests_per_hour: 5,
            cors_allowed_origins: vec![
                "http://127.0.0.1:5175".into(),
                "http://localhost:5175".into(),
                "tauri://localhost".into(),
                "http://tauri.localhost".into(),
                "https://tauri.localhost".into(),
                "https://panel.reforgedfaith.id".into(),
            ],
            audit_log_max_bytes: 50 * 1024 * 1024,
            totp_encryption_key: String::new(),
            max_windows_per_hwid: 1,
            require_client_hwid: false,
            dev_hwid_exempt: true,
        }
    }
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(default)]
pub struct AlertsSection {
    pub enabled: bool,
    pub discord_webhook_url: String,
    pub notify_zone_events: bool,
    pub notify_brute_force_ban: bool,
    pub notify_dev_ip_block: bool,
    pub notify_staff_login: bool,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(default)]
pub struct SmtpSection {
    pub enabled: bool,
    pub host: String,
    pub port: u16,
    pub username: String,
    pub password: String,
    pub from_email: String,
    pub from_name: String,
    pub use_starttls: bool,
    pub outbox_log_path: String,
}

impl Default for SmtpSection {
    fn default() -> Self {
        Self {
            enabled: false,
            host: String::new(),
            port: 587,
            username: String::new(),
            password: String::new(),
            from_email: "noreply@synaptix.local".into(),
            from_name: "Synaptix RF Online".into(),
            use_starttls: true,
            outbox_log_path: "./logs/mail_outbox.jsonl".into(),
        }
    }
}

impl Default for AlertsSection {
    fn default() -> Self {
        Self {
            enabled: false,
            discord_webhook_url: String::new(),
            notify_zone_events: true,
            notify_brute_force_ban: true,
            notify_dev_ip_block: true,
            notify_staff_login: true,
        }
    }
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(default)]
pub struct DatabaseSection {
    pub enabled: bool,
    pub host: String,
    pub port: u16,
    pub database: String,
    pub username: String,
    pub password: String,
    pub ssl_mode: String,
    pub pool_max_size: u32,
    pub auto_migrate: bool,
}

impl Default for DatabaseSection {
    fn default() -> Self {
        Self {
            enabled: true,
            host: "127.0.0.1".into(),
            port: 5432,
            database: "synaptix_auth".into(),
            username: "synaptix".into(),
            password: String::new(),
            ssl_mode: "prefer".into(),
            pool_max_size: 16,
            auto_migrate: true,
        }
    }
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(default)]
pub struct CashDbInfoSection {
    pub ip: String,
    pub dsn: String,
    pub db_name: String,
    pub account: String,
    pub password: String,
    pub port: u32,
}

impl Default for CashDbInfoSection {
    fn default() -> Self {
        Self {
            ip: "127.0.0.1".into(),
            dsn: "RF_USER".into(),
            db_name: "RF_USER".into(),
            account: "rfrusaccount".into(),
            password: String::new(),
            port: 1433,
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(default)]
pub struct WorldEntryConfig {
    pub code: u8,
    pub name: String,
    pub db_ip: String,
    pub db_name: String,
    pub world_type: u8,
    pub max_users: u32,
    /// Optional client-facing game gate. Legacy worlds use the ZoneServer advertisement.
    #[serde(skip_serializing_if = "Option::is_none")]
    pub gate: Option<SocketAddrV4>,
}

pub const MAX_WORLD_USERS: u32 = 2532;
pub const DEFAULT_LICENSE_REFRESH_SECS: u64 = 21_600;
pub const MIN_LICENSE_REFRESH_SECS: u64 = 60;
pub const DEFAULT_LICENSE_CACHE_DIR: &str = "./Initialize/license_cache";

/// Clamps a configured world `max_users` value to `1..=min(MAX_WORLD_USERS, max_cap)`.
/// Ensures `0` is never permitted and the native ZoneServer `0x9E4` (2532) cap is never exceeded.
#[inline]
pub fn clamp_world_max_users(configured: u32, max_cap: u32) -> u32 {
    let effective_cap = max_cap.clamp(1, MAX_WORLD_USERS);
    configured.clamp(1, effective_cap)
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(default)]
pub struct LicenseConfig {
    pub customer_id: String,
    pub cache_dir: String,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub endpoint_url: Option<String>,
    pub refresh_interval_secs: u64,
}

impl Default for LicenseConfig {
    fn default() -> Self {
        Self {
            customer_id: String::new(),
            cache_dir: DEFAULT_LICENSE_CACHE_DIR.into(),
            endpoint_url: None,
            refresh_interval_secs: DEFAULT_LICENSE_REFRESH_SECS,
        }
    }
}

impl LicenseConfig {
    /// Returns the effective background refresh interval in seconds (clamped `>= 60`).
    pub fn effective_refresh_interval_secs(&self) -> u64 {
        self.refresh_interval_secs.max(MIN_LICENSE_REFRESH_SECS)
    }

    pub fn trimmed_customer_id(&self) -> &str {
        self.customer_id.trim()
    }

    pub fn trimmed_cache_dir(&self) -> &str {
        let trimmed = self.cache_dir.trim();
        if trimmed.is_empty() {
            DEFAULT_LICENSE_CACHE_DIR
        } else {
            trimmed
        }
    }

    pub fn trimmed_endpoint_url(&self) -> Option<&str> {
        self.endpoint_url
            .as_deref()
            .map(str::trim)
            .filter(|s| !s.is_empty())
    }
}

impl Default for WorldEntryConfig {
    fn default() -> Self {
        Self {
            code: 0,
            name: "RF NOVUS".into(),
            db_ip: "127.0.0.1".into(),
            db_name: "RF_World".into(),
            world_type: 0,
            max_users: MAX_WORLD_USERS,
            gate: None,
        }
    }
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(default)]
pub struct LauncherHubSection {
    pub enabled: bool,
    pub remote_config_path: String,
    pub ed25519_secret_key_path: String,
}

impl Default for LauncherHubSection {
    fn default() -> Self {
        Self {
            enabled: true,
            remote_config_path: "./Initialize/launcher_remote.json".into(),
            ed25519_secret_key_path: "./Initialize/launcher_ed25519.key".into(),
        }
    }
}

impl AuthServerConfig {
    pub fn load_toml(path: &Path) -> Result<Self, ConfigError> {
        let text = std::fs::read_to_string(path)?;
        let mut cfg: Self = toml::from_str(&text)?;
        cfg.ensure_api_token();
        cfg.ensure_totp_key();
        Ok(cfg)
    }

    pub fn save_toml(&self, path: &Path) -> Result<(), ConfigError> {
        if let Some(parent) = path.parent() {
            if !parent.as_os_str().is_empty() {
                std::fs::create_dir_all(parent)?;
            }
        }
        let text = toml::to_string_pretty(self)?;
        stores::write_atomic_secret(path, text.as_bytes())?;
        Ok(())
    }

    pub fn ensure_api_token(&mut self) {
        if self.security.api_bearer_token.trim().is_empty() {
            let mut bytes = [0u8; 32];
            rand::rngs::OsRng.fill_bytes(&mut bytes);
            self.security.api_bearer_token = hex::encode(bytes);
        }
    }

    pub fn ensure_totp_key(&mut self) {
        if let Ok(env_val) = std::env::var("SYNAPTIX_TOTP_KEY") {
            if !env_val.trim().is_empty() {
                return;
            }
        }
        if self.security.totp_encryption_key.trim().is_empty() {
            let mut bytes = [0u8; 32];
            rand::rngs::OsRng.fill_bytes(&mut bytes);
            self.security.totp_encryption_key = hex::encode(bytes);
        }
    }

    /// Resolves the 32-byte AES-256-GCM key for TOTP secrets from `SYNAPTIX_TOTP_KEY`
    /// or `[security].totp_encryption_key`.
    pub fn resolve_totp_key(&self) -> Result<[u8; 32], ConfigError> {
        let raw = std::env::var("SYNAPTIX_TOTP_KEY")
            .ok()
            .map(|s| s.trim().to_owned())
            .filter(|s| !s.is_empty())
            .unwrap_or_else(|| self.security.totp_encryption_key.trim().to_owned());
        let bytes = hex::decode(&raw).map_err(|_| ConfigError::InvalidKeyFile("totp_encryption_key".into()))?;
        let arr: [u8; 32] = bytes
            .try_into()
            .map_err(|_| ConfigError::InvalidKeyFile("totp_encryption_key (must be 32 bytes / 64 hex chars)".into()))?;
        Ok(arr)
    }

    pub fn parsed_dev_cidrs(&self) -> Vec<ipnet::IpNet> {
        parse_cidrs(&self.security.dev_account_allowed_cidrs)
    }

    pub fn parsed_zone_cidrs(&self) -> Vec<ipnet::IpNet> {
        parse_cidrs(&self.security.zone_allowed_cidrs)
    }

    pub fn parsed_trusted_proxy_cidrs(&self) -> Vec<ipnet::IpNet> {
        parse_cidrs(&self.security.trusted_proxy_cidrs)
    }
}

pub fn parse_cidrs(items: &[String]) -> Vec<ipnet::IpNet> {
    parse_cidrs_checked(items).0
}

/// Parses CIDR / bare IP entries (IPv4 or IPv6), returning `(valid, rejected_raw_entries)`.
pub fn parse_cidrs_checked(items: &[String]) -> (Vec<ipnet::IpNet>, Vec<String>) {
    let mut out = Vec::new();
    let mut rejected = Vec::new();
    for item in items {
        let t = item.trim();
        if let Ok(net) = t.parse::<ipnet::IpNet>() {
            out.push(net);
        } else if let Ok(ip) = t.parse::<std::net::IpAddr>() {
            let norm = match ip {
                std::net::IpAddr::V4(v4) => std::net::IpAddr::V4(v4),
                std::net::IpAddr::V6(v6) => match v6.to_ipv4_mapped() {
                    Some(v4) => std::net::IpAddr::V4(v4),
                    None => std::net::IpAddr::V6(v6),
                },
            };
            out.push(ipnet::IpNet::from(norm));
        } else {
            rejected.push(item.clone());
        }
    }
    (out, rejected)
}
