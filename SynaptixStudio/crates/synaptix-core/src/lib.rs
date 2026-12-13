pub mod license;
pub mod paths;
pub mod security;
pub mod settings;

pub use license::{LicenseApiResult, LicenseManager};
pub use paths::{StudioVersion, WorkspacePaths, SUPPORTED_LOCALES};
pub use security::init_security_guard;
pub use settings::AppSettings;
