//! `synaptix-license-core` — Shared cryptographic, schema, HWID, HTTPS fetch, signed offline
//! cache, and verification SDK for `SynaptixLicense v1`.
//!
//! Designed to compile cleanly on both `x86_64-pc-windows-msvc` and `i686-pc-windows-msvc`
//! with optional `hwid` and `fetch` features and zero panics in library code (`panic = "abort"`
//! safe for `synaptix_engine` and lightweight binaries).

pub mod cache;
pub mod crypto;
#[cfg(feature = "fetch")]
pub mod fetch;
#[cfg(feature = "hwid")]
pub mod hwid;
pub mod schema;
pub mod verify;

/// Frozen `SynaptixLicense v1` schema version.
pub const SCHEMA_VERSION: u32 = 1;

/// Domain separation prefix for all salted SHA-256 key and HWID hashes.
pub const HASH_DOMAIN: &str = "SYNAPTIX-LIC-V1";

/// Default offline grace period for Studio tools (72 hours).
pub const DEFAULT_STUDIO_GRACE_HOURS: u32 = 72;

/// Default offline grace period for player-facing Launchers (24 hours).
pub const DEFAULT_LAUNCHER_GRACE_HOURS: u32 = 24;

/// Default offline grace period for customer VPS servers (AuthServer & GuardServer, 72 hours).
pub const DEFAULT_SERVER_GRACE_HOURS: u32 = 72;

/// Hard RF Online AoP 4.15 protocol cap for AuthServer `max_users`.
pub const MAX_AUTH_SERVER_USERS: u32 = 2532;

/// Default GitHub Pages base URL serving signed `v1` license artifacts.
pub const DEFAULT_PAGES_BASE_URL: &str = "https://nyx0xx.github.io/synaptix-licenses/v1";

/// Returns the default GitHub Pages URL for the Studio tool registry (`v1/studio/licenses.json`).
pub fn default_studio_registry_url() -> String {
    format!("{DEFAULT_PAGES_BASE_URL}/studio/licenses.json")
}

/// Returns the default GitHub Pages URL for a customer license (`v1/customers/<customer_id>.json`).
pub fn default_customer_license_url(customer_id: &str) -> String {
    format!("{DEFAULT_PAGES_BASE_URL}/customers/{customer_id}.json")
}

// Re-export key types and helpers at crate root for ergonomic consumption across CLI, Tauri,
// Launcher, Studio, AuthServer, and GuardServer.
pub use cache::{check_grace_window, CacheError, CacheMeta, CachedPayload, SignedCache};
pub use crypto::{
    check_plaintext_leaks, constant_time_eq, decode_hex, encode_hex, generate_random_salt_hex,
    generate_seed_hex, generate_studio_key, normalize_value, public_key_from_seed_hex,
    salted_hash, sign_bytes, to_canonical_lf_json, verify_detached_signature, CryptoError,
};
#[cfg(feature = "fetch")]
pub use fetch::{
    fetch_signed, url_allowed, FetchError, FETCH_TIMEOUT_SECS, MAX_LICENSE_JSON_BYTES,
    MAX_SIG_BYTES,
};
#[cfg(feature = "hwid")]
pub use hwid::{get_canonical_hwid, mask_hwid, UNKNOWN_HWID};
pub use schema::{
    is_valid_customer_id, AuthServerProductConfig, CustomerLicenseV1, CustomerProductsV1,
    GuardServerProductConfig, LauncherProductConfig, LicenseStatus, SchemaError, StudioEntry,
    StudioRegistryV1, WebsiteProductConfig,
};
pub use verify::{
    now_unix, resolve_customer_license, resolve_customer_license_at, resolve_studio_license,
    resolve_studio_license_at, verify_customer_bytes_at, verify_studio_bytes_at,
    CustomerVerifyResult, StudioVerifyResult, VerifyOutcome,
};
#[cfg(feature = "fetch")]
pub use verify::{
    verify_customer_online, verify_customer_online_at, verify_studio_online,
    verify_studio_online_at,
};
