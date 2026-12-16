//! Unified LoginServer + AccountServer core engine (`auth-core`).
//!
//! Eliminates the legacy loopback TCP `27000` hop by uniting Login Lobby state,
//! `ZoneServer` World state, `TrafficGuard` firewall, and SQL persistence in one
//! async `tokio` engine.

pub mod alerts;
pub mod engine;
pub mod events;
pub mod firewall;
pub mod license;
pub mod login_listener;
pub mod mailer;
pub mod reaper;
pub mod zone_listener;

pub use alerts::spawn_alert_worker;
pub use license::{
    spawn_license_refresher, AuthLicenseState, LicenseSnapshot, SYNAPTIX_LICENSE_PUBKEY_HEX,
};
pub use mailer::{MailOutboxEntry, Mailer};

pub use engine::{
    AuthEngine, EngineOverview, SessionPhase, SessionSnapshot, WorldSnapshot,
};
pub use events::{AuditEvent, LivePushEvent, LogEntry};
pub use firewall::{FirewallSnapshot, TrafficGuard};
pub use login_listener::serve_login_listener;
pub use reaper::spawn_reaper;
pub use zone_listener::{
    clamp_zone_max_users, clamp_zone_max_users_with_cap, serve_zone_listener,
    track_zone_ping_jitter,
};
