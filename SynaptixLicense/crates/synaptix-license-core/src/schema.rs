//! Frozen `SynaptixLicense v1` JSON schemas and forward-compatible parsers.
//!
//! Unknown JSON fields are intentionally ignored so future schema additions never break
//! older consumers. Any document whose `schema` field does not equal [`SCHEMA_VERSION`]
//! (`1`) is rejected.

use std::fmt;

use serde::{Deserialize, Serialize};
use thiserror::Error;

use crate::{
    DEFAULT_LAUNCHER_GRACE_HOURS, DEFAULT_STUDIO_GRACE_HOURS, MAX_AUTH_SERVER_USERS,
    SCHEMA_VERSION,
};

/// Errors produced while parsing or validating `SynaptixLicense v1` documents.
#[derive(Debug, Error)]
pub enum SchemaError {
    /// The JSON document could not be deserialized.
    #[error("invalid license JSON: {0}")]
    InvalidJson(#[from] serde_json::Error),

    /// The document declares an unsupported schema version.
    #[error("unsupported license schema version: expected {expected}, found {found}")]
    UnsupportedSchema { expected: u32, found: u32 },

    /// The `customer_id` slug failed validation.
    #[error("invalid customer_id '{0}': must be 1..=64 ASCII lowercase alphanumeric, '-' or '_' characters")]
    InvalidCustomerId(String),

    /// The AuthServer `max_users` setting exceeds the protocol ceiling (`2532`).
    #[error("auth_server.max_users ({found}) exceeds hard maximum ({max_allowed})")]
    AuthMaxUsersExceeded { max_allowed: u32, found: u32 },
}

/// Lifecycle status of a Studio tool license or customer deployment license.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash, Serialize, Deserialize)]
#[serde(rename_all = "lowercase")]
pub enum LicenseStatus {
    Active,
    Revoked,
    Suspended,
}

impl fmt::Display for LicenseStatus {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Self::Active => f.write_str("active"),
            Self::Revoked => f.write_str("revoked"),
            Self::Suspended => f.write_str("suspended"),
        }
    }
}

fn default_studio_grace_hours() -> u32 {
    DEFAULT_STUDIO_GRACE_HOURS
}

fn default_launcher_grace_hours() -> u32 {
    DEFAULT_LAUNCHER_GRACE_HOURS
}

/// Single licensed seat inside `v1/studio/licenses.json`.
///
/// Only salted SHA-256 hashes (`key_hash`, `hwid_hash`) are published; raw license keys
/// and raw HWIDs must never appear in this struct.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct StudioEntry {
    pub id: String,
    pub label: String,
    pub status: LicenseStatus,
    pub tier: String,
    pub salt: String,
    pub key_hash: String,
    pub hwid_hash: String,
    #[serde(default)]
    pub expires_at: u64,
    #[serde(default)]
    pub features: Vec<String>,
}

/// Signed Studio tool registry stored at `v1/studio/licenses.json`.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct StudioRegistryV1 {
    pub schema: u32,
    pub product: String,
    pub revision: u64,
    pub generated_at: u64,
    #[serde(default = "default_studio_grace_hours")]
    pub offline_grace_hours: u32,
    #[serde(default)]
    pub entries: Vec<StudioEntry>,
}

impl StudioRegistryV1 {
    /// Creates an empty, valid `StudioRegistryV1` suitable for repository initialization.
    pub fn empty() -> Self {
        Self {
            schema: SCHEMA_VERSION,
            product: "studio".to_string(),
            revision: 0,
            generated_at: 0,
            offline_grace_hours: DEFAULT_STUDIO_GRACE_HOURS,
            entries: Vec::new(),
        }
    }

    /// Parses raw JSON bytes into a [`StudioRegistryV1`], rejecting `schema != 1`.
    pub fn parse_json(bytes: &[u8]) -> Result<Self, SchemaError> {
        let registry: Self = serde_json::from_slice(bytes)?;
        if registry.schema != SCHEMA_VERSION {
            return Err(SchemaError::UnsupportedSchema {
                expected: SCHEMA_VERSION,
                found: registry.schema,
            });
        }
        Ok(registry)
    }

    /// Validates structural invariants of this registry document.
    pub fn validate(&self) -> Result<(), SchemaError> {
        if self.schema != SCHEMA_VERSION {
            return Err(SchemaError::UnsupportedSchema {
                expected: SCHEMA_VERSION,
                found: self.schema,
            });
        }
        Ok(())
    }
}

/// Launcher entitlement block inside [`CustomerProductsV1`].
#[derive(Debug, Clone, Default, PartialEq, Eq, Serialize, Deserialize)]
#[serde(default)]
pub struct LauncherProductConfig {
    pub enabled: bool,
    pub message: String,
}

/// AuthServer entitlement block inside [`CustomerProductsV1`].
#[derive(Debug, Clone, Default, PartialEq, Eq, Serialize, Deserialize)]
#[serde(default)]
pub struct AuthServerProductConfig {
    pub enabled: bool,
    pub max_users: u32,
}

/// GuardServer entitlement block inside [`CustomerProductsV1`].
#[derive(Debug, Clone, Default, PartialEq, Eq, Serialize, Deserialize)]
#[serde(default)]
pub struct GuardServerProductConfig {
    pub enabled: bool,
    pub allowed_mods: Vec<String>,
}

/// Website entitlement block inside [`CustomerProductsV1`].
#[derive(Debug, Clone, Default, PartialEq, Eq, Serialize, Deserialize)]
#[serde(default)]
pub struct WebsiteProductConfig {
    pub enabled: bool,
}

