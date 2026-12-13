//! Detached `synaptix-authd` daemon process supervisor for Windows VPS management.

use std::collections::HashSet;
use std::io::Read;
use std::net::{TcpStream, ToSocketAddrs};
use std::path::{Path, PathBuf};
use std::process::{Child, Command, Stdio};
use std::sync::Mutex;
use std::time::{Duration, SystemTime, UNIX_EPOCH};

use ed25519_dalek::{Signer, SigningKey};
use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};

#[cfg(windows)]
use std::os::windows::process::CommandExt;

#[cfg(windows)]
const CREATE_NO_WINDOW: u32 = 0x0800_0000;
#[cfg(windows)]
const DETACHED_PROCESS: u32 = 0x0000_0008;
#[cfg(windows)]
const CREATE_NEW_PROCESS_GROUP: u32 = 0x0000_0200;

const DEFAULT_PG_BIN_DIR: &str = r"D:\Apps\PostgreSQL\17\bin";
const DEFAULT_PG_DATA_DIR: &str = r"D:\Apps\PostgreSQL\17\data";

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct PanelBootstrap {
    pub api_url: String,
    pub api_token: String,
    pub daemon_exe: String,
    pub config_path: String,
    pub daemon_running: bool,
    pub managed_pid: Option<u32>,
    pub pg_running: bool,
    pub pg_bin_dir: String,
    pub pg_data_dir: String,
    pub bot_running: bool,
    pub bot_pid: Option<u32>,
    pub bot_script: String,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct BackupResult {
    pub file_path: String,
    pub size_bytes: u64,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct WorldBackupResult {
    pub file_path: String,
    pub size_bytes: u64,
    pub sha256: String,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct PatchPublishResult {
    pub version: String,
    pub file_count: usize,
    pub total_bytes: u64,
    pub manifest_path: String,
    pub sig_path: String,
    pub manifest_url: String,
    pub sig_hex: String,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct LauncherUpdatePublishResult {
    pub version: String,
    pub url: String,
    pub size: u64,
    pub sha256: String,
}

#[derive(Debug, Serialize, Deserialize)]
struct PatchManifest {
    schema: u32,
    #[serde(default)]
    revision: u64,
    generated: String,
    #[serde(default)]
    expires_at: u64,
    files: Vec<PatchManifestEntry>,
}

#[derive(Debug, Serialize, Deserialize)]
struct PatchManifestEntry {
    path: String,
    size: u64,
    sha256: String,
}

#[derive(Debug, Clone)]
struct DbConfig {
    host: String,
    port: u16,
    username: String,
    database: String,
    password: String,
}

pub struct DaemonSupervisor {
    child: Mutex<Option<Child>>,
    bot_child: Mutex<Option<Child>>,
}

impl Default for DaemonSupervisor {
    fn default() -> Self {
        Self {
            child: Mutex::new(None),
            bot_child: Mutex::new(None),
        }
    }
}

impl DaemonSupervisor {
    pub fn discover(&self) -> PanelBootstrap {
        let exe_dir = std::env::current_exe()
            .ok()
            .and_then(|p| p.parent().map(Path::to_path_buf))
            .unwrap_or_else(|| PathBuf::from("."));

        let daemon_exe = find_daemon_exe(&exe_dir);
        let config_path = find_config_path(&exe_dir, &daemon_exe);
        let authserver_dir = config_path
            .parent()
            .filter(|p| !p.as_os_str().is_empty())
            .map(Path::to_path_buf)
            .unwrap_or_else(|| PathBuf::from("."));
        let (api_bind, api_token) = read_api_from_toml(&config_path);
        let api_url = format!("http://{api_bind}");
        let daemon_running = is_port_listening(&api_bind);

        let db_cfg = read_db_from_toml(&config_path);
        let pg_addr = format!("{}:{}", db_cfg.host, db_cfg.port);
        let pg_running = is_port_listening(&pg_addr);
        let (pg_bin_dir, pg_data_dir) = detect_pg_dirs();

        let bot_script_path = find_bot_script(&authserver_dir);
        let bot_pid = detect_running_bot_pid(&authserver_dir, &self.bot_child);
        let bot_running = bot_pid.is_some();

        let managed_pid = self
            .child
            .lock()
            .ok()
            .and_then(|mut guard| {
                if let Some(c) = guard.as_mut() {
                    if let Ok(None) = c.try_wait() {
                        return Some(c.id());
                    }
                    *guard = None;
                }
                None
            });

        PanelBootstrap {
            api_url,
            api_token,
            daemon_exe: daemon_exe.display().to_string(),
            config_path: config_path.display().to_string(),
            daemon_running,
            managed_pid,
            pg_running,
            pg_bin_dir,
            pg_data_dir,
            bot_running,
            bot_pid,
            bot_script: if bot_script_path.exists() {
                bot_script_path.display().to_string()
            } else {
                String::new()
            },
        }
    }

    pub fn start(&self, mock_db: bool) -> Result<PanelBootstrap, String> {
        let mut info = self.discover();
        if info.daemon_running {
            return Ok(info);
        }

        if !mock_db && !info.pg_running && !info.pg_bin_dir.is_empty() && !info.pg_data_dir.is_empty() {
            info = self.start_postgres()?;
        }

        let daemon_path = PathBuf::from(&info.daemon_exe);
        if !daemon_path.exists() {
            return Err(format!("synaptix-authd executable not found at {}", daemon_path.display()));
        }

        let cfg_path = PathBuf::from(&info.config_path);
        let work_dir = cfg_path
            .parent()
            .filter(|p| !p.as_os_str().is_empty())
            .unwrap_or_else(|| Path::new("."));

        let mut cmd = Command::new(&daemon_path);
        cmd.current_dir(work_dir)
            .arg("--config")
            .arg(&cfg_path);
        if mock_db {
            cmd.arg("--mock-db");
        }

        #[cfg(windows)]
        {
            cmd.creation_flags(DETACHED_PROCESS | CREATE_NEW_PROCESS_GROUP);
        }

        let child = cmd.spawn().map_err(|e| format!("Failed to spawn synaptix-authd: {e}"))?;
        if let Ok(mut guard) = self.child.lock() {
            *guard = Some(child);
        }

        let api_addr = info.api_url.trim_start_matches("http://");
        for _ in 0..50 {
            if is_port_listening(api_addr) {
                break;
            }
            if let Ok(mut guard) = self.child.lock() {
                if let Some(c) = guard.as_mut() {
                    if let Ok(Some(status)) = c.try_wait() {
                        *guard = None;
                        return Err(format!(
                            "synaptix-authd exited immediately with status {status} (check logs/authd_stderr.log)"
                        ));
                    }
                }
            }
            std::thread::sleep(Duration::from_millis(200));
        }
        Ok(self.discover())
    }

    pub fn stop(&self) -> Result<PanelBootstrap, String> {
        if let Ok(mut guard) = self.child.lock() {
            if let Some(mut child) = guard.take() {
                let _ = child.kill();
                let _ = child.wait();
            }
        }
        Ok(self.discover())
    }

    pub fn start_discord_bot(&self) -> Result<PanelBootstrap, String> {
        let info = self.discover();
        if info.bot_running {
            return Ok(info);
        }

        let authserver_dir = resolve_authserver_dir(&info);
        let script_path = find_bot_script(&authserver_dir);
        if !script_path.exists() {
            return Err(format!("Discord bot script not found at {}", script_path.display()));
        }
        let bot_dir = script_path
            .parent()
            .filter(|p| !p.as_os_str().is_empty())
            .unwrap_or(&authserver_dir);

        let logs_dir = authserver_dir.join("logs");
        let _ = std::fs::create_dir_all(&logs_dir);
        let out_file = std::fs::OpenOptions::new()
            .create(true)
            .append(true)
            .open(logs_dir.join("discord_bot.log"))
            .map_err(|e| format!("Failed to open discord_bot.log: {e}"))?;
        let err_file = std::fs::OpenOptions::new()
            .create(true)
            .append(true)
            .open(logs_dir.join("discord_bot_err.log"))
            .map_err(|e| format!("Failed to open discord_bot_err.log: {e}"))?;

        let node_exe = find_node_exe();
        let mut cmd = Command::new(&node_exe);
        cmd.arg("bot.mjs")
            .current_dir(bot_dir)
            .stdout(Stdio::from(out_file))
            .stderr(Stdio::from(err_file));

        #[cfg(windows)]
        {
            cmd.creation_flags(DETACHED_PROCESS | CREATE_NEW_PROCESS_GROUP);
        }

        let child = cmd
            .spawn()
            .map_err(|e| format!("Failed to spawn Discord bot ({}): {e}", node_exe.display()))?;
        if let Ok(mut guard) = self.bot_child.lock() {
            *guard = Some(child);
        }

        for _ in 0..8 {
            if let Ok(mut guard) = self.bot_child.lock() {
                if let Some(c) = guard.as_mut() {
                    if let Ok(Some(status)) = c.try_wait() {
                        *guard = None;
                        return Err(format!(
                            "Discord bot exited immediately with status {status} (check logs/discord_bot_err.log)"
                        ));
                    }
                }
            }
            std::thread::sleep(Duration::from_millis(150));
        }
        Ok(self.discover())
    }

    pub fn stop_discord_bot(&self) -> Result<PanelBootstrap, String> {
        let info = self.discover();
        let authserver_dir = resolve_authserver_dir(&info);

        if let Ok(mut guard) = self.bot_child.lock() {
            if let Some(mut child) = guard.take() {
                let _ = child.kill();
                let _ = child.wait();
            }
        }

        let pid_path = authserver_dir.join("logs").join("discord_bot.pid");
        if let Ok(raw) = std::fs::read_to_string(&pid_path) {
            if let Ok(pid) = raw.trim().parse::<u32>() {
                if is_pid_running(pid) {
                    kill_pid(pid);
                }
            }
            let _ = std::fs::remove_file(&pid_path);
        }

        std::thread::sleep(Duration::from_millis(250));
        Ok(self.discover())
    }

    pub fn start_all_stack(&self, mock_db: bool) -> Result<PanelBootstrap, String> {
        let _ = self.start(mock_db)?;
        self.start_discord_bot()
    }

    pub fn stop_all_stack(&self) -> Result<PanelBootstrap, String> {
        let _ = self.stop_discord_bot();
        let info = self.stop()?;

        let api_addr = info.api_url.trim_start_matches("http://");
        for _ in 0..15 {
            if !is_port_listening(api_addr) {
                break;
            }
            std::thread::sleep(Duration::from_millis(200));
        }

        let _ = self.stop_postgres();
        Ok(self.discover())
    }

    pub fn start_postgres(&self) -> Result<PanelBootstrap, String> {
        let info = self.discover();
        if info.pg_running {
            return Ok(info);
        }
        let (pg_ctl, data_dir) = resolve_pg_ctl(&info)?;
        let authserver_dir = resolve_authserver_dir(&info);
        let logs_dir = authserver_dir.join("logs");
        let _ = std::fs::create_dir_all(&logs_dir);
        let raw_log = logs_dir.join("postgres.log").display().to_string();
        let log_file = PathBuf::from(raw_log.strip_prefix(r"\\?\").unwrap_or(&raw_log));
        let db_cfg = read_db_from_toml(Path::new(&info.config_path));
        let pg_addr = format!("{}:{}", db_cfg.host, db_cfg.port);

        let mut cmd = Command::new(&pg_ctl);
        cmd.arg("-D")
            .arg(&data_dir)
            .arg("-l")
            .arg(&log_file)
            .arg("-W")
            .arg("start")
            .stdin(Stdio::null())
            .stdout(Stdio::null())
            .stderr(Stdio::null());

        #[cfg(windows)]
        {
            // Keep CREATE_NO_WINDOW only (no DETACHED_PROCESS): pg_ctl spawns postgres via cmd.exe,
            // which terminates with 0xC000013A if detached from its hidden console.
            cmd.creation_flags(CREATE_NO_WINDOW);
        }

        // Never use Command::output() on pg_ctl: postgres.exe inherits pipe handles and blocks EOF forever.
        let mut child = cmd
            .spawn()
            .map_err(|e| format!("Failed to run pg_ctl start: {e}"))?;

        for _ in 0..240 {
            if is_pg_ready(&info.pg_bin_dir, &db_cfg, &pg_addr) {
                let _ = child.try_wait();
                return Ok(self.discover());
            }
            if let Ok(Some(status)) = child.try_wait() {
                if !status.success() {
                    return Err(format!(
                        "pg_ctl start failed ({status}); check {}",
                        log_file.display()
                    ));
                }
            }
            std::thread::sleep(Duration::from_millis(250));
        }

        Err(format!(
            "PostgreSQL did not become ready on {pg_addr} within 60s (check {})",
            log_file.display()
        ))
    }

    pub fn stop_postgres(&self) -> Result<PanelBootstrap, String> {
        let info = self.discover();
        if !info.pg_running {
            return Ok(info);
        }
        let (pg_ctl, data_dir) = resolve_pg_ctl(&info)?;

        let mut cmd = Command::new(&pg_ctl);
        cmd.arg("-D").arg(&data_dir).arg("stop").arg("-m").arg("fast");

        #[cfg(windows)]
        {
            cmd.creation_flags(CREATE_NO_WINDOW);
        }

        let output = cmd
            .output()
            .map_err(|e| format!("Failed to run pg_ctl stop: {e}"))?;
        if !output.status.success() {
            let stderr = String::from_utf8_lossy(&output.stderr);
            let stdout = String::from_utf8_lossy(&output.stdout);
            return Err(format!(
                "pg_ctl stop failed ({}): {} {}",
                output.status,
                stderr.trim(),
                stdout.trim()
            ));
        }

        std::thread::sleep(Duration::from_millis(200));
        Ok(self.discover())
    }

    pub fn backup_database(&self) -> Result<BackupResult, String> {
        let info = self.discover();
        if info.pg_bin_dir.is_empty() {
            return Err(format!(
                "PostgreSQL 17 bin directory not found (looked in {DEFAULT_PG_BIN_DIR}; set SYNAPTIX_PG_BIN to override)"
            ));
        }
        let pg_dump = Path::new(&info.pg_bin_dir).join("pg_dump.exe");
        if !pg_dump.exists() {
            return Err(format!("pg_dump.exe not found at {}", pg_dump.display()));
        }

        let cfg_path = PathBuf::from(&info.config_path);
        let db_cfg = read_db_from_toml(&cfg_path);
        let work_dir = cfg_path
            .parent()
            .filter(|p| !p.as_os_str().is_empty())
            .unwrap_or_else(|| Path::new("."));
        let backups_dir = work_dir.join("backups");
        std::fs::create_dir_all(&backups_dir)
            .map_err(|e| format!("Failed to create backups directory: {e}"))?;

        let ts = format_utc_timestamp();
        let dump_path = backups_dir.join(format!("synaptix_auth_{ts}.dump"));

        let mut cmd = Command::new(&pg_dump);
        cmd.arg("--format=custom")
            .arg("-h")
            .arg(&db_cfg.host)
            .arg("-p")
            .arg(db_cfg.port.to_string())
            .arg("-U")
            .arg(&db_cfg.username)
            .arg("-d")
            .arg(&db_cfg.database)
            .arg("-f")
            .arg(&dump_path);

        if !db_cfg.password.is_empty() {
            cmd.env("PGPASSWORD", &db_cfg.password);
        }

        #[cfg(windows)]
        {
            cmd.creation_flags(CREATE_NO_WINDOW);
        }

        let output = cmd
            .output()
            .map_err(|e| format!("Failed to run pg_dump.exe: {e}"))?;
        if !output.status.success() {
            let stderr = String::from_utf8_lossy(&output.stderr);
            return Err(format!(
                "pg_dump failed ({}): {}",
                output.status,
                stderr.trim()
            ));
        }

        let size_bytes = std::fs::metadata(&dump_path)
            .map_err(|e| format!("Backup created but failed to stat file: {e}"))?
            .len();

        Ok(BackupResult {
            file_path: dump_path.display().to_string(),
            size_bytes,
        })
    }

    pub fn backup_world_database(&self) -> Result<WorldBackupResult, String> {
        let info = self.discover();
        let authserver_dir = resolve_authserver_dir(&info);
        let script_candidates = [
            authserver_dir.join("ops").join("Invoke-WorldBackup.ps1"),
            PathBuf::from("../../ops/Invoke-WorldBackup.ps1"),
        ];
        let script_path = script_candidates
            .into_iter()
            .find(|p| p.exists())
            .ok_or_else(|| "ops/Invoke-WorldBackup.ps1 not found".to_owned())?;

        let mut cmd = Command::new("powershell");
        cmd.arg("-NoProfile")
            .arg("-ExecutionPolicy")
            .arg("Bypass")
            .arg("-File")
            .arg(&script_path)
            .current_dir(&authserver_dir);

        #[cfg(windows)]
        {
            cmd.creation_flags(CREATE_NO_WINDOW);
        }

        let output = cmd
            .output()
            .map_err(|e| format!("Failed to run Invoke-WorldBackup.ps1: {e}"))?;
        let stdout = String::from_utf8_lossy(&output.stdout);
        let stderr = String::from_utf8_lossy(&output.stderr);
        if !output.status.success() {
            return Err(format!(
                "Invoke-WorldBackup.ps1 failed ({}): {} {}",
                output.status,
                stderr.trim(),
                stdout.trim()
            ));
        }

        let bak_path = find_bak_from_output_or_dir(&stdout, &authserver_dir).ok_or_else(|| {
            "Backup script succeeded, but no .bak file path could be located".to_owned()
        })?;
        let size_bytes = std::fs::metadata(&bak_path)
            .map_err(|e| format!("Failed to stat backup file: {e}"))?
            .len();
        let sha256 = sha256_file(&bak_path)?;

        Ok(WorldBackupResult {
            file_path: bak_path.display().to_string(),
            size_bytes,
            sha256,
        })
    }

    pub fn publish_client_patch(
        &self,
        source_dir: &str,
        version: &str,
    ) -> Result<PatchPublishResult, String> {
        let version = version.trim();
        if version.is_empty()
            || version.contains("..")
            || version.contains('/')
            || version.contains('\\')
            || version.contains(':')
        {
            return Err("Invalid patch version tag (use e.g. v1.0.1)".to_owned());
        }

        let src_root = PathBuf::from(source_dir.trim());
        if !src_root.is_dir() {
            return Err(format!("Source directory not found: {}", src_root.display()));
        }

        let info = self.discover();
        let authserver_dir = resolve_authserver_dir(&info);
        let key_path = authserver_dir
            .join("Initialize")
            .join("launcher_ed25519.key");
        if !key_path.exists() {
            return Err(format!(
                "Ed25519 signing key not found at {}",
                key_path.display()
            ));
        }
        let signing_key = load_ed25519_signing_key(&key_path)?;

        let patches_dir = authserver_dir.join("patches");
        let version_dir = patches_dir.join(version);
        std::fs::create_dir_all(&version_dir)
            .map_err(|e| format!("Failed to create patch directory: {e}"))?;

        let mut files = Vec::new();
        collect_files_recursive(&src_root, &src_root, &mut files)?;
        if files.is_empty() {
            return Err("Source directory contains no files to publish".to_owned());
        }
        files.sort_by(|a, b| a.0.cmp(&b.0));

        let mut seen_lower = HashSet::new();
        let mut entries = Vec::with_capacity(files.len());
        let mut total_bytes = 0u64;

        for (rel_path, abs_src) in files {
            if !seen_lower.insert(rel_path.to_ascii_lowercase()) {
                return Err(format!("Case-insensitive duplicate path: {rel_path}"));
            }
            let dest_path = version_dir.join(&rel_path);
            if let Some(parent) = dest_path.parent() {
                std::fs::create_dir_all(parent)
                    .map_err(|e| format!("Failed to create target subdir: {e}"))?;
            }
            std::fs::copy(&abs_src, &dest_path)
                .map_err(|e| format!("Failed to copy {rel_path}: {e}"))?;

            let files_dest = patches_dir.join("files").join(&rel_path);
            if let Some(parent) = files_dest.parent() {
                std::fs::create_dir_all(parent)
                    .map_err(|e| format!("Failed to create files subdir: {e}"))?;
            }
            std::fs::copy(&abs_src, &files_dest)
                .map_err(|e| format!("Failed to copy {rel_path} to files/: {e}"))?;

            let size = std::fs::metadata(&dest_path)
                .map_err(|e| format!("Failed to stat {rel_path}: {e}"))?
                .len();
            let sha256 = sha256_file(&dest_path)?;
            total_bytes = total_bytes.saturating_add(size);

            entries.push(PatchManifestEntry {
                path: rel_path,
                size,
                sha256,
            });
        }

        let manifest_path = patches_dir.join("manifest.json");
        let prev_revision = std::fs::read(&manifest_path)
            .ok()
            .and_then(|bytes| serde_json::from_slice::<PatchManifest>(&bytes).ok())
            .map(|m| m.revision)
            .unwrap_or(0);
        let now_secs = SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .map(|d| d.as_secs())
            .unwrap_or(0);
        let manifest = PatchManifest {
            schema: 2,
            revision: prev_revision.saturating_add(1),
            generated: format_utc_iso(),
            expires_at: now_secs.saturating_add(90 * 24 * 3600),
            files: entries,
        };
        let manifest_bytes = serde_json::to_vec_pretty(&manifest)
            .map_err(|e| format!("Failed to serialize manifest: {e}"))?;

        std::fs::write(&manifest_path, &manifest_bytes)
            .map_err(|e| format!("Failed to write manifest.json: {e}"))?;

        let sig_hex = hex::encode(signing_key.sign(&manifest_bytes).to_bytes());
        let sig_path = patches_dir.join("manifest.json.sig");
        std::fs::write(&sig_path, &sig_hex)
            .map_err(|e| format!("Failed to write manifest.json.sig: {e}"))?;

        Ok(PatchPublishResult {
            version: version.to_owned(),
            file_count: manifest.files.len(),
            total_bytes,
            manifest_path: manifest_path.display().to_string(),
            sig_path: sig_path.display().to_string(),
            manifest_url: "http://127.0.0.1:28080/patches".to_owned(),
            sig_hex,
        })
    }

    pub fn publish_launcher_update(
        &self,
        exe_path: &str,
        version: &str,
        public_base_url: &str,
    ) -> Result<LauncherUpdatePublishResult, String> {
        let ver = version.trim();
        if ver.is_empty() {
            return Err("Launcher version is required (e.g. 0.5.1)".to_owned());
        }
        let src = PathBuf::from(exe_path.trim());
        if !src.is_file() {
            return Err(format!("Launcher binary not found: {}", src.display()));
        }
        let info = self.discover();
        let authserver_dir = resolve_authserver_dir(&info);
        let dest_dir = authserver_dir.join("patches").join("launcher");
        std::fs::create_dir_all(&dest_dir)
            .map_err(|e| format!("Failed to create patches/launcher dir: {e}"))?;
        let dest = dest_dir.join("SynaptixLauncher.exe");
        std::fs::copy(&src, &dest)
            .map_err(|e| format!("Failed to copy launcher exe: {e}"))?;
        let size = std::fs::metadata(&dest)
            .map_err(|e| format!("Failed to stat launcher exe: {e}"))?
            .len();
        let sha256 = sha256_file(&dest)?;
        let base = public_base_url.trim().trim_end_matches('/');
        Ok(LauncherUpdatePublishResult {
            version: ver.to_owned(),
            url: format!("{base}/patches/launcher/SynaptixLauncher.exe"),
            size,
            sha256,
        })
    }
}

fn resolve_pg_ctl(info: &PanelBootstrap) -> Result<(PathBuf, String), String> {
    if info.pg_bin_dir.is_empty() {
        return Err(format!(
            "PostgreSQL 17 bin directory not found (looked in {DEFAULT_PG_BIN_DIR}; set SYNAPTIX_PG_BIN to override)"
        ));
    }
    if info.pg_data_dir.is_empty() {
        return Err(format!(
            "PostgreSQL 17 data directory not found (looked in {DEFAULT_PG_DATA_DIR}; set SYNAPTIX_PG_DATA to override)"
        ));
    }
    let pg_ctl = Path::new(&info.pg_bin_dir).join("pg_ctl.exe");
    if !pg_ctl.exists() {
        return Err(format!("pg_ctl.exe not found at {}", pg_ctl.display()));
    }
    Ok((pg_ctl, info.pg_data_dir.clone()))
}

/// `SYNAPTIX_PG_BIN` / `SYNAPTIX_PG_DATA` override the built-in install locations.
fn detect_pg_dirs() -> (String, String) {
    let pick = |env_key: &str, candidates: &[&str]| -> String {
        std::env::var(env_key)
            .ok()
            .map(|v| v.trim().to_owned())
            .filter(|v| !v.is_empty())
            .into_iter()
            .chain(candidates.iter().map(|c| (*c).to_owned()))
            .find(|p| Path::new(p).exists())
            .unwrap_or_default()
    };
    let bin_dir = pick(
        "SYNAPTIX_PG_BIN",
        &[DEFAULT_PG_BIN_DIR, r"C:\Program Files\PostgreSQL\17\bin"],
    );
    let data_dir = pick(
        "SYNAPTIX_PG_DATA",
        &[DEFAULT_PG_DATA_DIR, r"C:\Program Files\PostgreSQL\17\data"],
    );
    (bin_dir, data_dir)
}

fn format_utc_timestamp() -> String {
    let secs = SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .unwrap_or_default()
        .as_secs();
    let days = (secs / 86_400) as i64;
    let sod = secs % 86_400;
    let hour = sod / 3_600;
    let min = (sod % 3_600) / 60;
    let sec = sod % 60;

    // Civil date from days since 1970-01-01 (Howard Hinnant's algorithm)
    let z = days + 719_468;
    let era = if z >= 0 { z } else { z - 146_096 } / 146_097;
    let doe = (z - era * 146_097) as u64;
    let yoe = (doe - doe / 1_460 + doe / 36_524 - doe / 146_096) / 365;
    let y = (yoe as i64) + era * 400;
    let doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    let mp = (5 * doy + 2) / 153;
    let d = doy - (153 * mp + 2) / 5 + 1;
    let m = if mp < 10 { mp + 3 } else { mp - 9 };
    let y = y + if m <= 2 { 1 } else { 0 };

    format!("{y:04}{m:02}{d:02}_{hour:02}{min:02}{sec:02}")
}

fn format_utc_iso() -> String {
    let ts = format_utc_timestamp();
    format!(
        "{}-{}-{}T{}:{}:{}Z",
        &ts[0..4],
        &ts[4..6],
        &ts[6..8],
        &ts[9..11],
        &ts[11..13],
        &ts[13..15]
    )
}

fn resolve_authserver_dir(info: &PanelBootstrap) -> PathBuf {
    let cfg_path = PathBuf::from(&info.config_path);
    cfg_path
        .parent()
        .filter(|p| !p.as_os_str().is_empty())
        .map(Path::to_path_buf)
        .unwrap_or_else(|| PathBuf::from("."))
}

fn sha256_file(path: &Path) -> Result<String, String> {
    let mut file = std::fs::File::open(path)
        .map_err(|e| format!("Failed to open {} for SHA-256: {e}", path.display()))?;
    let mut hasher = Sha256::new();
    let mut buf = [0u8; 65_536];
    loop {
        let n = file
            .read(&mut buf)
            .map_err(|e| format!("Failed to read {}: {e}", path.display()))?;
        if n == 0 {
            break;
        }
        hasher.update(&buf[..n]);
    }
    Ok(hex::encode(hasher.finalize()))
}

fn load_ed25519_signing_key(path: &Path) -> Result<SigningKey, String> {
    let raw = std::fs::read_to_string(path)
        .map_err(|e| format!("Failed to read Ed25519 key file: {e}"))?;
    let bytes = hex::decode(raw.trim())
        .map_err(|_| "Ed25519 key file is not valid hex".to_owned())?;
    let seed: [u8; 32] = bytes
        .try_into()
        .map_err(|_| "Ed25519 key file must decode to 32 bytes".to_owned())?;
    Ok(SigningKey::from_bytes(&seed))
}

fn collect_files_recursive(
    root: &Path,
    dir: &Path,
    out: &mut Vec<(String, PathBuf)>,
) -> Result<(), String> {
    let entries = std::fs::read_dir(dir)
        .map_err(|e| format!("Failed to read directory {}: {e}", dir.display()))?;
    for entry in entries {
        let entry = entry.map_err(|e| format!("Failed to read directory entry: {e}"))?;
        let path = entry.path();
        if path.is_dir() {
            collect_files_recursive(root, &path, out)?;
        } else if path.is_file() {
            let rel = path
                .strip_prefix(root)
                .map_err(|e| format!("Failed to compute relative path: {e}"))?;
            let normalized = rel
                .components()
                .map(|c| c.as_os_str().to_string_lossy().into_owned())
                .collect::<Vec<_>>()
                .join("/");
            out.push((normalized, path));
        }
    }
    Ok(())
}

fn find_bak_from_output_or_dir(stdout: &str, authserver_dir: &Path) -> Option<PathBuf> {
    for line in stdout.lines().rev() {
        let trimmed = line.trim().trim_matches('"');
        if trimmed.to_ascii_lowercase().ends_with(".bak") {
            let p = PathBuf::from(trimmed);
            if p.exists() {
                return Some(p);
            }
            let joined = authserver_dir.join(trimmed);
            if joined.exists() {
                return Some(joined);
            }
        }
    }
    let mut best: Option<(SystemTime, PathBuf)> = None;
    for dir in [authserver_dir.join("backups"), PathBuf::from("backups")] {
        let Ok(rd) = std::fs::read_dir(dir) else {
            continue;
        };
        for entry in rd.flatten() {
            let p = entry.path();
            if p.extension().and_then(|e| e.to_str()).map(|e| e.eq_ignore_ascii_case("bak")) == Some(true) {
                if let Ok(meta) = entry.metadata() {
                    if let Ok(mtime) = meta.modified() {
                        if best.as_ref().map(|(t, _)| mtime > *t).unwrap_or(true) {
                            best = Some((mtime, p));
                        }
                    }
                }
            }
        }
    }
    best.map(|(_, p)| p)
}

fn find_daemon_exe(exe_dir: &Path) -> PathBuf {
    let candidates = [
        exe_dir.join("synaptix-authd.exe"),
        exe_dir.join("../../../../target/release/synaptix-authd.exe"),
        exe_dir.join("../../../../target/debug/synaptix-authd.exe"),
        exe_dir.join("../../../target/release/synaptix-authd.exe"),
        exe_dir.join("../../../target/debug/synaptix-authd.exe"),
        PathBuf::from("target/release/synaptix-authd.exe"),
        PathBuf::from("../target/release/synaptix-authd.exe"),
    ];
    for c in candidates {
        if c.exists() {
            return c.canonicalize().unwrap_or(c);
        }
    }
    exe_dir.join("synaptix-authd.exe")
}

fn find_config_path(exe_dir: &Path, daemon_exe: &Path) -> PathBuf {
    let mut candidates = vec![
        exe_dir.join("authserver.toml"),
        exe_dir.join("../../../../authserver.toml"),
        PathBuf::from("authserver.toml"),
        PathBuf::from("../authserver.toml"),
    ];
    if let Some(d_dir) = daemon_exe.parent() {
        candidates.push(d_dir.join("authserver.toml"));
        candidates.push(d_dir.join("../../authserver.toml"));
    }
    candidates.push(exe_dir.join("../../../../authserver.sample.toml"));
    if let Some(d_dir) = daemon_exe.parent() {
        candidates.push(d_dir.join("../../authserver.sample.toml"));
    }
    for c in candidates {
        if c.exists() {
            return c.canonicalize().unwrap_or(c);
        }
    }
    daemon_exe
        .parent()
        .map(|p| p.join("authserver.toml"))
        .unwrap_or_else(|| PathBuf::from("authserver.toml"))
}

fn read_api_from_toml(path: &Path) -> (String, String) {
    let mut bind = "127.0.0.1:28080".to_owned();
    let mut token = String::new();
    if let Ok(text) = std::fs::read_to_string(path) {
        if let Ok(val) = toml::from_str::<toml::Value>(&text) {
            if let Some(b) = val
                .get("server")
                .and_then(|s| s.get("api_bind"))
                .and_then(|v| v.as_str())
            {
                bind = b.replace("0.0.0.0", "127.0.0.1");
            }
            if let Some(t) = val
                .get("security")
                .and_then(|s| s.get("api_bearer_token"))
                .and_then(|v| v.as_str())
            {
                token = t.to_owned();
            }
        }
    }
    (bind, token)
}

fn read_db_from_toml(path: &Path) -> DbConfig {
    let mut cfg = DbConfig {
        host: "127.0.0.1".to_owned(),
        port: 5432,
        username: "synaptix".to_owned(),
        database: "synaptix_auth".to_owned(),
        password: String::new(),
    };
    if let Ok(text) = std::fs::read_to_string(path) {
        if let Ok(val) = toml::from_str::<toml::Value>(&text) {
            if let Some(db) = val.get("database") {
                if let Some(h) = db.get("host").and_then(|v| v.as_str()) {
                    if !h.is_empty() {
                        cfg.host = h.to_owned();
                    }
                }
                if let Some(p) = db.get("port").and_then(|v| v.as_integer()) {
                    if let Ok(port) = u16::try_from(p) {
                        cfg.port = port;
                    }
                }
                if let Some(u) = db.get("username").and_then(|v| v.as_str()) {
                    if !u.is_empty() {
                        cfg.username = u.to_owned();
                    }
                }
                if let Some(d) = db.get("database").and_then(|v| v.as_str()) {
                    if !d.is_empty() {
                        cfg.database = d.to_owned();
                    }
                }
                if let Some(pw) = db.get("password").and_then(|v| v.as_str()) {
                    cfg.password = pw.to_owned();
                }
            }
        }
    }
    cfg
}

fn is_port_listening(addr: &str) -> bool {
    let Ok(addrs) = addr.to_socket_addrs() else {
        return false;
    };
    for sa in addrs {
        if TcpStream::connect_timeout(&sa, Duration::from_millis(200)).is_ok() {
            return true;
        }
    }
    false
}

fn is_pg_ready(pg_bin_dir: &str, db_cfg: &DbConfig, pg_addr: &str) -> bool {
    let pg_isready = Path::new(pg_bin_dir).join("pg_isready.exe");
    if pg_isready.exists() {
        let mut cmd = Command::new(pg_isready);
        cmd.arg("-h")
            .arg(&db_cfg.host)
            .arg("-p")
            .arg(db_cfg.port.to_string())
            .arg("-q");
        #[cfg(windows)]
        {
            cmd.creation_flags(CREATE_NO_WINDOW);
        }
        return cmd.status().map(|s| s.success()).unwrap_or(false);
    }
    is_port_listening(pg_addr)
}

fn find_bot_script(authserver_dir: &Path) -> PathBuf {
    authserver_dir.join("discord-bot").join("bot.mjs")
}

fn find_node_exe() -> PathBuf {
    if let Some(p) = std::env::var("SYNAPTIX_NODE_EXE")
        .ok()
        .map(PathBuf::from)
        .filter(|p| p.exists())
    {
        return p;
    }
    for c in [
        r"C:\nvm4w\nodejs\node.exe",
        r"C:\Program Files\nodejs\node.exe",
    ] {
        let p = PathBuf::from(c);
        if p.exists() {
            return p;
        }
    }
    PathBuf::from("node")
}

fn detect_running_bot_pid(authserver_dir: &Path, bot_child: &Mutex<Option<Child>>) -> Option<u32> {
    if let Ok(mut guard) = bot_child.lock() {
        if let Some(c) = guard.as_mut() {
            if let Ok(None) = c.try_wait() {
                return Some(c.id());
            }
            *guard = None;
        }
    }
    let pid_path = authserver_dir.join("logs").join("discord_bot.pid");
    let raw = std::fs::read_to_string(pid_path).ok()?;
    let pid = raw.trim().parse::<u32>().ok()?;
    if is_pid_running(pid) {
        Some(pid)
    } else {
        None
    }
}

fn is_pid_running(pid: u32) -> bool {
    #[cfg(windows)]
    {
        let mut cmd = Command::new("tasklist");
        cmd.arg("/FI")
            .arg(format!("PID eq {pid}"))
            .arg("/FO")
            .arg("CSV")
            .arg("/NH")
            .creation_flags(CREATE_NO_WINDOW);
        if let Ok(out) = cmd.output() {
            let text = String::from_utf8_lossy(&out.stdout);
            return text.contains(&format!("\"{pid}\""));
        }
        false
    }
    #[cfg(not(windows))]
    {
        let _ = pid;
        false
    }
}

fn kill_pid(pid: u32) {
    #[cfg(windows)]
    {
        let mut cmd = Command::new("taskkill");
        cmd.arg("/PID")
            .arg(pid.to_string())
            .arg("/T")
            .arg("/F")
            .creation_flags(CREATE_NO_WINDOW);
        let _ = cmd.output();
    }
    #[cfg(not(windows))]
    {
        let _ = pid;
    }
}
