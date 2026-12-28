//! `synaptix-zoned` — Clean-room cross-platform (Linux + Windows) Rust ZoneServer daemon
//! for RF Online Age of Patron 4.15 (`Track 8`).

mod config;
mod export_data;
mod license;

use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, AtomicU64, AtomicUsize, Ordering};
use std::sync::Arc;
use std::time::{Duration, Instant};

use axum::extract::State;
use axum::routing::get;
use axum::{Json, Router};
use clap::Parser;
use serde::Serialize;
use tokio::net::TcpListener;
use tokio::sync::watch;
use tracing_subscriber::EnvFilter;
use zs_auth_link::{AccountLineClient, AccountLineConfig};
use zs_crypto::{g_cbHashVerify, load_and_verify_world_hash};
use zs_data::{CaseSafeFs, GameDataTables};
use zs_db::{DbPoolConfig, DqsCompletion, DqsRequest, InMemoryCharacterStore, WorldRepository};
use zs_modsync::{serve_modsync, ModSyncState};
use zs_net::{serve_client_gate, CNetProcessHandle, GateServerConfig};
use zs_sim::{CMainThread, ClientGateCommand, ClientGateEvent, SimConfig};
use zs_world::CMapOperation;

use crate::config::ZoneServerConfig;
use crate::license::ZoneLicenseGate;

#[derive(Debug, Parser)]
#[command(
    name = "synaptix-zoned",
    version,
    about = "Synaptix RF Online AoP 4.15 Cross-Platform ZoneServer (Linux + Windows)"
)]
struct CliArgs {
    /// Explicit path to runtime TOML configuration. If omitted, tries `zoneserver.toml`
    /// then falls back to `zoneserver.sample.toml`. If explicitly provided and missing, fails fast.
    #[arg(short, long)]
    config: Option<PathBuf>,

    /// Validate configuration, world hash, case-safe `RF_Bin/` `.dat` tables (`DataFileInit`),
    /// and all 77 maps' BSP v39 + EBP v20 + portal/block manifests, then exit `0`.
    #[arg(long)]
    check_config: bool,

    /// Development-only offline license bypass flag (never enable in production).
    #[arg(long)]
    dev_mock_license: bool,

    /// Export the exact loaded `RF_Bin` tables and all 77 maps/portals + 278 stores to `<DIR>` as JSON, then exit `0`.
    #[arg(long, value_name = "DIR")]
    export_client_data: Option<PathBuf>,
}

/// Resolves the runtime config path: an explicit `--config <path>` is returned verbatim (failing fast
/// if missing), whereas omitting `--config` prefers `zoneserver.toml` and falls back to `zoneserver.sample.toml`.
fn resolve_config_path(explicit: Option<&Path>, default_toml: &Path, sample_toml: &Path) -> PathBuf {
    match explicit {
        Some(p) => p.to_path_buf(),
        None => {
            if default_toml.exists() {
                default_toml.to_path_buf()
            } else {
                sample_toml.to_path_buf()
            }
        }
    }
}

#[derive(Default)]
struct RuntimeTelemetry {
    world_open: AtomicBool,
    world_service: AtomicBool,
    active_users: AtomicUsize,
    tick_count: AtomicU64,
    last_tick_micros: AtomicU64,
    loaded_maps: AtomicUsize,
    loaded_tables: AtomicUsize,
}

#[derive(Clone)]
struct HttpAppState {
    world_name: String,
    telemetry: Arc<RuntimeTelemetry>,
    license: Arc<ZoneLicenseGate>,
}

#[derive(Serialize)]
struct HealthResponse {
    status: &'static str,
    world_name: String,
    world_open: bool,
    world_service: bool,
    active_users: usize,
    loaded_maps: usize,
    loaded_tables: usize,
    tick_count: u64,
    last_tick_micros: u64,
    license_allowed: bool,
    license_outcome: String,
}

async fn healthz_handler(State(st): State<HttpAppState>) -> Json<HealthResponse> {
    let lic = st.license.snapshot();
    Json(HealthResponse {
        status: if lic.allowed { "ok" } else { "license_blocked" },
        world_name: st.world_name,
        world_open: st.telemetry.world_open.load(Ordering::Relaxed),
        world_service: st.telemetry.world_service.load(Ordering::Relaxed),
        active_users: st.telemetry.active_users.load(Ordering::Relaxed),
        loaded_maps: st.telemetry.loaded_maps.load(Ordering::Relaxed),
        loaded_tables: st.telemetry.loaded_tables.load(Ordering::Relaxed),
        tick_count: st.telemetry.tick_count.load(Ordering::Relaxed),
        last_tick_micros: st.telemetry.last_tick_micros.load(Ordering::Relaxed),
        license_allowed: lic.allowed,
        license_outcome: lic.outcome,
    })
}

