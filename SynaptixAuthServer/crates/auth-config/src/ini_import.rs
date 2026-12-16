//! Legacy C++ `.ini` importer (`AccountSystem.ini`, `LoginSystem.ini`,
//! `BlockIPList.ini`, `Login_Filter_Dev.ini`). `rfacc.ini` (legacy billing DSN) is
//! not imported: billing lives in the PostgreSQL auth database.

use std::collections::HashMap;
use std::net::Ipv4Addr;
use std::path::Path;

use crate::{AuthServerConfig, WorldEntryConfig};

/// Minimal case-insensitive Win32-style `.ini` parser supporting `;` and `#` comments.
#[derive(Debug, Default)]
pub struct IniFile {
    sections: HashMap<String, HashMap<String, String>>,
}

impl IniFile {
    pub fn parse(text: &str) -> Self {
        let mut ini = Self::default();
        let mut current = String::new();
        for raw_line in text.lines() {
            let line = raw_line.trim();
            if line.is_empty() || line.starts_with(';') || line.starts_with('#') {
                continue;
            }
            if line.starts_with('[') && line.ends_with(']') {
                current = line[1..line.len() - 1].trim().to_ascii_lowercase();
                ini.sections.entry(current.clone()).or_default();
                continue;
            }
            if let Some((k, v)) = line.split_once('=') {
                let key = k.trim().to_ascii_lowercase();
                let val = v.trim().to_owned();
                ini.sections
                    .entry(current.clone())
                    .or_default()
                    .insert(key, val);
            }
        }
        ini
    }

    pub fn get(&self, section: &str, key: &str) -> Option<&str> {
        self.sections
            .get(&section.to_ascii_lowercase())?
            .get(&key.to_ascii_lowercase())
            .map(String::as_str)
    }

    pub fn get_non_sentinel(&self, section: &str, key: &str) -> Option<&str> {
        let v = self.get(section, key)?.trim();
        if v.is_empty() || v.eq_ignore_ascii_case("X") || v.eq_ignore_ascii_case("None") {
            None
        } else {
            Some(v)
        }
    }
}

#[derive(Debug, Default)]
pub struct ImportedIniBundle {
    pub config: AuthServerConfig,
    pub blocked_ips: Vec<String>,
}

/// Imports available `.ini` files from a server directory (supporting both root and `Initialize/` layouts).
pub fn import_from_dir(dir: &Path) -> ImportedIniBundle {
    import_from_dir_with_max_users(dir, crate::MAX_WORLD_USERS)
}