/// Product entitlement bundle inside a customer deployment license.
#[derive(Debug, Clone, Default, PartialEq, Eq, Serialize, Deserialize)]
#[serde(default)]
pub struct CustomerProductsV1 {
    pub launcher: LauncherProductConfig,
    pub auth_server: AuthServerProductConfig,
    pub guard_server: GuardServerProductConfig,
    pub website: WebsiteProductConfig,
}

/// Signed customer deployment license stored at `v1/customers/<customer_id>.json`.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct CustomerLicenseV1 {
    pub schema: u32,
    pub customer_id: String,
    pub display_name: String,
    pub status: LicenseStatus,
    pub revision: u64,
    pub generated_at: u64,
    #[serde(default)]
    pub expires_at: u64,
    #[serde(default = "default_launcher_grace_hours")]
    pub offline_grace_hours: u32,
    pub salt: String,
    #[serde(default)]
    pub server_hwid_hashes: Vec<String>,
    #[serde(default)]
    pub products: CustomerProductsV1,
}

impl CustomerLicenseV1 {
    /// Parses raw JSON bytes into a [`CustomerLicenseV1`], rejecting `schema != 1`.
    pub fn parse_json(bytes: &[u8]) -> Result<Self, SchemaError> {
        let license: Self = serde_json::from_slice(bytes)?;
        if license.schema != SCHEMA_VERSION {
            return Err(SchemaError::UnsupportedSchema {
                expected: SCHEMA_VERSION,
                found: license.schema,
            });
        }
        Ok(license)
    }

    /// Validates structural and policy invariants of this customer license document.
    pub fn validate(&self) -> Result<(), SchemaError> {
        if self.schema != SCHEMA_VERSION {
            return Err(SchemaError::UnsupportedSchema {
                expected: SCHEMA_VERSION,
                found: self.schema,
            });
        }
        if !is_valid_customer_id(&self.customer_id) {
            return Err(SchemaError::InvalidCustomerId(self.customer_id.clone()));
        }
        if self.products.auth_server.max_users > MAX_AUTH_SERVER_USERS {
            return Err(SchemaError::AuthMaxUsersExceeded {
                max_allowed: MAX_AUTH_SERVER_USERS,
                found: self.products.auth_server.max_users,
            });
        }
        Ok(())
    }
}

/// Returns `true` if `id` is a valid customer slug (`1..=64` ASCII `[a-z0-9_-]`).
pub fn is_valid_customer_id(id: &str) -> bool {
    !id.is_empty()
        && id.len() <= 64
        && id
            .bytes()
            .all(|b| b.is_ascii_lowercase() || b.is_ascii_digit() || b == b'-' || b == b'_')
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn studio_registry_ignores_unknown_fields_and_rejects_bad_schema() {
        let json = br#"{
            "schema": 1,
            "product": "studio",
            "revision": 7,
            "generated_at": 1765000000,
            "offline_grace_hours": 72,
            "future_top_level": { "nested": true },
            "entries": [{
                "id": "stu-001",
                "label": "Test Seat",
                "status": "active",
                "tier": "pro",
                "salt": "0123456789abcdef",
                "key_hash": "aaaa",
                "hwid_hash": "bbbb",
                "expires_at": 0,
                "features": ["map_editor"],
                "future_entry_field": 42
            }]
        }"#;

        let parsed = StudioRegistryV1::parse_json(json).expect("v1 with extra fields must parse");
        assert_eq!(parsed.schema, 1);
        assert_eq!(parsed.revision, 7);
        assert_eq!(parsed.entries.len(), 1);
        assert_eq!(parsed.entries[0].status, LicenseStatus::Active);

        let v2 = br#"{"schema":2,"product":"studio","revision":1,"generated_at":1,"entries":[]}"#;
        let err = StudioRegistryV1::parse_json(v2).unwrap_err();
        assert!(matches!(
            err,
            SchemaError::UnsupportedSchema {
                expected: 1,
                found: 2
            }
        ));
    }

    #[test]
    fn customer_license_ignores_unknown_fields_and_validates_constraints() {
        let json = br#"{
            "schema": 1,
            "customer_id": "rf_valkyrie-01",
            "display_name": "RF Valkyrie",
            "status": "suspended",
            "revision": 3,
            "generated_at": 1765000000,
            "expires_at": 0,
            "offline_grace_hours": 24,
            "salt": "0123456789abcdef0123456789abcdef",
            "server_hwid_hashes": ["cccc"],
            "unknown_flag": true,
            "products": {
                "launcher": { "enabled": true, "message": "Welcome", "extra": 1 },
                "auth_server": { "enabled": true, "max_users": 2532 },
                "guard_server": { "enabled": true, "allowed_mods": ["fps_unlock"] },
                "website": { "enabled": false },
                "future_product": { "enabled": true }
            }
        }"#;

        let mut lic = CustomerLicenseV1::parse_json(json).expect("v1 customer must parse");
        assert_eq!(lic.status, LicenseStatus::Suspended);
        assert!(lic.validate().is_ok());

        lic.products.auth_server.max_users = MAX_AUTH_SERVER_USERS + 1;
        assert!(matches!(
            lic.validate(),
            Err(SchemaError::AuthMaxUsersExceeded {
                max_allowed: 2532,
                found: 2533
            })
        ));

        lic.products.auth_server.max_users = 1000;
        lic.customer_id = "Invalid/Slug".to_string();
        assert!(matches!(lic.validate(), Err(SchemaError::InvalidCustomerId(_))));

        let bad_schema = br#"{
            "schema": 99,
            "customer_id": "demo",
            "display_name": "Demo",
            "status": "active",
            "revision": 1,
            "generated_at": 1,
            "salt": "abcd"
        }"#;
        assert!(matches!(
            CustomerLicenseV1::parse_json(bad_schema),
            Err(SchemaError::UnsupportedSchema {
                expected: 1,
                found: 99
            })
        ));
    }
}