async fn metrics_handler(State(st): State<HttpAppState>) -> String {
    let lic = st.license.snapshot();
    format!(
        "# HELP synaptix_zone_active_users Active connected sessions (cap 2532)\n\
         # TYPE synaptix_zone_active_users gauge\n\
         synaptix_zone_active_users {}\n\
         # HELP synaptix_zone_tick_total Total deterministic CMainThread::OnRun ticks\n\
         # TYPE synaptix_zone_tick_total counter\n\
         synaptix_zone_tick_total {}\n\
         # HELP synaptix_zone_last_tick_microseconds Duration of last simulation tick in us\n\
         # TYPE synaptix_zone_last_tick_microseconds gauge\n\
         synaptix_zone_last_tick_microseconds {}\n\
         # HELP synaptix_zone_loaded_maps Loaded maps from Map_Data.spt\n\
         # TYPE synaptix_zone_loaded_maps gauge\n\
         synaptix_zone_loaded_maps {}\n\
         # HELP synaptix_zone_loaded_tables Loaded RF_Bin/script/*.dat tables\n\
         # TYPE synaptix_zone_loaded_tables gauge\n\
         synaptix_zone_loaded_tables {}\n\
         # HELP synaptix_zone_license_max_users Effective licensed max_users ceiling\n\
         # TYPE synaptix_zone_license_max_users gauge\n\
         synaptix_zone_license_max_users {}\n",
        st.telemetry.active_users.load(Ordering::Relaxed),
        st.telemetry.tick_count.load(Ordering::Relaxed),
        st.telemetry.last_tick_micros.load(Ordering::Relaxed),
        st.telemetry.loaded_maps.load(Ordering::Relaxed),
        st.telemetry.loaded_tables.load(Ordering::Relaxed),
        lic.effective_max_users,
    )
}

/// Built-in size cap (`50 MiB`) for `observability.log_file` before rotating `<path>` -> `<path>.1`.
const LOG_FILE_MAX_BYTES: u64 = 50 * 1024 * 1024;

struct RotatingLogFile {
    path: PathBuf,
    file: std::fs::File,
    written: u64,
    max_bytes: u64,
}

impl RotatingLogFile {
    fn open(path: &Path, max_bytes: u64) -> std::io::Result<Self> {
        let file = std::fs::OpenOptions::new()
            .create(true)
            .append(true)
            .open(path)?;
        let written = file.metadata().map(|m| m.len()).unwrap_or(0);
        Ok(Self {
            path: path.to_path_buf(),
            file,
            written,
            max_bytes: max_bytes.max(1024),
        })
    }

    fn backup_path(path: &Path) -> PathBuf {
        let mut os = path.as_os_str().to_os_string();
        os.push(".1");
        PathBuf::from(os)
    }

    fn rotate_if_needed(&mut self, incoming_len: usize) {
        let next_size = self.written.saturating_add(incoming_len as u64);
        if next_size <= self.max_bytes {
            return;
        }
        let _ = std::io::Write::flush(&mut self.file);
        let backup = Self::backup_path(&self.path);
        let _ = std::fs::remove_file(&backup);
        if std::fs::rename(&self.path, &backup).is_ok() {
            if let Ok(fresh) = std::fs::OpenOptions::new()
                .create(true)
                .append(true)
                .open(&self.path)
            {
                self.file = fresh;
                self.written = 0;
                return;
            }
        }
        // Cross-platform fallback (e.g., Windows sharing lock on open handle): copy to `.1` and truncate.
        let _ = std::fs::copy(&self.path, &backup);
        if self.file.set_len(0).is_ok() {
            let _ = std::io::Seek::seek(&mut self.file, std::io::SeekFrom::Start(0));
            self.written = 0;
        }
    }

    fn write_all(&mut self, buf: &[u8]) {
        self.rotate_if_needed(buf.len());
        if std::io::Write::write_all(&mut self.file, buf).is_ok() {
            self.written = self.written.saturating_add(buf.len() as u64);
        }
    }

    fn flush(&mut self) {
        let _ = std::io::Write::flush(&mut self.file);
    }
}

#[derive(Clone)]
struct TeeMakeWriter {
    file: Option<Arc<parking_lot::Mutex<RotatingLogFile>>>,
}

struct TeeWriter {
    file: Option<Arc<parking_lot::Mutex<RotatingLogFile>>>,
}

