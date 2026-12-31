//! `synaptix-authd` — Cross-platform headless unified RF Online 4.15 AuthServer daemon.

use std::fmt as stdfmt;
use std::path::PathBuf;
use std::sync::{Arc, OnceLock};
use std::time::Duration;

use auth_api::build_router_with_shutdown;
use auth_config::ini_import::import_from_dir;
use auth_config::AuthServerConfig;
use auth_core::events::EventBus;
use auth_core::license::{
    get_canonical_hwid, mask_hwid, verify_license_online, AuthLicenseState,
};
use auth_core::{
    serve_login_listener, serve_zone_listener, spawn_alert_worker, spawn_license_refresher,
    spawn_reaper, AuthEngine,
};
use auth_crypto::ed25519_sign::generate_keypair_hex;
use auth_db::{AuthRepository, InMemoryAuthRepository, LegacyAccountImport, PgAuthRepository};
use clap::Parser;
use tokio::io::AsyncReadExt;
use tokio::net::TcpListener;
use tokio::sync::Notify;
use tracing::field::{Field, Visit};
use tracing::{Event, Level, Subscriber};
use tracing_subscriber::layer::{Context, SubscriberExt};
use tracing_subscriber::util::SubscriberInitExt;
use tracing_subscriber::{EnvFilter, Layer};

static EVENT_BUS: OnceLock<Arc<EventBus>> = OnceLock::new();

struct MessageVisitor {
    message: String,
    fields: Vec<String>,
}

impl MessageVisitor {
    fn new() -> Self {
        Self {
            message: String::new(),
            fields: Vec::new(),
        }
    }

    fn into_string(self) -> String {
        if self.fields.is_empty() {
            self.message
        } else if self.message.is_empty() {
            self.fields.join(" ")
        } else {
            format!("{} ({})", self.message, self.fields.join(", "))
        }
    }
}

impl Visit for MessageVisitor {
    fn record_debug(&mut self, field: &Field, value: &dyn stdfmt::Debug) {
        if field.name() == "message" {
            self.message = format!("{value:?}");
        } else {
            self.fields.push(format!("{}={value:?}", field.name()));
        }
    }

    fn record_str(&mut self, field: &Field, value: &str) {
        if field.name() == "message" {
            self.message = value.to_owned();
        } else {
            self.fields.push(format!("{}={value}", field.name()));
        }
    }

    fn record_i64(&mut self, field: &Field, value: i64) {
        self.fields.push(format!("{}={value}", field.name()));
    }

    fn record_u64(&mut self, field: &Field, value: u64) {
        self.fields.push(format!("{}={value}", field.name()));
    }

    fn record_bool(&mut self, field: &Field, value: bool) {
        self.fields.push(format!("{}={value}", field.name()));
    }
}

struct EventBusTracingLayer;

impl<S: Subscriber> Layer<S> for EventBusTracingLayer {
    fn on_event(&self, event: &Event<'_>, _ctx: Context<'_, S>) {
        let Some(bus) = EVENT_BUS.get() else {
            return;
        };
        let meta = event.metadata();
        let level_str = match *meta.level() {
            Level::ERROR => "ERROR",
            Level::WARN => "WARN",
            Level::INFO => "INFO",
            _ => return,
        };
        let mut visitor = MessageVisitor::new();
        event.record(&mut visitor);
        let msg = visitor.into_string();
        if !msg.is_empty() {
            bus.push_log(level_str, meta.target(), msg);
        }
    }
}

#[derive(Debug, Parser)]
#[command(name = "synaptix-authd", about = "Unified Rust RF Online 4.15 Login + Account Server")]
struct Cli {
    /// Path to authserver.toml configuration file.
    #[arg(long, default_value = "authserver.toml")]
    config: PathBuf,

    /// Import legacy C++ .ini files from a directory and write authserver.toml.
    #[arg(long)]
    import_ini: Option<PathBuf>,

    /// Output TOML path used with --import-ini.
    #[arg(long, default_value = "authserver.toml")]
    out: PathBuf,

    /// Run with an in-memory mock database and seeded test accounts (offline dev/testing only; never in production).
    #[arg(long)]
    mock_db: bool,

    /// Generate a fresh Ed25519 keypair for the Launcher Hub and print the public key hex.
    #[arg(long)]
    keygen_launcher: Option<PathBuf>,