/// Imports available `.ini` files from a server directory while enforcing
/// `1 <= max_users <= min(2532, max_users_cap)` on every imported world.
pub fn import_from_dir_with_max_users(dir: &Path, max_users_cap: u32) -> ImportedIniBundle {
    let mut cfg = AuthServerConfig::default();
    let mut blocked_ips = Vec::new();

    let read_opt = |rel1: &str, rel2: &str| -> Option<IniFile> {
        let p1 = dir.join(rel1);
        let p2 = dir.join(rel2);
        let content = std::fs::read_to_string(&p1)
            .or_else(|_| std::fs::read_to_string(&p2))
            .ok()?;
        Some(IniFile::parse(&content))
    };

    if let Some(acc) = read_opt("Initialize/AccountSystem.ini", "AccountSystem.ini") {
        if let Some(nation) = acc.get_non_sentinel("System", "NationCode") {
            cfg.server.nation_code = nation.to_owned();
        }

        if let Some(ip) = acc.get_non_sentinel("DB_INFO", "IP") {
            cfg.cash_db_info.ip = ip.to_owned();
        }
        if let Some(db) = acc.get_non_sentinel("DB_INFO", "DBName") {
            cfg.cash_db_info.db_name = db.to_owned();
        }
        if let Some(dsn) = acc.get_non_sentinel("DB_INFO", "DSN") {
            cfg.cash_db_info.dsn = dsn.to_owned();
        } else {
            cfg.cash_db_info.dsn = cfg.cash_db_info.db_name.clone();
        }
        if let Some(a) = acc.get_non_sentinel("DB_INFO", "Acc") {
            cfg.cash_db_info.account = a.to_owned();
        }
        if let Some(pw) = acc.get("DB_INFO", "PW") {
            if !pw.eq_ignore_ascii_case("None") {
                cfg.cash_db_info.password = pw.to_owned();
            }
        }
        if let Some(port) = acc.get("DB_INFO", "Port").and_then(|s| s.parse::<u32>().ok()) {
            cfg.cash_db_info.port = port;
        }

        let num = acc
            .get("World", "WorldSet_Num")
            .and_then(|s| s.parse::<usize>().ok())
            .unwrap_or(0)
            .min(40);
        if num > 0 {
            let mut worlds = Vec::with_capacity(num);
            for i in 0..num {
                let name = acc
                    .get_non_sentinel("World", &format!("Name{i}"))
                    .unwrap_or("RF NOVUS")
                    .to_owned();
                let db_ip = acc
                    .get_non_sentinel("World", &format!("Address{i}"))
                    .unwrap_or("127.0.0.1")
                    .to_owned();
                let db_name = acc
                    .get_non_sentinel("World", &format!("DBName{i}"))
                    .unwrap_or("RF_World")
                    .to_owned();
                let world_type = acc
                    .get("World", &format!("Type{i}"))
                    .and_then(|s| s.parse::<u8>().ok())
                    .unwrap_or(0);
                let raw_max_users = acc
                    .get("World", &format!("MaxUser{i}"))
                    .and_then(|s| s.parse::<u32>().ok())
                    .unwrap_or(crate::MAX_WORLD_USERS);
                let max_users = crate::clamp_world_max_users(raw_max_users, max_users_cap);
                worlds.push(WorldEntryConfig {
                    code: i as u8,
                    name,
                    db_ip,
                    db_name,
                    world_type,
                    max_users,
                    gate: None,
                });
            }
            cfg.worlds = worlds;
        }
    }

    if let Some(login) = read_opt("Initialize/LoginSystem.ini", "LoginSystem.ini") {
        if let Some(max_u) = login
            .get("System", "MaxUserLimit")
            .and_then(|s| s.parse::<usize>().ok())
        {
            cfg.server.max_login_clients = max_u.clamp(1, 5120);
        }
        if let Some(chk) = login.get("CHECK ADDRESS", "CHECK") {
            cfg.security.check_db_block_ip = chk.eq_ignore_ascii_case("TRUE");
        }
    }

    if let Some(blk) = read_opt("Initialize/BlockIPList.ini", "BlockIPList.ini") {
        let num = blk
            .get("IPAddress", "FilterNum")
            .and_then(|s| s.parse::<usize>().ok())
            .unwrap_or(0);
        for i in 0..num {
            if let Some(ip) = blk.get_non_sentinel("IPAddress", &format!("Filter{i}")) {
                if ip.parse::<Ipv4Addr>().is_ok() {
                    blocked_ips.push(ip.to_owned());
                }
            }
        }
    }

    if let Some(dev) = read_opt("Initialize/Login_Filter_Dev.ini", "Login_Filter_Dev.ini") {
        let num = dev
            .get("IPAddress", "FilterNum")
            .and_then(|s| s.parse::<usize>().ok())
            .unwrap_or(0);
        let mut dev_cidrs = Vec::new();
        for i in 0..num {
            if let Some(ip_str) = dev.get_non_sentinel("IPAddress", &format!("Filter{i}")) {
                if let Ok(ip) = ip_str.parse::<Ipv4Addr>() {
                    let oct = ip.octets();
                    let range = dev
                        .get("IPAddress", &format!("FilterRange{i}"))
                        .and_then(|s| s.parse::<u8>().ok())
                        .unwrap_or(oct[3]);
                    if range == 255 && oct[3] == 0 {
                        dev_cidrs.push(format!("{}.{}.{}.0/24", oct[0], oct[1], oct[2]));
                    } else if range == oct[3] {
                        dev_cidrs.push(format!("{ip}/32"));
                    } else {
                        for last in oct[3]..=range {
                            dev_cidrs.push(format!("{}.{}.{}.{last}/32", oct[0], oct[1], oct[2]));
                        }
                    }
                }
            }
        }
        if !dev_cidrs.is_empty() {
            cfg.security.dev_account_allowed_cidrs = dev_cidrs;
        }
    }

    cfg.ensure_api_token();
    ImportedIniBundle {
        config: cfg,
        blocked_ips,
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn imports_account_login_rfacc_and_blocklist_inis() {
        let dir = std::env::temp_dir().join(format!("synaptix_ini_test_{}", std::process::id()));
        let init = dir.join("Initialize");
        std::fs::create_dir_all(&init).unwrap();

        std::fs::write(
            init.join("AccountSystem.ini"),
            "[System]\nNationCode = RU\n[Database]\nAccountDB_Machine = 10.0.0.5\nAccountDB_Name = RF_USER\nAccountDB_User = rfrus\n[World]\nWorldSet_Num = 1\nName0 = RF NOVUS\nAddress0 = 10.0.0.6\nDBName0 = RF_World\nType0 = 0\nMaxUser0 = 2500\n",
        )
        .unwrap();
        std::fs::write(
            init.join("LoginSystem.ini"),
            "[System]\nMaxUserLimit=1024\n[CHECK ADDRESS]\nCHECK=TRUE\n",
        )
        .unwrap();
        std::fs::write(
            dir.join("rfacc.ini"),
            "[RF Setting]\nServer=10.0.0.7\nPort=1433\nDSN=RF_BILLING\nUser ID=bill\nPassword=pw\n",
        )
        .unwrap();
        std::fs::write(
            init.join("BlockIPList.ini"),
            "[IPAddress]\nFilterNum=1\nFilter0=192.168.1.99\n",
        )
        .unwrap();

        let bundle = import_from_dir(&dir);
        assert_eq!(bundle.config.worlds.len(), 1);
        assert_eq!(bundle.config.worlds[0].name, "RF NOVUS");
        assert_eq!(bundle.config.worlds[0].max_users, 2500);
        assert_eq!(bundle.config.server.max_login_clients, 1024);
        assert!(bundle.config.security.check_db_block_ip);
        assert_eq!(bundle.blocked_ips, vec!["192.168.1.99".to_owned()]);

        let _ = std::fs::remove_dir_all(&dir);
    }

    #[test]
    fn ini_import_enforces_max_users_clamping_for_zero_overflow_and_license_cap() {
        let dir = std::env::temp_dir().join(format!("synaptix_ini_clamp_{}", std::process::id()));
        let init = dir.join("Initialize");
        std::fs::create_dir_all(&init).unwrap();

        std::fs::write(
            init.join("AccountSystem.ini"),
            "[World]\nWorldSet_Num = 3\nName0 = W0\nMaxUser0 = 0\nName1 = W1\nMaxUser1 = 5000\nName2 = W2\nMaxUser2 = 1200\n",
        )
        .unwrap();

        let default_cap = import_from_dir(&dir);
        assert_eq!(default_cap.config.worlds[0].max_users, 1);
        assert_eq!(default_cap.config.worlds[1].max_users, 2532);
        assert_eq!(default_cap.config.worlds[2].max_users, 1200);

        let licensed_cap = import_from_dir_with_max_users(&dir, 500);
        assert_eq!(licensed_cap.config.worlds[0].max_users, 1);
        assert_eq!(licensed_cap.config.worlds[1].max_users, 500);
        assert_eq!(licensed_cap.config.worlds[2].max_users, 500);

        let over_cap = import_from_dir_with_max_users(&dir, 5000);
        assert_eq!(over_cap.config.worlds[1].max_users, 2532);

        let _ = std::fs::remove_dir_all(&dir);
    }

    #[test]
    fn sample_toml_and_license_config_defaults_parse_cleanly() {
        let sample_path = Path::new(env!("CARGO_MANIFEST_DIR"))
            .join("..")
            .join("..")
            .join("authserver.sample.toml");
        let text = std::fs::read_to_string(&sample_path).expect("authserver.sample.toml must exist");
        let cfg: AuthServerConfig = toml::from_str(&text).expect("sample TOML must parse");
        assert_eq!(cfg.license.customer_id, "");
        assert_eq!(cfg.license.cache_dir, "./Initialize/license_cache");
        assert_eq!(cfg.license.endpoint_url, None);
        assert_eq!(cfg.license.refresh_interval_secs, 21_600);
        assert_eq!(cfg.license.effective_refresh_interval_secs(), 21_600);

        let low = crate::LicenseConfig {
            refresh_interval_secs: 5,
            ..crate::LicenseConfig::default()
        };
        assert_eq!(low.effective_refresh_interval_secs(), 60);
    }
}