impl std::io::Write for TeeWriter {
    fn write(&mut self, buf: &[u8]) -> std::io::Result<usize> {
        let mut stdout = std::io::stdout().lock();
        let _ = stdout.write_all(buf);
        if let Some(f) = &self.file {
            let mut guard = f.lock();
            guard.write_all(buf);
        }
        Ok(buf.len())
    }

    fn flush(&mut self) -> std::io::Result<()> {
        let _ = std::io::Write::flush(&mut std::io::stdout().lock());
        if let Some(f) = &self.file {
            let mut guard = f.lock();
            guard.flush();
        }
        Ok(())
    }
}

impl<'a> tracing_subscriber::fmt::MakeWriter<'a> for TeeMakeWriter {
    type Writer = TeeWriter;

    fn make_writer(&'a self) -> Self::Writer {
        TeeWriter {
            file: self.file.clone(),
        }
    }
}

fn open_log_file(log_file: &str) -> Option<Arc<parking_lot::Mutex<RotatingLogFile>>> {
    let trimmed = log_file.trim();
    if trimmed.is_empty() {
        return None;
    }
    let path = Path::new(trimmed);
    if let Some(parent) = path.parent() {
        if !parent.as_os_str().is_empty() {
            if let Err(e) = std::fs::create_dir_all(parent) {
                eprintln!(
                    "synaptix-zoned: failed to create log directory {}: {e}",
                    parent.display()
                );
                return None;
            }
        }
    }
    match RotatingLogFile::open(path, LOG_FILE_MAX_BYTES) {
        Ok(f) => Some(Arc::new(parking_lot::Mutex::new(f))),
        Err(e) => {
            eprintln!(
                "synaptix-zoned: failed to open log file {}: {e}",
                path.display()
            );
            None
        }
    }
}

fn init_tracing(filter_str: &str, json_logs: bool, log_file: &str) {
    let env_filter =
        EnvFilter::try_from_default_env().unwrap_or_else(|_| EnvFilter::new(filter_str));
    let file_handle = open_log_file(log_file);
    let has_file = file_handle.is_some();
    let writer = TeeMakeWriter { file: file_handle };
    if json_logs {
        tracing_subscriber::fmt()
            .with_env_filter(env_filter)
            .with_ansi(false)
            .with_writer(writer)
            .json()
            .init();
    } else {
        tracing_subscriber::fmt()
            .with_env_filter(env_filter)
            .with_ansi(!has_file)
            .with_writer(writer)
            .init();
    }
}

/// Awaits OS termination (`SIGINT` / `Ctrl+C` on Windows & Linux, plus `SIGTERM` under Linux `systemd stop`).
async fn wait_for_shutdown_signal() {
    #[cfg(unix)]
    {
        match tokio::signal::unix::signal(tokio::signal::unix::SignalKind::terminate()) {
            Ok(mut sigterm) => {
                tokio::select! {
                    _ = tokio::signal::ctrl_c() => {
                        tracing::info!("Received SIGINT (Ctrl+C)");
                    }
                    _ = sigterm.recv() => {
                        tracing::info!("Received SIGTERM (systemd stop)");
                    }
                }
            }
            Err(_) => {
                let _ = tokio::signal::ctrl_c().await;
            }
        }
    }
    #[cfg(not(unix))]
    {
        let _ = tokio::signal::ctrl_c().await;
        tracing::info!("Received Ctrl+C shutdown signal");
    }
}

fn run_check_config(
    cfg_path: &Path,
    cfg: &ZoneServerConfig,
) -> Result<(), Box<dyn std::error::Error>> {
    let started = Instant::now();
    let rf_bin = &cfg.paths.rf_bin_dir;

    if !rf_bin.exists() {
        tracing::warn!(
            config = %cfg_path.display(),
            rf_bin = %rf_bin.display(),
            "--check-config: RF_Bin directory not present on disk; TOML schema validated cleanly"
        );
        return Ok(());
    }

    let vfs = CaseSafeFs::build(rf_bin)?;
    tracing::info!(
        rf_bin = %rf_bin.display(),
        files = vfs.indexed_count(),
        "Indexed case-safe RF_Bin virtual filesystem"
    );

    let tables = GameDataTables::DataFileInit(&vfs)?;
    let data_sum = tables.summary();
    tracing::info!(
        tables = data_sum.table_count,
        total_records = data_sum.total_records,
        item_records = data_sum.item_records,
        monsters = data_sum.monster_records,
        npcs = data_sum.npc_records,
        "Validated RF_Bin/script/*.dat & Initialize/*.ini (DataFileInit + check_loaded_data)"
    );

    let map_report = CMapOperation::ValidateMapsManifest(&vfs)?;
    tracing::info!(
        config = %cfg_path.display(),
        world = %cfg.world.world_name,
        gate = %cfg.network.gate_bind,
        auth_link = %cfg.auth_link.auth_addr,
        modsync = %cfg.modsync.bind,
        maps_validated = map_report.map_count,
        total_sectors = map_report.total_sectors,
        total_portals = map_report.total_portals,
        total_mon_blocks = map_report.total_mon_blocks,
        total_bsp_leaves = map_report.total_bsp_leaves,
        total_ebp_lines = map_report.total_ebp_lines,
        elapsed_ms = started.elapsed().as_millis(),
        "--check-config passed cleanly"
    );
    Ok(())
}