    /// Import legacy exported accounts JSON into PostgreSQL (Argon2id hashed) and exit.
    #[arg(long)]
    import_accounts: Option<PathBuf>,
}

#[tokio::main]
async fn main() -> Result<(), Box<dyn std::error::Error>> {
    let env_filter =
        EnvFilter::try_from_default_env().unwrap_or_else(|_| EnvFilter::new("info"));
    tracing_subscriber::registry()
        .with(env_filter)
        .with(tracing_subscriber::fmt::layer())
        .with(EventBusTracingLayer)
        .init();

    let cli = Cli::parse();

    if let Some(secret_path) = cli.keygen_launcher {
        let (sk, pk) = generate_keypair_hex();
        if let Some(p) = secret_path.parent() {
            if !p.as_os_str().is_empty() {
                std::fs::create_dir_all(p)?;
            }
        }
        std::fs::write(&secret_path, &sk)?;
        println!("Generated Ed25519 secret key at {}", secret_path.display());
        println!("Public key (paste into Synaptix Launcher/src-tauri/remote_pubkey.hex):");
        println!("{pk}");
        return Ok(());
    }

    if let Some(ini_dir) = cli.import_ini {
        let bundle = import_from_dir(&ini_dir);
        bundle.config.save_toml(&cli.out)?;
        println!("Imported legacy .ini configs from {} -> {}", ini_dir.display(), cli.out.display());
        if !bundle.blocked_ips.is_empty() {
            let store = auth_config::stores::FirewallRulesStore {
                blocked_ips: bundle.blocked_ips,
                whitelist_cidrs: Vec::new(),
                dev_allowed_cidrs: bundle.config.security.dev_account_allowed_cidrs.clone(),
                window_limit: None,
            };
            store.save(PathBuf::from(&bundle.config.security.firewall_store_path).as_path())?;
        }
        return Ok(());
    }

    let mut cfg = if cli.config.exists() {
        let raw = std::fs::read_to_string(&cli.config)?;
        let on_disk: AuthServerConfig = toml::from_str(&raw)?;
        let loaded = AuthServerConfig::load_toml(&cli.config)?;
        if on_disk.security.api_bearer_token.trim().is_empty() {
            // Persist the generated token, otherwise it would change on every start
            // and the panel, bot and website could never learn it.
            loaded.save_toml(&cli.config)?;
            tracing::warn!(
                "api_bearer_token was empty; generated one and saved it to {} (comments in that file were not preserved)",
                cli.config.display()
            );
        }
        loaded
    } else if PathBuf::from("./Initialize/AccountSystem.ini").exists()
        || PathBuf::from("./Initialize/LoginSystem.ini").exists()
    {
        tracing::info!("authserver.toml not found; auto-importing legacy ./Initialize/*.ini");
        let bundle = import_from_dir(PathBuf::from(".").as_path());
        bundle.config.save_toml(&cli.config)?;
        if !bundle.blocked_ips.is_empty() {
            let store = auth_config::stores::FirewallRulesStore {
                blocked_ips: bundle.blocked_ips,
                whitelist_cidrs: Vec::new(),
                dev_allowed_cidrs: bundle.config.security.dev_account_allowed_cidrs.clone(),
                window_limit: None,
            };
            store.save(PathBuf::from(&bundle.config.security.firewall_store_path).as_path())?;
        }
        bundle.config
    } else {
        tracing::info!("Creating default {}", cli.config.display());
        let mut def = AuthServerConfig::default();
        def.ensure_api_token();
        def.save_toml(&cli.config)?;
        def
    };
    cfg.ensure_api_token();
    auth_config::worlds::validate_worlds(&cfg.worlds)?;

    if let Some(import_path) = cli.import_accounts {
        let cfg = AuthServerConfig::load_toml(&cli.config)?;
        let pg = PgAuthRepository::connect(&cfg.database).await?;
        let raw = std::fs::read_to_string(&import_path)?;
        let items: Vec<LegacyAccountImport> = serde_json::from_str(&raw)?;
        for item in &items {
            pg.import_legacy_account(item).await?;
        }
        pg.sync_sequences().await?;
        println!("Imported {} account(s) into PostgreSQL and synchronized sequences.", items.len());
        return Ok(());
    }

    // Resolve VPS HWID once and verify SynaptixLicense v1 BEFORE opening any network listeners.
    // Production mode (!mock_db) fails closed on empty customer_id or any verification failure.
    let hwid = tokio::task::spawn_blocking(get_canonical_hwid).await?;
    let masked_hwid = mask_hwid(&hwid);
    let license_state = if cli.mock_db && cfg.license.trimmed_customer_id().is_empty() {
        tracing::warn!(
            masked_hwid = %masked_hwid,
            "Running in --mock-db mode with empty [license].customer_id; license enforcement bypassed (mock_bypass)"
        );
        AuthLicenseState::mock_bypass(hwid)
    } else {
        let lic_cfg = cfg.license.clone();
        let hwid_check = hwid.clone();
        let snapshot =
            tokio::task::spawn_blocking(move || verify_license_online(&lic_cfg, &hwid_check))
                .await?;
        if !snapshot.allowed {
            tracing::error!(
                outcome = %snapshot.outcome,
                masked_hwid = %snapshot.masked_hwid,
                customer_id = ?snapshot.customer_id,
                "Startup license verification failed: {}",
                snapshot.message
            );
            return Err(format!(
                "SynaptixLicense verification failed ({}): {} [HWID: {}]",
                snapshot.outcome, snapshot.message, snapshot.masked_hwid
            )
            .into());
        }
        if snapshot.grace_cached {
            tracing::warn!(
                outcome = %snapshot.outcome,
                masked_hwid = %snapshot.masked_hwid,
                effective_max_users = snapshot.effective_max_users,
                "Running under 72h signed offline grace cache"
            );
        }
        if snapshot.expiry_warning {
            tracing::warn!(
                days_remaining = ?snapshot.days_remaining,
                expires_at = snapshot.expires_at,
                masked_hwid = %snapshot.masked_hwid,
                "License expires within 14 days; renewal required"
            );
        }
        tracing::info!(
            outcome = %snapshot.outcome,
            customer_id = ?snapshot.customer_id,
            effective_max_users = snapshot.effective_max_users,
            grace_cached = snapshot.grace_cached,
            masked_hwid = %snapshot.masked_hwid,
            "License verified on startup"
        );
        AuthLicenseState::from_snapshot(hwid, snapshot)
    };

    if !cfg.database.enabled && !cli.mock_db {
        return Err("[database].enabled is false. Enable the database, or pass --mock-db to run \
                    with the in-memory test database (seeded test accounts; never use in production)."
            .into());
    }
    let repo: Arc<dyn AuthRepository> = if cli.mock_db {
        tracing::warn!("Running with InMemoryAuthRepository (--mock-db): seeded test accounts are active");
        Arc::new(InMemoryAuthRepository::new_with_dev_seed())
    } else {
        tracing::info!(
            "Connecting to PostgreSQL {}:{} (DB: {})",
            cfg.database.host,
            cfg.database.port,
            cfg.database.database
        );
        Arc::new(PgAuthRepository::connect(&cfg.database).await?)
    };

    let login_bind = cfg.server.login_bind.clone();
    let zone_bind = cfg.server.zone_bind.clone();
    let api_bind = cfg.server.api_bind.clone();
    let enable_legacy_control = cfg.server.enable_legacy_control;
    let legacy_control_bind = cfg.server.legacy_control_bind.clone();

    let engine = AuthEngine::with_config_path_and_license(
        cfg,
        repo,
        Some(cli.config.canonicalize()?),
        license_state,
    );
    let _ = EVENT_BUS.set(Arc::clone(&engine.events));
    let _reaper = spawn_reaper(Arc::clone(&engine));
    let _alerts = spawn_alert_worker(Arc::clone(&engine));
    let license_refresher = spawn_license_refresher(Arc::clone(&engine));

    let pop_engine = Arc::clone(&engine);
    let _pop_sampler = tokio::spawn(async move {
        let mut ticker = tokio::time::interval(Duration::from_secs(300));
        ticker.tick().await;
        loop {
            ticker.tick().await;
            let snapshots = pop_engine.world_snapshots();
            for w in snapshots.into_iter().filter(|w| w.open) {
                if let Err(e) = pop_engine
                    .repo
                    .record_population_snapshot(&w.name, w.bellato, w.cora, w.accretia)
                    .await
                {
                    tracing::warn!("Failed to record population snapshot for '{}': {e}", w.name);
                }
            }
        }
    });

    let login_listener = TcpListener::bind(&login_bind).await?;
    let zone_listener = TcpListener::bind(&zone_bind).await?;
    let api_listener = TcpListener::bind(&api_bind).await?;

    let legacy_control_handle = if enable_legacy_control {
        let ctrl_listener = TcpListener::bind(&legacy_control_bind).await?;
        tracing::info!("Legacy Control listener: {legacy_control_bind}");
        Some(tokio::spawn(serve_legacy_control_listener(
            Arc::clone(&engine),
            ctrl_listener,
        )))
    } else {
        None
    };

    tracing::info!("Public Login listener  : {login_bind}");
    tracing::info!("Private Zone listener  : {zone_bind}");
    tracing::info!("Control & Launcher API : http://{api_bind}");

    let shutdown_notify = Arc::new(Notify::new());
    let app = build_router_with_shutdown(Arc::clone(&engine), Arc::clone(&shutdown_notify));

    let mut triggered_by_api = false;
    tokio::select! {
        _ = serve_login_listener(Arc::clone(&engine), login_listener) => {}
        _ = serve_zone_listener(Arc::clone(&engine), zone_listener) => {}
        res = axum::serve(
            api_listener,
            app.into_make_service_with_connect_info::<std::net::SocketAddr>(),
        ) => {
            if let Err(e) = res {
                tracing::error!("HTTP API server error: {e}");
            }
        }
        _ = shutdown_notify.notified() => {
            triggered_by_api = true;
            tracing::info!("Shutdown requested via Control API; stopping synaptix-authd cleanly.");
        }
        _ = shutdown_signal() => {
            tracing::info!("Shutdown signal received; stopping synaptix-authd cleanly.");
        }
    }

    license_refresher.abort();
    if let Some(handle) = legacy_control_handle {
        handle.abort();
    }
    if triggered_by_api {
        // Allow the in-flight HTTP 200 response from POST /api/v1/server/shutdown to flush.
        tokio::time::sleep(Duration::from_millis(100)).await;
    }
    engine.shutdown_cleanup().await;
    tracing::info!("synaptix-authd stopped cleanly.");

    Ok(())
}

