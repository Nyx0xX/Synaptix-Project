use serde::{Deserialize, Serialize};
use synaptix_license_core::LicenseStatus;

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct AppConfigDto {
    pub repo_path: String,
    pub signing_key_path: String,
    pub vault_path: String,
    pub config_path: String,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct KeyStatusDto {
    pub path: String,
    pub exists: bool,
    pub public_key_hex: Option<String>,
    pub fingerprint: Option<String>,
    pub error: Option<String>,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct RepoStatusDto {
    pub path: String,
    pub exists: bool,
    pub is_git_repo: bool,
    pub has_gitattributes: bool,
    pub gitattributes_valid: bool,
    pub has_studio_file: bool,
    pub git_branch: Option<String>,
    pub git_remote_url: Option<String>,
    pub git_dirty: bool,
    pub error: Option<String>,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct StudioLicenseViewDto {
    pub id: String,
    pub label: String,
    pub status: LicenseStatus,
    pub tier: String,
    pub salt: String,
    pub key_hash: String,
    pub hwid_hash: String,
    pub expires_at: u64,
    pub features: Vec<String>,
    pub plaintext_key: Option<String>,
    pub plaintext_hwid: Option<String>,
    pub masked_hwid: Option<String>,
    pub notes: String,
    pub created_at: Option<u64>,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct CustomerLicenseViewDto {
    pub customer_id: String,
    pub display_name: String,
    pub status: LicenseStatus,
    pub revision: u64,
    pub generated_at: u64,
    pub expires_at: u64,
    pub offline_grace_hours: u32,
    pub salt: String,
    pub server_hwid_hashes: Vec<String>,
    pub plaintext_server_hwids: Vec<String>,
    pub extra_hwid_hashes: Vec<String>,
    pub launcher_enabled: bool,
    pub launcher_message: String,
    pub auth_enabled: bool,
    pub auth_max_users: u32,
    pub guard_enabled: bool,
    pub guard_allowed_mods: Vec<String>,
    pub website_enabled: bool,
    pub notes: String,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct AppStateDto {
    pub config: AppConfigDto,
    pub key_status: KeyStatusDto,
    pub repo_status: RepoStatusDto,
    pub studio_revision: u64,
    pub studio_generated_at: u64,
    pub studio_offline_grace_hours: u32,
    pub studio_entries: Vec<StudioLicenseViewDto>,
    pub customers: Vec<CustomerLicenseViewDto>,
    pub has_staged_changes: bool,
    pub staged_change_count: usize,
    pub last_created_studio_id: Option<String>,
    pub max_auth_server_users: u32,
    pub load_warnings: Vec<String>,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct CreateStudioLicenseInput {
    pub label: String,
    pub tier: String,
    pub hwid: String,
    pub expires_at: u64,
    pub features: Vec<String>,
    pub notes: String,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct UpdateStudioLicenseInput {
    pub id: String,
    pub label: Option<String>,
    pub tier: Option<String>,
    pub status: Option<LicenseStatus>,
    pub expires_at: Option<u64>,
    pub features: Option<Vec<String>>,
    pub notes: Option<String>,
    pub hwid: Option<String>,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct UpsertCustomerInput {
    pub customer_id: String,
    pub display_name: String,
    pub status: LicenseStatus,
    pub expires_at: u64,
    pub offline_grace_hours: u32,
    pub server_hwids: Vec<String>,
    pub extra_hwid_hashes: Vec<String>,
    pub launcher_enabled: bool,
    pub launcher_message: String,
    pub auth_enabled: bool,
    pub auth_max_users: u32,
    pub guard_enabled: bool,
    pub guard_allowed_mods: Vec<String>,
    pub website_enabled: bool,
    pub notes: String,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct StagedFileDiffDto {
    pub rel_path: String,
    pub change_kind: String,
    pub disk_revision: Option<u64>,
    pub next_revision: Option<u64>,
    pub before_json: String,
    pub staged_json: String,
    pub leak_findings: Vec<String>,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct PublishPreviewDto {
    pub files: Vec<StagedFileDiffDto>,
    pub warnings: Vec<String>,
    pub leak_check_passed: bool,
    pub has_changes: bool,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct DryRunFileResultDto {
    pub rel_path: String,
    pub ok: bool,
    pub revision: u64,
    pub signature_hex_prefix: Option<String>,
    pub errors: Vec<String>,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct DryRunResultDto {
    pub passed: bool,
    pub key_ok: bool,
    pub gitattributes_ok: bool,
    pub leak_check_passed: bool,
    pub public_key_hex: Option<String>,
    pub files: Vec<DryRunFileResultDto>,
    pub errors: Vec<String>,
    pub warnings: Vec<String>,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct PublishResultDto {
    pub success: bool,
    pub committed: bool,
    pub pushed: bool,
    pub commit_hash: Option<String>,
    pub written_files: Vec<String>,
    pub deleted_files: Vec<String>,
    pub logs: Vec<String>,
    pub state: AppStateDto,
}