#[tokio::main]
async fn main() -> Result<(), Box<dyn std::error::Error>> {
    let args = CliArgs::parse();
    let cfg_path = resolve_config_path(
        args.config.as_deref(),
        Path::new("zoneserver.toml"),
        Path::new("zoneserver.sample.toml"),
    );
    let mut cfg = ZoneServerConfig::from_file(&cfg_path)?;
    if let Ok(env_db_url) = std::env::var("SYNAPTIX_DATABASE_URL") {
        if !env_db_url.trim().is_empty() {
            cfg.database.url = env_db_url;
        }
    }
    init_tracing(
        &cfg.observability.log_filter,
        cfg.observability.json_logs,
        &cfg.observability.log_file,
    );

    let world_hash = if cfg.auth_link.account_system_bin_path.trim().is_empty() {
        g_cbHashVerify
    } else {
        load_and_verify_world_hash(Path::new(cfg.auth_link.account_system_bin_path.trim()))?
    };

    // P0-6 guard: refuse mock license bypass on non-loopback bind addresses (fail fast)
    if let Err(err) = cfg.validate_mock_license_bind_guard(args.dev_mock_license) {
        tracing::error!(error = %err, "Startup refused by P0-6 mock-license bind guard");
        return Err(err.into());
    }

    if args.check_config {
        return run_check_config(&cfg_path, &cfg);
    }

    if let Some(export_dir) = args.export_client_data.as_deref() {
        let rf_bin = &cfg.paths.rf_bin_dir;
        if !rf_bin.exists() {
            return Err(format!("--export-client-data requires RF_Bin directory at {}", rf_bin.display()).into());
        }
        let vfs = CaseSafeFs::build(rf_bin)?;
        let tables = GameDataTables::DataFileInit(&vfs)?;
        let (map_oper, _) = CMapOperation::LoadMaps(&vfs, Some(&tables.monster_set_ini))?;
        let manifest = export_data::export_client_data(export_dir, &tables, &map_oper)?;
        tracing::info!(
            out_dir = %export_dir.display(),
            maps = manifest.map_count,
            stores = manifest.store_count,
            monsters = manifest.monster_count,
            npcs = manifest.npc_count,
            portals = manifest.total_portals,
            "--export-client-data completed successfully"
        );
        return Ok(());
    }

    // 1. Verify SynaptixLicense v1 startup gate BEFORE opening game sockets
    let license_cfg = cfg.license.clone();
    let dev_mock = args.dev_mock_license;
    let license_gate = Arc::new(
        tokio::task::spawn_blocking(move || ZoneLicenseGate::initialize(&license_cfg, dev_mock))
            .await?,
    );
    let snap = license_gate.snapshot();
    if !snap.allowed {
        tracing::error!(
            outcome = %snap.outcome,
            masked_hwid = %snap.masked_hwid,
            message = %snap.message,
            "SynaptixLicense v1 startup verification FAILED (failing closed)"
        );
        return Err("SynaptixLicense v1 verification failed".into());
    }

    let effective_max_users = license_gate.effective_max_users(cfg.world.max_users);
    tracing::info!(
        world = %cfg.world.world_name,
        outcome = %snap.outcome,
        effective_max_users,
        masked_hwid = %snap.masked_hwid,
        "SynaptixLicense v1 verified"
    );

    // 2. Load `RF_Bin` (`CaseSafeFs` -> `DataFileInit` -> `CMapOperation::LoadMaps` with deduplicated `Arc<CBsp>`)
    let (data_tables, maps, table_count) = if cfg.paths.rf_bin_dir.exists() {
        let load_start = Instant::now();
        let vfs = CaseSafeFs::build(&cfg.paths.rf_bin_dir)?;
        tracing::info!(
            rf_bin = %cfg.paths.rf_bin_dir.display(),
            files = vfs.indexed_count(),
            "Indexed case-safe RF_Bin virtual filesystem"
        );
        let tables = GameDataTables::DataFileInit(&vfs)?;
        let t_sum = tables.summary();
        let (map_oper, w_rep) = CMapOperation::LoadMaps(&vfs, Some(&tables.monster_set_ini))?;
        tracing::info!(
            tables = t_sum.table_count,
            records = t_sum.total_records,
            maps = w_rep.map_count,
            unique_bsps = w_rep.unique_bsp_count,
            sectors = w_rep.total_sectors,
            portals = w_rep.total_portals,
            mon_blocks = w_rep.total_mon_blocks,
            mon_spawn_cap = w_rep.total_mon_spawn_cap,
            elapsed_ms = load_start.elapsed().as_millis(),
            "Loaded RF_Bin data tables and deduplicated BSPv39/EBPv20 world geometry"
        );
        (Some(Arc::new(tables)), map_oper.m_Maps, t_sum.table_count)
    } else {
        tracing::warn!(
            rf_bin = %cfg.paths.rf_bin_dir.display(),
            "RF_Bin directory not present on disk; starting with 0 preloaded maps"
        );
        (None, Vec::new(), 0)
    };
    let map_count = maps.len();

    let (shutdown_tx, shutdown_rx) = watch::channel(false);
    license_gate.spawn_background_refresh(cfg.license.clone(), shutdown_rx.clone());

    let telemetry = Arc::new(RuntimeTelemetry::default());
    telemetry.loaded_maps.store(map_count, Ordering::Relaxed);
    telemetry.loaded_tables.store(table_count, Ordering::Relaxed);

    // 3. Start local Observability HTTP plane (`/healthz`, `/metrics`)
    let http_listener = TcpListener::bind(cfg.observability.http_bind).await?;
    let app_state = HttpAppState {
        world_name: cfg.world.world_name.clone(),
        telemetry: Arc::clone(&telemetry),
        license: Arc::clone(&license_gate),
    };
    let router = Router::new()
        .route("/healthz", get(healthz_handler))
        .route("/metrics", get(metrics_handler))
        .with_state(app_state);
    let mut http_shutdown = shutdown_rx.clone();
    let http_task = tokio::spawn(async move {
        let _ = axum::serve(http_listener, router)
            .with_graceful_shutdown(async move {
                let _ = http_shutdown.changed().await;
            })
            .await;
    });

    // 4. Bounded lock-free channels decoupling Async I/O from Deterministic `CMainThread::OnRun`
    let (auth_ev_tx, auth_ev_rx) = flume::bounded(1024);
    let (auth_out_tx, auth_out_rx) = flume::bounded(1024);
    let (gate_ev_tx, gate_ev_rx) = flume::bounded::<ClientGateEvent>(16_384);
    let (gate_cmd_tx, gate_cmd_rx) = flume::bounded::<ClientGateCommand>(16_384);
    let (dqs_req_tx, dqs_req_rx) = flume::bounded::<DqsRequest>(4096);
    let (dqs_done_tx, dqs_done_rx) = flume::bounded::<DqsCompletion>(4096);

    // 5. Connect Unified PostgreSQL 17 `WorldRepository` (`CMainThread::DatabaseInit` @ `0x140181B90`)
    let db_cfg = DbPoolConfig {
        url: cfg.database.url.clone(),
        max_connections: cfg.database.max_connections,
        min_connections: cfg.database.min_connections,
        connect_timeout: Duration::from_secs(cfg.database.connect_timeout_secs),
    };
    let (audit_tx, audit_rx) = flume::bounded::<zs_db::SecurityAuditEvent>(1024);
    let mut audit_repo: Option<WorldRepository> = None;
    let dqs_task = match WorldRepository::connect(&db_cfg).await {
        Ok(repo) => {
            if let Err(e) = repo.ensure_world_schema().await {
                tracing::warn!("PostgreSQL 17 ensure_world_schema warning: {e}");
            } else if let Err(e) = repo.ensure_m7_schema().await {
                tracing::warn!("PostgreSQL 17 ensure_m7_schema warning: {e}");
            } else if let Err(e) = repo.ensure_m8_schema().await {
                tracing::warn!("PostgreSQL 17 ensure_m8_schema warning: {e}");
            } else if let Err(e) = repo.ensure_m9_schema().await {
                tracing::warn!("PostgreSQL 17 ensure_m9_schema warning: {e}");
            } else if let Err(e) = repo.ensure_m10_schema().await {
                tracing::warn!("PostgreSQL 17 ensure_m10_schema warning: {e}");
            } else {
                tracing::info!(
                    "PostgreSQL 17 WorldRepository connected & M1-M10 world/trunk/summons/war/social/audit schema verified"
                );
            }
            audit_repo = Some(repo.clone());
            repo.spawn_dqs_worker(dqs_req_rx, dqs_done_tx, shutdown_rx.clone())
        }
        Err(e) => {
            let allow_ephemeral = cfg.database.allow_in_memory_fallback
                || args.dev_mock_license
                || cfg.license.dev_mock_bypass
                || cfg.world.run_mode == 0;
            if !allow_ephemeral {
                tracing::error!(
                    "PostgreSQL 17 connection failed in production release mode (`run_mode = 1`, `allow_in_memory_fallback = false`): {e}"
                );
                return Err(format!("PostgreSQL 17 WorldRepository unreachable: {e}").into());
            }
            tracing::warn!(
                "PostgreSQL 17 pool not reachable at startup ({e}); falling back to ephemeral InMemoryCharacterStore DQS worker (dev/fallback mode)"
            );
            InMemoryCharacterStore::new().spawn_dqs_worker(
                dqs_req_rx,
                dqs_done_tx,
                shutdown_rx.clone(),
            )
        }
    };

    // 6. Spawn `:29000` AccountLine supervisor (`CMainThread::CheckAccountLineState` @ `0x14018B010`)
    let auth_cfg = AccountLineConfig {
        auth_addr: cfg.auth_link.auth_addr,
        world_name: cfg.world.world_name.clone(),
        run_mode: cfg.world.run_mode,
        gate_public_ipv4: cfg.network.gate_public_ipv4,
        gate_public_port: cfg.network.gate_public_port,
        world_hash,
        reconnect_interval: Duration::from_millis(cfg.auth_link.reconnect_interval_ms),
        ping_interval: Duration::from_millis(cfg.auth_link.ping_interval_ms),
    };
    let auth_task = tokio::spawn(
        AccountLineClient::new(auth_cfg, auth_ev_tx, auth_out_rx).run(shutdown_rx.clone()),
    );

    // 7. Spawn `:27780` Game Gate (`CMainThread::NetworkInit` @ `0x14017FC20`)
    let gate_listener = TcpListener::bind(cfg.network.gate_bind).await?;
    tracing::info!(bind = %cfg.network.gate_bind, "ClientLine (:27780) VCAES Game Gate listening");
    let net_handle = Arc::new(CNetProcessHandle::new());
    let gate_cfg = GateServerConfig {
        bind_addr: cfg.network.gate_bind,
        enable_speed_hack_check: cfg.network.enable_speed_hack_check,
    };
    let gate_task = tokio::spawn(serve_client_gate(
        gate_listener,
        gate_cfg,
        Arc::clone(&net_handle),
        gate_ev_tx,
        gate_cmd_rx,
        shutdown_rx.clone(),
    ));

    // 8. Spawn `:10005` Hardened `ModSyncServer` (`SynPacketHeader` `0x5359`, `CTR-009` mitigated)
    let modsync_task = if cfg.modsync.enabled {
        let mod_listener = TcpListener::bind(cfg.modsync.bind).await?;
        tracing::info!(
            bind = %cfg.modsync.bind,
            map_count,
            "ModSyncServer (:10005, 0x5359) listening"
        );
        let mod_state = Arc::new(ModSyncState::new(
            map_count as u32,
            cfg.modsync.strict_session_auth,
        ));
        Some(tokio::spawn(serve_modsync(
            mod_listener,
            mod_state,
            shutdown_rx.clone(),
        )))
    } else {
        None
    };

    // 9. Spawn dedicated deterministic `CMainThread::RuleThread` (`0x140183140`) -> `OnRun` (`0x1401897E0`)
    let client_ver_key = data_tables
        .as_ref()
        .and_then(|t| t.world_system_ini.Ver_CheckKey.clone())
        .unwrap_or_else(|| cfg.wire.client_ver_check_key.clone());

    let _audit_task = tokio::spawn(async move {
        while let Ok(ev) = audit_rx.recv_async().await {
            if let Some(ref repo) = audit_repo {
                if let Err(e) = zs_db::pg_log_security_event(repo.pool(), &ev).await {
                    tracing::warn!(event_type = %ev.event_type, "world_security_audit_log write error: {e}");
                }
            } else {
                tracing::info!(event_type = %ev.event_type, detail = %ev.detail_json, "security_audit (in-memory)");
            }
        }
    });

    let sim_cfg = SimConfig {
        world_name: cfg.world.world_name.clone(),
        world_type: cfg.world.world_type,
        tick_interval_ms: cfg.world.tick_interval_ms,
        wire_mode: cfg.wire.mode,
        accepted_protocol_versions: cfg.wire.accepted_protocol_versions.clone(),
        client_ver_check_key: client_ver_key,
        require_hackshield_handshake: cfg.wire.require_hackshield_handshake,
        require_uilock: cfg.wire.require_uilock,
        gate_atmosphere_sync_to_modern_clients: cfg.wire.gate_atmosphere_sync_to_modern_clients,
        aoi_dense_sector_threshold: cfg.world.aoi_dense_sector_threshold,
        aoi_dense_sector_peer_cap: cfg.world.aoi_dense_sector_peer_cap,
        aoi_dense_move_coalesce_ms: cfg.world.aoi_dense_move_coalesce_ms,
        mau_key_destroy_on_zero_hp: cfg.world.mau_key_destroy_on_zero_hp,
        release_service_mode: cfg.world.release_service_mode,
        cash_items_by_gold: cfg.world.cash_items_by_gold,
        gate_public_ipv4: cfg.network.gate_public_ipv4.octets(),
        gate_public_port: cfg.network.gate_public_port,
        max_users: effective_max_users,
        population_report_interval: Duration::from_millis(
            cfg.auth_link.population_report_interval_ms,
        ),
        gm: zs_sim::chat_and_gm::GmRegistryConfig {
            aliases: cfg.gm.aliases.clone(),
            min_dgr: cfg.gm.min_dgr.clone(),
        },
    };
    let tick_interval = Duration::from_millis(cfg.world.tick_interval_ms);
    let sim_shutdown = shutdown_rx.clone();
    let sim_telemetry = Arc::clone(&telemetry);

    let sim_thread = std::thread::Builder::new()
        .name("CMainThread::RuleThread".to_string())
        .spawn(move || {
            let mut main_thread = CMainThread::new(sim_cfg, maps).with_data_tables(data_tables);
            while !*sim_shutdown.borrow() {
                let frame_start = Instant::now();
                main_thread.OnRun(
                    &auth_ev_rx,
                    &auth_out_tx,
                    &gate_ev_rx,
                    &gate_cmd_tx,
                    &dqs_done_rx,
                    &dqs_req_tx,
                );
                for ev in main_thread.pending_audit_events.drain(..) {
                    if let Err(e) = audit_tx.try_send(ev) {
                        let ev = e.into_inner();
                        tracing::error!(event_type = %ev.event_type, detail = %ev.detail_json, "security audit queue full, kept only here");
                    }
                }
                sim_telemetry
                    .world_open
                    .store(main_thread.m_bWorldOpen, Ordering::Relaxed);
                sim_telemetry
                    .world_service
                    .store(main_thread.m_bWorldService, Ordering::Relaxed);
                sim_telemetry
                    .active_users
                    .store(main_thread.active_user_count(), Ordering::Relaxed);
                sim_telemetry
                    .tick_count
                    .store(main_thread.tick_count, Ordering::Relaxed);
                sim_telemetry.last_tick_micros.store(
                    main_thread.last_tick_duration.as_micros() as u64,
                    Ordering::Relaxed,
                );

                let elapsed = frame_start.elapsed();
                if let Some(rem) = tick_interval.checked_sub(elapsed) {
                    std::thread::sleep(rem);
                }
            }
            main_thread.save_everything(&dqs_req_tx);
        })?;

    // 10. Await OS termination signal (`SIGINT` / `Ctrl+C` or Linux `SIGTERM`) and drain cleanly
    wait_for_shutdown_signal().await;
    tracing::info!("Draining AccountLine, ClientLine, DQS, and CMainThread");
    let _ = shutdown_tx.send(true);

    let _ = auth_task.await;
    let _ = gate_task.await;
    if let Some(t) = modsync_task {
        let _ = t.await;
    }
    let _ = dqs_task.await;
    let _ = http_task.await;
    let _ = sim_thread.join();
    tracing::info!("synaptix-zoned stopped cleanly");
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn cli_config_resolution_fails_fast_on_explicit_missing_path_and_falls_back_when_omitted() {
        let missing_explicit = Path::new("nonexistent_explicit_zoneserver.toml");
        let missing_default = Path::new("nonexistent_default_zoneserver.toml");
        let sample = Path::new("zoneserver.sample.toml");

        // Explicit `--config` MUST NOT fall back to `zoneserver.sample.toml` (QA Finding #3)!
        let resolved_explicit =
            resolve_config_path(Some(missing_explicit), missing_default, sample);
        assert_eq!(resolved_explicit, missing_explicit);
        assert!(ZoneServerConfig::from_file(&resolved_explicit).is_err());

        // Omitted `--config` falls back to `zoneserver.sample.toml` when `zoneserver.toml` is absent.
        let resolved_omitted = resolve_config_path(None, missing_default, sample);
        assert_eq!(resolved_omitted, sample);
    }

    #[test]
    fn mock_license_refuses_public_bind_and_allows_loopback_dev_profile() {
        let mut cfg = ZoneServerConfig::default();
        // Default binds gate_bind=0.0.0.0:27780 and modsync.bind=0.0.0.0:10005
        assert!(cfg.validate_mock_license_bind_guard(false).is_ok());
        assert!(cfg.validate_mock_license_bind_guard(true).is_err());

        cfg.license.dev_mock_bypass = true;
        assert!(cfg.validate_mock_license_bind_guard(false).is_err());

        // Switching gate_bind only still fails because modsync.bind is 0.0.0.0:10005
        cfg.network.gate_bind = std::net::SocketAddr::from(([127, 0, 0, 1], 27780));
        assert!(cfg.validate_mock_license_bind_guard(false).is_err());

        // All loopback binds pass cleanly
        cfg.modsync.bind = std::net::SocketAddr::from(([127, 0, 0, 1], 10005));
        cfg.observability.http_bind = std::net::SocketAddr::from(([127, 0, 0, 1], 28180));
        assert!(cfg.validate_mock_license_bind_guard(true).is_ok());
    }

    #[tokio::test]
    async fn bounded_m4_dqs_channels_roundtrip_trunk_and_billing_without_blocking() {
        let (req_tx, req_rx) = flume::bounded::<DqsRequest>(64);
        let (done_tx, done_rx) = flume::bounded::<DqsCompletion>(64);
        let (shutdown_tx, shutdown_rx) = watch::channel(false);

        let store = InMemoryCharacterStore::new();
        store.set_cash_balance(9001, 500);
        let worker = store.spawn_dqs_worker(req_rx, done_tx, shutdown_rx);

        let id_world = zs_protocol::_CLID {
            wIndex: 0,
            dwSerial: 1,
        };
        let trunk = zs_db::PersistedTrunkRecord {
            account_serial: 9001,
            ext_slot_num: 0,
            slot_num: 40,
            password: "0000".to_string(),
            hint_index: 0,
            hint_answer: "rf".to_string(),
            dalant: 10_000.0,
            gold: 25.0,
            items: Vec::new(),
        };
        req_tx
            .try_send(DqsRequest::SaveAccountTrunk {
                id_world,
                account_serial: 9001,
                trunk: Box::new(trunk.clone()),
            })
            .unwrap();
        let saved = done_rx.recv_async().await.unwrap();
        assert!(matches!(
            saved,
            DqsCompletion::AccountTrunkSaved {
                ret_code: zs_db::DB_RET_OK,
                ..
            }
        ));

        req_tx
            .try_send(DqsRequest::LoadAccountTrunk {
                id_world,
                account_serial: 9001,
            })
            .unwrap();
        match done_rx.recv_async().await.unwrap() {
            DqsCompletion::AccountTrunkLoaded {
                ret_code: zs_db::DB_RET_OK,
                trunk: Some(loaded),
                ..
            } => assert_eq!(*loaded, trunk),
            other => panic!("expected AccountTrunkLoaded OK, got {other:?}"),
        }

        let _ = shutdown_tx.send(true);
        let _ = worker.await;
    }

    #[test]
    fn rotating_log_file_rotates_to_backup_when_exceeding_cap() {
        let base = std::env::temp_dir().join(format!(
            "synaptix_zoned_rotate_test_{}.log",
            std::process::id()
        ));
        let backup = RotatingLogFile::backup_path(&base);
        let _ = std::fs::remove_file(&base);
        let _ = std::fs::remove_file(&backup);

        let mut log = RotatingLogFile::open(&base, 1024).unwrap();
        let chunk = vec![b'A'; 700];
        log.write_all(&chunk);
        log.flush();
        assert!(!backup.exists(), "must not rotate below 1024B cap");

        // Second 700B write exceeds 1024B cap -> rotates first chunk to `.1` and writes fresh.
        let chunk2 = vec![b'B'; 700];
        log.write_all(&chunk2);
        log.flush();
        drop(log);

        assert!(backup.exists(), "backup `.1` file must exist after rotation");
        let backup_bytes = std::fs::read(&backup).unwrap();
        let active_bytes = std::fs::read(&base).unwrap();
        assert_eq!(backup_bytes.len(), 700);
        assert_eq!(active_bytes.len(), 700);
        assert!(active_bytes.iter().all(|&b| b == b'B'));

        let _ = std::fs::remove_file(&base);
        let _ = std::fs::remove_file(&backup);
    }
}