async fn serve_legacy_control_listener(engine: Arc<AuthEngine>, listener: TcpListener) {
    loop {
        match listener.accept().await {
            Ok((mut stream, peer)) => {
                let Some(ipv4) = auth_core::firewall::ip_to_ipv4_strict(peer.ip()) else {
                    tracing::warn!("Dropped native IPv6 Legacy Control connection from {peer}");
                    drop(stream);
                    continue;
                };
                if !engine.firewall.is_zone_ip_allowed(ipv4) {
                    tracing::warn!("Dropped unauthorized Legacy Control connection from {peer}");
                    drop(stream);
                    continue;
                }
                tracing::info!("Accepted Legacy Control connection from {peer}");
                tokio::spawn(async move {
                    let mut buf = [0u8; 1024];
                    loop {
                        match stream.read(&mut buf).await {
                            Ok(0) => {
                                tracing::info!("Legacy Control client {peer} disconnected");
                                break;
                            }
                            Ok(n) => {
                                tracing::info!("Legacy Control received {n} bytes from {peer}");
                            }
                            Err(e) => {
                                tracing::warn!("Legacy Control read error from {peer}: {e}");
                                break;
                            }
                        }
                    }
                });
            }
            Err(e) => {
                tracing::warn!("Legacy Control accept error: {e}");
                tokio::time::sleep(Duration::from_millis(50)).await;
            }
        }
    }
}

async fn shutdown_signal() {
    let ctrl_c = async {
        let _ = tokio::signal::ctrl_c().await;
    };
    #[cfg(unix)]
    let terminate = async {
        if let Ok(mut sig) =
            tokio::signal::unix::signal(tokio::signal::unix::SignalKind::terminate())
        {
            sig.recv().await;
        }
    };
    #[cfg(not(unix))]
    let terminate = std::future::pending::<()>();

    tokio::select! {
        _ = ctrl_c => {}
        _ = terminate => {}
    }
}
