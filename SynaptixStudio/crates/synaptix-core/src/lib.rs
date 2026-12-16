pub mod license;
pub mod paths;
pub mod security;
pub mod settings;

pub use license::{LicenseManager, OFFICIAL_LICENSE_PUBKEY_HEX};
pub use paths::{StudioVersion, WorkspacePaths, SUPPORTED_LOCALES};
pub use security::init_security_guard;
pub use settings::AppSettings;
pub use synaptix_license_core::{StudioVerifyResult, VerifyOutcome, DEFAULT_STUDIO_GRACE_HOURS};
