use std::collections::{BTreeMap, BTreeSet};
use std::fs;
use std::path::{Path, PathBuf};
use std::sync::{Arc, Mutex};

use synaptix_license_core::{
    check_plaintext_leaks, generate_random_salt_hex, generate_studio_key, normalize_value,
    public_key_from_seed_hex, salted_hash, sign_bytes, to_canonical_lf_json,
    verify_detached_signature, AuthServerProductConfig, CustomerLicenseV1, CustomerProductsV1,
    GuardServerProductConfig, LauncherProductConfig, LicenseStatus, StudioEntry, StudioRegistryV1,
    WebsiteProductConfig, MAX_AUTH_SERVER_USERS, SCHEMA_VERSION,
};

use crate::config::{
    default_config_path, default_vault_path, ensure_path_outside_git_repo, mask_hwid_display,
    now_unix_secs, write_atomic_lf, ManagerConfig,
};
use crate::models::{
    AppConfigDto, AppStateDto, CreateStudioLicenseInput, CustomerLicenseViewDto,
    DryRunFileResultDto, DryRunResultDto, KeyStatusDto, PublishPreviewDto, PublishResultDto,
    RepoStatusDto, StagedFileDiffDto, StudioLicenseViewDto, UpdateStudioLicenseInput,
    UpsertCustomerInput,
};
use crate::repo::{
    empty_studio_registry, ensure_repo_gitattributes, generate_master_key_file,
    git_stage_commit_and_optional_push, init_license_repo_dir, inspect_repo, inspect_signing_key,
    load_disk_repo_state, read_seed_hex_from_file, setup_git_repository_dir, DiskRepoState,
};
use crate::vault::{CustomerVaultRecord, OperatorVault, StudioVaultRecord};

pub struct LicenseManagerService {
    inner: Mutex<ManagerInner>,
}

struct ManagerInner {
    config_path: PathBuf,
    vault_path: PathBuf,
    config: ManagerConfig,
    vault: OperatorVault,
    disk: DiskRepoState,
    staged_studio: StudioRegistryV1,
    staged_customers: BTreeMap<String, CustomerLicenseV1>,
    last_created_studio_id: Option<String>,
    load_warnings: Vec<String>,
}

impl Default for LicenseManagerService {
    fn default() -> Self {
        Self::with_paths(default_config_path(), default_vault_path())
    }
}

impl LicenseManagerService {
    pub fn with_paths(config_path: PathBuf, vault_path: PathBuf) -> Self {
        let mut warnings = Vec::new();

        let config = match ManagerConfig::load(&config_path) {
            Ok(c) => c,
            Err(e) => {
                warnings.push(e);
                ManagerConfig::default()
            }
        };

        let vault = match OperatorVault::load(&vault_path) {
            Ok(v) => v,
            Err(e) => {
                warnings.push(e);
                OperatorVault::default()
            }
        };

        let disk = load_disk_repo_state(Path::new(&config.repo_path));
        warnings.extend(disk.warnings.clone());

        let staged_studio = disk
            .studio
            .clone()
            .unwrap_or_else(empty_studio_registry);
        let staged_customers = disk
            .customers
            .iter()
            .map(|(k, v)| (k.clone(), v.license.clone()))
            .collect();

        Self {
            inner: Mutex::new(ManagerInner {
                config_path,
                vault_path,
                config,
                vault,
                disk,
                staged_studio,
                staged_customers,
                last_created_studio_id: None,
                load_warnings: warnings,
            }),
        }
    }

    fn lock_inner(&self) -> Result<std::sync::MutexGuard<'_, ManagerInner>, String> {
        self.inner
            .lock()
            .map_err(|_| "License manager state lock was poisoned.".to_string())
    }

    pub fn get_app_state(&self) -> Result<AppStateDto, String> {
        let inner = self.lock_inner()?;
        Ok(inner.build_app_state_dto())
    }

    pub fn save_config(
        &self,
        repo_path: String,
        signing_key_path: String,
    ) -> Result<AppStateDto, String> {
        let mut inner = self.lock_inner()?;
        let repo_trimmed = repo_path.trim().to_string();
        let key_trimmed = signing_key_path.trim().to_string();

        if key_trimmed.is_empty() {
            return Err("Signing key path cannot be empty.".to_string());
        }

        let repo_opt = if repo_trimmed.is_empty() {
            None
        } else {
            Some(Path::new(&repo_trimmed))
        };
        ensure_path_outside_git_repo(Path::new(&key_trimmed), repo_opt, "master signing key")?;

        let repo_changed = inner.config.repo_path != repo_trimmed;
        inner.config.repo_path = repo_trimmed;
        inner.config.signing_key_path = key_trimmed;
        inner.config.save(&inner.config_path)?;

        if repo_changed {
            inner.reload_from_disk();
        }
        Ok(inner.build_app_state_dto())
    }

    pub fn generate_master_key(&self) -> Result<KeyStatusDto, String> {
        let inner = self.lock_inner()?;
        let key_path = Path::new(&inner.config.signing_key_path);
        let repo_opt = if inner.config.repo_path.trim().is_empty() {
            None
        } else {
            Some(Path::new(&inner.config.repo_path))
        };
        generate_master_key_file(key_path, repo_opt)
    }

    pub fn init_license_repo(&self, target_dir: String) -> Result<RepoStatusDto, String> {
        let mut inner = self.lock_inner()?;
        let trimmed = target_dir.trim();
        if trimmed.is_empty() {
            return Err("Target repository path cannot be empty.".to_string());
        }
        let target_path = Path::new(trimmed);
        let status = init_license_repo_dir(target_path)?;

        // Refresh disk baseline if initializing the currently configured repo and no staged edits exist.
        if same_path_str(&inner.config.repo_path, trimmed) && !inner.has_staged_changes() {
            inner.reload_from_disk();
        }

        Ok(status)
    }

    pub fn setup_git_repository(
        &self,
        repo_path: String,
        branch: String,
        remote_url: String,
    ) -> Result<AppStateDto, String> {
        let mut inner = self.lock_inner()?;
        let repo_trimmed = repo_path.trim().to_string();
        if repo_trimmed.is_empty() {
            return Err("Repository path cannot be empty.".to_string());
        }

        let target_path = Path::new(&repo_trimmed);
        ensure_path_outside_git_repo(
            Path::new(&inner.config.signing_key_path),
            Some(target_path),
            "master signing key",
        )?;
        ensure_path_outside_git_repo(&inner.vault_path, Some(target_path), "operator vault")?;

        setup_git_repository_dir(target_path, &branch, &remote_url)?;

        let repo_changed = !same_path_str(&inner.config.repo_path, &repo_trimmed);
        if repo_changed {
            inner.config.repo_path = repo_trimmed;
            inner.config.save(&inner.config_path)?;
            inner.reload_from_disk();
        } else if !inner.has_staged_changes() {
            inner.reload_from_disk();
        }

        Ok(inner.build_app_state_dto())
    }

    pub fn create_studio_license(
        &self,
        input: CreateStudioLicenseInput,
    ) -> Result<AppStateDto, String> {
        let mut inner = self.lock_inner()?;

        let label = input.label.trim().to_string();
        if label.is_empty() {
            return Err("License label cannot be empty.".to_string());
        }
        let hwid_norm = normalize_value(&input.hwid);
        if hwid_norm.is_empty() {
            return Err("Buyer HWID cannot be empty.".to_string());
        }
        let tier = {
            let t = input.tier.trim();
            if t.is_empty() {
                "standard".to_string()
            } else {
                t.to_string()
            }
        };
        let features = clean_string_list(&input.features);

        let id = generate_unique_studio_id(&inner.staged_studio.entries)?;
        let plaintext_key = generate_studio_key()
            .map_err(|e| format!("Failed to generate Studio license key: {e}"))?;
        let salt = generate_random_salt_hex(16)
            .map_err(|e| format!("Failed to generate random salt: {e}"))?;

        let key_hash = salted_hash(&salt, &plaintext_key);
        let hwid_hash = salted_hash(&salt, &hwid_norm);

        let created_at = now_unix_secs();
        let vault_record = StudioVaultRecord {
            id: id.clone(),
            label: label.clone(),
            plaintext_key,
            plaintext_hwid: hwid_norm,
            notes: input.notes.trim().to_string(),
            created_at,
        };

        let mut next_vault = inner.vault.clone();
        next_vault.studio.insert(id.clone(), vault_record);
        let repo_opt = repo_path_opt(&inner.config.repo_path);
        next_vault.save(&inner.vault_path, repo_opt)?;
        inner.vault = next_vault;

        inner.staged_studio.schema = SCHEMA_VERSION;
        if inner.staged_studio.product.trim().is_empty() {
            inner.staged_studio.product = "studio".to_string();
        }
        inner.staged_studio.entries.push(StudioEntry {
            id: id.clone(),
            label,
            status: LicenseStatus::Active,
            tier,
            salt,
            key_hash,
            hwid_hash,
            expires_at: input.expires_at,
            features,
        });
        inner.last_created_studio_id = Some(id);

        Ok(inner.build_app_state_dto())
    }

    pub fn update_studio_license(
        &self,
        input: UpdateStudioLicenseInput,
    ) -> Result<AppStateDto, String> {
        let mut inner = self.lock_inner()?;

        let idx = inner
            .staged_studio
            .entries
            .iter()
            .position(|e| e.id == input.id)
            .ok_or_else(|| format!("Studio license '{}' not found.", input.id))?;

        let mut updated = inner.staged_studio.entries[idx].clone();
        let mut vault_dirty = false;
        let mut next_vault = inner.vault.clone();

        if let Some(new_label) = input.label {
            let trimmed = new_label.trim().to_string();
            if trimmed.is_empty() {
                return Err("License label cannot be empty.".to_string());
            }
            updated.label = trimmed.clone();
            if let Some(rec) = next_vault.studio.get_mut(&updated.id) {
                rec.label = trimmed;
                vault_dirty = true;
            }
        }

        if let Some(new_tier) = input.tier {
            let trimmed = new_tier.trim().to_string();
            if trimmed.is_empty() {
                return Err("License tier cannot be empty.".to_string());
            }
            updated.tier = trimmed;
        }

        if let Some(new_status) = input.status {
            updated.status = new_status;
        }

        if let Some(new_expires_at) = input.expires_at {
            updated.expires_at = new_expires_at;
        }

        if let Some(new_features) = input.features {
            updated.features = clean_string_list(&new_features);
        }

        if let Some(new_hwid) = input.hwid {
            let hwid_norm = normalize_value(&new_hwid);
            if hwid_norm.is_empty() {
                return Err("Rebound HWID cannot be empty.".to_string());
            }
            updated.hwid_hash = salted_hash(&updated.salt, &hwid_norm);
            let rec = next_vault
                .studio
                .entry(updated.id.clone())
                .or_insert_with(|| StudioVaultRecord {
                    id: updated.id.clone(),
                    label: updated.label.clone(),
                    plaintext_key: String::new(),
                    plaintext_hwid: String::new(),
                    notes: String::new(),
                    created_at: now_unix_secs(),
                });
            rec.plaintext_hwid = hwid_norm;
            vault_dirty = true;
        }

        if let Some(new_notes) = input.notes {
            let rec = next_vault
                .studio
                .entry(updated.id.clone())
                .or_insert_with(|| StudioVaultRecord {
                    id: updated.id.clone(),
                    label: updated.label.clone(),
                    plaintext_key: String::new(),
                    plaintext_hwid: String::new(),
                    notes: String::new(),
                    created_at: now_unix_secs(),
                });
            rec.notes = new_notes.trim().to_string();
            vault_dirty = true;
        }

        if vault_dirty {
            let repo_opt = repo_path_opt(&inner.config.repo_path);
            next_vault.save(&inner.vault_path, repo_opt)?;
            inner.vault = next_vault;
        }

        inner.staged_studio.entries[idx] = updated;
        inner.last_created_studio_id = None;

        Ok(inner.build_app_state_dto())
    }

    pub fn upsert_customer_license(
        &self,
        input: UpsertCustomerInput,
    ) -> Result<AppStateDto, String> {
        let mut inner = self.lock_inner()?;

        let customer_id = input.customer_id.trim().to_string();
        validate_customer_id(&customer_id)?;

        let display_name = input.display_name.trim().to_string();
        if display_name.is_empty() {
            return Err("Customer display_name cannot be empty.".to_string());
        }

        if input.auth_max_users > MAX_AUTH_SERVER_USERS {
            return Err(format!(
                "AuthServer max_users ({}) exceeds the hard Synaptix protocol ceiling of {}.",
                input.auth_max_users, MAX_AUTH_SERVER_USERS
            ));
        }

        let existing = inner.staged_customers.get(&customer_id).cloned();
        let salt = match &existing {
            Some(c) if !c.salt.trim().is_empty() => c.salt.clone(),
            _ => generate_random_salt_hex(16)
                .map_err(|e| format!("Failed to generate customer salt: {e}"))?,
        };

        let normalized_hwids = clean_and_normalize_hwids(&input.server_hwids);
        let mut server_hwid_hashes = Vec::new();
        let mut seen_hashes = BTreeSet::new();

        for hwid in &normalized_hwids {
            let h = salted_hash(&salt, hwid);
            if seen_hashes.insert(h.clone()) {
                server_hwid_hashes.push(h);
            }
        }

        for raw_extra in &input.extra_hwid_hashes {
            let h = raw_extra.trim().to_ascii_lowercase();
            if h.is_empty() {
                continue;
            }
            if !is_sha256_hex(&h) {
                return Err(format!(
                    "Invalid extra HWID hash '{}': expected a 64-character hex SHA-256 hash. Put plaintext HWIDs in server_hwids instead.",
                    raw_extra.trim()
                ));
            }
            if seen_hashes.insert(h.clone()) {
                server_hwid_hashes.push(h);
            }
        }

        let allowed_mods = clean_string_list(&input.guard_allowed_mods);
        let (revision, generated_at) = existing
            .as_ref()
            .map(|c| (c.revision, c.generated_at))
            .unwrap_or((0, 0));

        let license = CustomerLicenseV1 {
            schema: SCHEMA_VERSION,
            customer_id: customer_id.clone(),
            display_name,
            status: input.status,
            revision,
            generated_at,
            expires_at: input.expires_at,
            offline_grace_hours: input.offline_grace_hours,
            salt,
            server_hwid_hashes,
            products: CustomerProductsV1 {
                launcher: LauncherProductConfig {
                    enabled: input.launcher_enabled,
                    message: input.launcher_message.trim().to_string(),
                },
                auth_server: AuthServerProductConfig {
                    enabled: input.auth_enabled,
                    max_users: input.auth_max_users,
                },
                guard_server: GuardServerProductConfig {
                    enabled: input.guard_enabled,
                    allowed_mods,
                },
                website: WebsiteProductConfig {
                    enabled: input.website_enabled,
                },
            },
        };

        let mut next_vault = inner.vault.clone();
        next_vault.customers.insert(
            customer_id.clone(),
            CustomerVaultRecord {
                customer_id: customer_id.clone(),
                server_hwids: normalized_hwids,
                notes: input.notes.trim().to_string(),
            },
        );
        let repo_opt = repo_path_opt(&inner.config.repo_path);
        next_vault.save(&inner.vault_path, repo_opt)?;
        inner.vault = next_vault;

        inner.staged_customers.insert(customer_id, license);
        inner.last_created_studio_id = None;

        Ok(inner.build_app_state_dto())
    }

    pub fn delete_customer_license(&self, customer_id: String) -> Result<AppStateDto, String> {
        let mut inner = self.lock_inner()?;
        let trimmed = customer_id.trim();
        if inner.staged_customers.remove(trimmed).is_none() {
            return Err(format!("Customer license '{}' not found.", trimmed));
        }
        inner.last_created_studio_id = None;
        Ok(inner.build_app_state_dto())
    }

    pub fn discard_staged_changes(&self) -> Result<AppStateDto, String> {
        let mut inner = self.lock_inner()?;
        inner.reload_from_disk();
        Ok(inner.build_app_state_dto())
    }

    pub fn preview_publish(&self) -> Result<PublishPreviewDto, String> {
        let inner = self.lock_inner()?;
        inner.build_publish_preview(now_unix_secs())
    }

    pub fn dry_run_verify(&self) -> Result<DryRunResultDto, String> {
        let inner = self.lock_inner()?;
        inner.run_dry_run_verify(now_unix_secs())
    }

    pub fn sign_and_publish(
        &self,
        commit_message: String,
        push: bool,
    ) -> Result<PublishResultDto, String> {
        let mut inner = self.lock_inner()?;
        inner.execute_sign_and_publish(&commit_message, push, now_unix_secs())
    }
}

impl ManagerInner {
    fn reload_from_disk(&mut self) {
        self.disk = load_disk_repo_state(Path::new(&self.config.repo_path));
        self.load_warnings = self.disk.warnings.clone();
        self.staged_studio = self
            .disk
            .studio
            .clone()
            .unwrap_or_else(empty_studio_registry);
        self.staged_customers = self
            .disk
            .customers
            .iter()
            .map(|(k, v)| (k.clone(), v.license.clone()))
            .collect();
        self.last_created_studio_id = None;
    }

    fn studio_change_info(&self) -> (String, Option<u64>, Option<u64>) {
        match &self.disk.studio {
            None => {
                if self.staged_studio.entries.is_empty() {
                    ("unchanged".to_string(), None, None)
                } else {
                    let next_rev = self.staged_studio.revision.max(0) + 1;
                    ("created".to_string(), None, Some(next_rev))
                }
            }
            Some(disk_studio) => {
                let semantic_changed = !studio_semantically_eq(disk_studio, &self.staged_studio);
                let missing_sig = !self.disk.studio_has_sig;
                if semantic_changed || missing_sig {
                    let next_rev = disk_studio.revision.max(self.staged_studio.revision) + 1;
                    (
                        "modified".to_string(),
                        Some(disk_studio.revision),
                        Some(next_rev),
                    )
                } else {
                    (
                        "unchanged".to_string(),
                        Some(disk_studio.revision),
                        Some(disk_studio.revision),
                    )
                }
            }
        }
    }

    fn customer_change_info(&self, customer_id: &str) -> (String, Option<u64>, Option<u64>) {
        let disk = self.disk.customers.get(customer_id);
        let staged = self.staged_customers.get(customer_id);
        match (disk, staged) {
            (None, Some(s)) => {
                let next_rev = s.revision.max(0) + 1;
                ("created".to_string(), None, Some(next_rev))
            }
            (Some(d), None) => ("deleted".to_string(), Some(d.license.revision), None),
            (Some(d), Some(s)) => {
                let semantic_changed = !customer_semantically_eq(&d.license, s);
                let missing_sig = !d.has_sig;
                if semantic_changed || missing_sig {
                    let next_rev = d.license.revision.max(s.revision) + 1;
                    (
                        "modified".to_string(),
                        Some(d.license.revision),
                        Some(next_rev),
                    )
                } else {
                    (
                        "unchanged".to_string(),
                        Some(d.license.revision),
                        Some(d.license.revision),
                    )
                }
            }
            (None, None) => ("unchanged".to_string(), None, None),
        }
    }

    fn count_staged_changes(&self) -> usize {
        let mut count = 0;
        let (studio_kind, _, _) = self.studio_change_info();
        if studio_kind != "unchanged" {
            count += 1;
        }
        let all_ids: BTreeSet<String> = self
            .disk
            .customers
            .keys()
            .chain(self.staged_customers.keys())
            .cloned()
            .collect();
        for id in all_ids {
            let (kind, _, _) = self.customer_change_info(&id);
            if kind != "unchanged" {
                count += 1;
            }
        }
        count
    }

    fn has_staged_changes(&self) -> bool {
        self.count_staged_changes() > 0
    }

    fn build_app_state_dto(&self) -> AppStateDto {
        let key_status = inspect_signing_key(Path::new(&self.config.signing_key_path));
        let repo_status = inspect_repo(Path::new(&self.config.repo_path));

        let studio_entries = self
            .staged_studio
            .entries
            .iter()
            .map(|entry| {
                let vault_rec = self.vault.studio.get(&entry.id);
                let plaintext_key = vault_rec
                    .map(|r| r.plaintext_key.clone())
                    .filter(|k| !k.is_empty());
                let plaintext_hwid = vault_rec
                    .map(|r| r.plaintext_hwid.clone())
                    .filter(|h| !h.is_empty());
                let masked_hwid = plaintext_hwid.as_deref().map(mask_hwid_display);
                StudioLicenseViewDto {
                    id: entry.id.clone(),
                    label: entry.label.clone(),
                    status: entry.status.clone(),
                    tier: entry.tier.clone(),
                    salt: entry.salt.clone(),
                    key_hash: entry.key_hash.clone(),
                    hwid_hash: entry.hwid_hash.clone(),
                    expires_at: entry.expires_at,
                    features: entry.features.clone(),
                    plaintext_key,
                    plaintext_hwid,
                    masked_hwid,
                    notes: vault_rec.map(|r| r.notes.clone()).unwrap_or_default(),
                    created_at: vault_rec.map(|r| r.created_at),
                }
            })
            .collect();

        let customers = self
            .staged_customers
            .values()
            .map(|cust| {
                let vault_rec = self.vault.customers.get(&cust.customer_id);
                let plaintext_server_hwids = vault_rec
                    .map(|r| r.server_hwids.clone())
                    .unwrap_or_default();
                let known_hashes: BTreeSet<String> = plaintext_server_hwids
                    .iter()
                    .map(|h| salted_hash(&cust.salt, h))
                    .collect();
                let extra_hwid_hashes = cust
                    .server_hwid_hashes
                    .iter()
                    .filter(|h| !known_hashes.contains(*h))
                    .cloned()
                    .collect();
                CustomerLicenseViewDto {
                    customer_id: cust.customer_id.clone(),
                    display_name: cust.display_name.clone(),
                    status: cust.status.clone(),
                    revision: cust.revision,
                    generated_at: cust.generated_at,
                    expires_at: cust.expires_at,
                    offline_grace_hours: cust.offline_grace_hours,
                    salt: cust.salt.clone(),
                    server_hwid_hashes: cust.server_hwid_hashes.clone(),
                    plaintext_server_hwids,
                    extra_hwid_hashes,
                    launcher_enabled: cust.products.launcher.enabled,
                    launcher_message: cust.products.launcher.message.clone(),
                    auth_enabled: cust.products.auth_server.enabled,
                    auth_max_users: cust.products.auth_server.max_users,
                    guard_enabled: cust.products.guard_server.enabled,
                    guard_allowed_mods: cust.products.guard_server.allowed_mods.clone(),
                    website_enabled: cust.products.website.enabled,
                    notes: vault_rec.map(|r| r.notes.clone()).unwrap_or_default(),
                }
            })
            .collect();

        let staged_change_count = self.count_staged_changes();

        AppStateDto {
            config: AppConfigDto {
                repo_path: self.config.repo_path.clone(),
                signing_key_path: self.config.signing_key_path.clone(),
                vault_path: self.vault_path.to_string_lossy().into_owned(),
                config_path: self.config_path.to_string_lossy().into_owned(),
            },
            key_status,
            repo_status,
            studio_revision: self.staged_studio.revision,
            studio_generated_at: self.staged_studio.generated_at,
            studio_offline_grace_hours: self.staged_studio.offline_grace_hours,
            studio_entries,
            customers,
            has_staged_changes: staged_change_count > 0,
            staged_change_count,
            last_created_studio_id: self.last_created_studio_id.clone(),
            max_auth_server_users: MAX_AUTH_SERVER_USERS,
            load_warnings: self.load_warnings.clone(),
        }
    }

    fn scan_leaks_for_json(&self, json_text: &str) -> Vec<String> {
        let mut findings = check_plaintext_leaks(json_text);
        let upper_json = json_text.to_ascii_uppercase();
        for (label, secret) in self.vault.sensitive_plaintexts() {
            let needle = secret.to_ascii_uppercase();
            if !needle.is_empty() && upper_json.contains(&needle) {
                findings.push(format!("Plaintext {label} found in published JSON"));
            }
        }
        findings
    }

    fn build_publish_preview(&self, now_secs: u64) -> Result<PublishPreviewDto, String> {
        let mut files = Vec::new();
        let mut warnings = Vec::new();
        let mut leak_check_passed = true;

        let repo_status = inspect_repo(Path::new(&self.config.repo_path));
        if !repo_status.exists {
            warnings.push("Configured license repository directory does not exist yet.".to_string());
        } else if !repo_status.is_git_repo {
            warnings.push(
                "Configured directory is not a Git repository (.git missing); publish will require git init/clone."
                    .to_string(),
            );
        }
        if repo_status.exists && !repo_status.gitattributes_valid {
            warnings.push(
                ".gitattributes is missing '*.json -text' or '*.sig -text'; publish will repair it automatically."
                    .to_string(),
            );
        }

        let key_status = inspect_signing_key(Path::new(&self.config.signing_key_path));
        if !key_status.exists {
            warnings.push("Master signing key does not exist yet; generate or configure it before publishing.".to_string());
        } else if let Some(err) = key_status.error {
            warnings.push(err);
        }

        // Studio registry diff
        let (studio_kind, studio_disk_rev, studio_next_rev) = self.studio_change_info();
        if studio_kind != "unchanged" || self.disk.studio.is_some() {
            let mut preview_studio = self.staged_studio.clone();
            if let Some(next_rev) = studio_next_rev {
                preview_studio.revision = next_rev;
            }
            if studio_kind != "unchanged" {
                preview_studio.generated_at = now_secs;
            }
            let staged_bytes = to_canonical_lf_json(&preview_studio)
                .map_err(|e| format!("Failed to serialize Studio registry: {e}"))?;
            let staged_json = String::from_utf8_lossy(&staged_bytes).into_owned();
            let leak_findings = self.scan_leaks_for_json(&staged_json);
            if !leak_findings.is_empty() {
                leak_check_passed = false;
            }
            files.push(StagedFileDiffDto {
                rel_path: "v1/studio/licenses.json".to_string(),
                change_kind: studio_kind,
                disk_revision: studio_disk_rev,
                next_revision: studio_next_rev,
                before_json: self.disk.studio_raw.clone(),
                staged_json,
                leak_findings,
            });
        }

        // Customer license diffs
        let all_ids: BTreeSet<String> = self
            .disk
            .customers
            .keys()
            .chain(self.staged_customers.keys())
            .cloned()
            .collect();

        for id in all_ids {
            let (kind, disk_rev, next_rev) = self.customer_change_info(&id);
            let rel_path = format!("v1/customers/{id}.json");
            let before_json = self
                .disk
                .customers
                .get(&id)
                .map(|d| d.raw_json.clone())
                .unwrap_or_default();

            let (staged_json, leak_findings) = if let Some(staged) = self.staged_customers.get(&id)
            {
                let mut preview_cust = staged.clone();
                if let Some(nr) = next_rev {
                    preview_cust.revision = nr;
                }
                if kind != "unchanged" {
                    preview_cust.generated_at = now_secs;
                }
                if preview_cust.products.auth_server.max_users > MAX_AUTH_SERVER_USERS {
                    warnings.push(format!(
                        "{rel_path}: auth_server.max_users ({}) exceeds {}.",
                        preview_cust.products.auth_server.max_users, MAX_AUTH_SERVER_USERS
                    ));
                }
                let bytes = to_canonical_lf_json(&preview_cust)
                    .map_err(|e| format!("Failed to serialize {rel_path}: {e}"))?;
                let text = String::from_utf8_lossy(&bytes).into_owned();
                let findings = self.scan_leaks_for_json(&text);
                if !findings.is_empty() {
                    leak_check_passed = false;
                }
                (text, findings)
            } else {
                (String::new(), Vec::new())
            };

            files.push(StagedFileDiffDto {
                rel_path,
                change_kind: kind,
                disk_revision: disk_rev,
                next_revision: next_rev,
                before_json,
                staged_json,
                leak_findings,
            });
        }

        let has_changes = files.iter().any(|f| f.change_kind != "unchanged");

        Ok(PublishPreviewDto {
            files,
            warnings,
            leak_check_passed,
            has_changes,
        })
    }

    fn run_dry_run_verify(&self, now_secs: u64) -> Result<DryRunResultDto, String> {
        let mut errors = Vec::new();
        let mut warnings = Vec::new();
        let mut file_results = Vec::new();
        let mut leak_check_passed = true;

        // 1. Check signing key
        let key_path = Path::new(&self.config.signing_key_path);
        let (seed_hex_opt, pubkey_hex_opt, key_ok) = match read_seed_hex_from_file(key_path) {
            Ok(seed) => match public_key_from_seed_hex(&seed) {
                Ok(pk) => (Some(seed), Some(pk), true),
                Err(e) => {
                    errors.push(format!("Invalid signing key: {e}"));
                    (None, None, false)
                }
            },
            Err(e) => {
                errors.push(e);
                (None, None, false)
            }
        };

        // 2. Check repo .gitattributes
        let repo_status = inspect_repo(Path::new(&self.config.repo_path));
        let gitattributes_ok = repo_status.exists && repo_status.gitattributes_valid;
        if !repo_status.exists {
            warnings.push("Configured repository path does not exist yet.".to_string());
        } else if !repo_status.gitattributes_valid {
            warnings.push(
                "Repository .gitattributes is missing '*.json -text' and/or '*.sig -text'."
                    .to_string(),
            );
        }

        // 3. Validate and in-memory sign/verify Studio registry (if present on disk or has entries)
        let (studio_kind, _, studio_next_rev) = self.studio_change_info();
        if self.disk.studio.is_some() || !self.staged_studio.entries.is_empty() {
            let mut studio_copy = self.staged_studio.clone();
            if let Some(nr) = studio_next_rev {
                studio_copy.revision = nr;
            }
            if studio_kind != "unchanged" {
                studio_copy.generated_at = now_secs;
            }

            let mut file_errs = Vec::new();
            if studio_copy.schema != SCHEMA_VERSION {
                file_errs.push(format!(
                    "Invalid schema version {} (expected {}).",
                    studio_copy.schema, SCHEMA_VERSION
                ));
            }
            for entry in &studio_copy.entries {
                if !is_sha256_hex(&entry.key_hash) {
                    file_errs.push(format!(
                        "Studio entry '{}' has invalid key_hash format.",
                        entry.id
                    ));
                }
                if !is_sha256_hex(&entry.hwid_hash) {
                    file_errs.push(format!(
                        "Studio entry '{}' has invalid hwid_hash format.",
                        entry.id
                    ));
                }
            }

            let mut sig_prefix = None;
            match to_canonical_lf_json(&studio_copy) {
                Ok(bytes) => {
                    if bytes.contains(&b'\r') {
                        file_errs.push("Canonical JSON contains CR (\\r) bytes.".to_string());
                    }
                    let text = String::from_utf8_lossy(&bytes);
                    let leaks = self.scan_leaks_for_json(&text);
                    if !leaks.is_empty() {
                        leak_check_passed = false;
                        file_errs.extend(leaks);
                    }
                    if let (Some(seed), Some(pk)) = (&seed_hex_opt, &pubkey_hex_opt) {
                        match sign_bytes(&bytes, seed) {
                            Ok(sig_hex) => {
                                if let Err(e) = verify_detached_signature(&bytes, &sig_hex, pk) {
                                    file_errs.push(format!("In-memory signature verify failed: {e}"));
                                } else {
                                    sig_prefix = Some(sig_hex.chars().take(16).collect());
                                }
                            }
                            Err(e) => file_errs.push(format!("In-memory signing failed: {e}")),
                        }
                    }
                }
                Err(e) => file_errs.push(format!("Serialization failed: {e}")),
            }

            let ok = file_errs.is_empty() && key_ok;
            file_results.push(DryRunFileResultDto {
                rel_path: "v1/studio/licenses.json".to_string(),
                ok,
                revision: studio_copy.revision,
                signature_hex_prefix: sig_prefix,
                errors: file_errs,
            });
        }

        // 4. Validate and in-memory sign/verify each staged Customer license
        for (id, cust) in &self.staged_customers {
            let (kind, _, next_rev) = self.customer_change_info(id);
            let mut cust_copy = cust.clone();
            if let Some(nr) = next_rev {
                cust_copy.revision = nr;
            }
            if kind != "unchanged" {
                cust_copy.generated_at = now_secs;
            }

            let rel_path = format!("v1/customers/{id}.json");
            let mut file_errs = Vec::new();
            if let Err(e) = validate_customer_id(&cust_copy.customer_id) {
                file_errs.push(e);
            }
            if cust_copy.schema != SCHEMA_VERSION {
                file_errs.push(format!(
                    "Invalid schema version {} (expected {}).",
                    cust_copy.schema, SCHEMA_VERSION
                ));
            }
            if cust_copy.products.auth_server.max_users > MAX_AUTH_SERVER_USERS {
                file_errs.push(format!(
                    "auth_server.max_users ({}) exceeds hard limit {}.",
                    cust_copy.products.auth_server.max_users, MAX_AUTH_SERVER_USERS
                ));
            }
            for h in &cust_copy.server_hwid_hashes {
                if !is_sha256_hex(h) {
                    file_errs.push(format!(
                        "Non-SHA256 entry in server_hwid_hashes: '{}'.",
                        h
                    ));
                }
            }

            let mut sig_prefix = None;
            match to_canonical_lf_json(&cust_copy) {
                Ok(bytes) => {
                    if bytes.contains(&b'\r') {
                        file_errs.push("Canonical JSON contains CR (\\r) bytes.".to_string());
                    }
                    let text = String::from_utf8_lossy(&bytes);
                    let leaks = self.scan_leaks_for_json(&text);
                    if !leaks.is_empty() {
                        leak_check_passed = false;
                        file_errs.extend(leaks);
                    }
                    if let (Some(seed), Some(pk)) = (&seed_hex_opt, &pubkey_hex_opt) {
                        match sign_bytes(&bytes, seed) {
                            Ok(sig_hex) => {
                                if let Err(e) = verify_detached_signature(&bytes, &sig_hex, pk) {
                                    file_errs.push(format!("In-memory signature verify failed: {e}"));
                                } else {
                                    sig_prefix = Some(sig_hex.chars().take(16).collect());
                                }
                            }
                            Err(e) => file_errs.push(format!("In-memory signing failed: {e}")),
                        }
                    }
                }
                Err(e) => file_errs.push(format!("Serialization failed: {e}")),
            }

            let ok = file_errs.is_empty() && key_ok;
            file_results.push(DryRunFileResultDto {
                rel_path,
                ok,
                revision: cust_copy.revision,
                signature_hex_prefix: sig_prefix,
                errors: file_errs,
            });
        }

        let all_files_ok = file_results.iter().all(|f| f.ok);
        let passed = key_ok && leak_check_passed && errors.is_empty() && all_files_ok;

        Ok(DryRunResultDto {
            passed,
            key_ok,
            gitattributes_ok,
            leak_check_passed,
            public_key_hex: pubkey_hex_opt,
            files: file_results,
            errors,
            warnings,
        })
    }

    fn execute_sign_and_publish(
        &mut self,
        commit_message: &str,
        push: bool,
        now_secs: u64,
    ) -> Result<PublishResultDto, String> {
        let repo_path = PathBuf::from(&self.config.repo_path);
        if self.config.repo_path.trim().is_empty() || !repo_path.exists() {
            return Err(format!(
                "Configured license repository path '{}' does not exist.",
                self.config.repo_path
            ));
        }
        if !repo_path.join(".git").exists() {
            return Err(format!(
                "Configured path '{}' is not a Git repository (.git missing).",
                repo_path.display()
            ));
        }

        // Run full dry-run verification before touching disk!
        let dry_run = self.run_dry_run_verify(now_secs)?;
        if !dry_run.passed {
            let mut reasons = dry_run.errors;
            for f in dry_run.files {
                for err in f.errors {
                    reasons.push(format!("{}: {err}", f.rel_path));
                }
            }
            return Err(format!(
                "Pre-publish verification failed: {}",
                reasons.join("; ")
            ));
        }

        let seed_hex = read_seed_hex_from_file(Path::new(&self.config.signing_key_path))?;
        let pubkey_hex = public_key_from_seed_hex(&seed_hex)
            .map_err(|e| format!("Failed to derive public key: {e}"))?;

        let mut logs = Vec::new();
        let mut written_files = Vec::new();
        let mut deleted_files = Vec::new();

        // Ensure .gitattributes has *.json -text and *.sig -text before writing/committing.
        if ensure_repo_gitattributes(&repo_path)? {
            logs.push("Updated .gitattributes with *.json -text and *.sig -text (LF).".to_string());
        }

        // Ensure v1 directories exist.
        fs::create_dir_all(repo_path.join("v1").join("studio"))
            .map_err(|e| format!("Failed to create v1/studio directory: {e}"))?;
        fs::create_dir_all(repo_path.join("v1").join("customers"))
            .map_err(|e| format!("Failed to create v1/customers directory: {e}"))?;

        // 1. Write & sign Studio registry if changed or missing signature.
        let (studio_kind, _, studio_next_rev) = self.studio_change_info();
        if studio_kind != "unchanged" {
            let mut next_studio = self.staged_studio.clone();
            let next_rev = studio_next_rev.unwrap_or(1);
            next_studio.schema = SCHEMA_VERSION;
            next_studio.revision = next_rev;
            next_studio.generated_at = now_secs;

            let json_bytes = to_canonical_lf_json(&next_studio)
                .map_err(|e| format!("Failed to serialize v1/studio/licenses.json: {e}"))?;
            let sig_hex = sign_bytes(&json_bytes, &seed_hex)
                .map_err(|e| format!("Failed to sign v1/studio/licenses.json: {e}"))?;

            let json_path = repo_path.join("v1").join("studio").join("licenses.json");
            let sig_path = repo_path.join("v1").join("studio").join("licenses.json.sig");

            write_atomic_lf(&json_path, &json_bytes)?;
            write_atomic_lf(&sig_path, format!("{sig_hex}\n").as_bytes())?;

            // Re-read from disk and verify byte-exact signature!
            verify_written_pair(&json_path, &sig_path, &pubkey_hex)?;

            written_files.push("v1/studio/licenses.json".to_string());
            written_files.push("v1/studio/licenses.json.sig".to_string());
            logs.push(format!(
                "Signed & verified v1/studio/licenses.json (rev {next_rev})."
            ));
        }

        // 2. Write & sign created/modified customers.
        let customer_ids: Vec<String> = self.staged_customers.keys().cloned().collect();
        for id in customer_ids {
            let (kind, _, next_rev_opt) = self.customer_change_info(&id);
            if kind == "unchanged" {
                continue;
            }
            let Some(staged) = self.staged_customers.get(&id) else {
                continue;
            };
            let mut next_cust = staged.clone();
            let next_rev = next_rev_opt.unwrap_or(1);
            next_cust.schema = SCHEMA_VERSION;
            next_cust.revision = next_rev;
            next_cust.generated_at = now_secs;

            let json_bytes = to_canonical_lf_json(&next_cust)
                .map_err(|e| format!("Failed to serialize v1/customers/{id}.json: {e}"))?;
            let sig_hex = sign_bytes(&json_bytes, &seed_hex)
                .map_err(|e| format!("Failed to sign v1/customers/{id}.json: {e}"))?;

            let json_path = repo_path
                .join("v1")
                .join("customers")
                .join(format!("{id}.json"));
            let sig_path = repo_path
                .join("v1")
                .join("customers")
                .join(format!("{id}.json.sig"));

            write_atomic_lf(&json_path, &json_bytes)?;
            write_atomic_lf(&sig_path, format!("{sig_hex}\n").as_bytes())?;

            verify_written_pair(&json_path, &sig_path, &pubkey_hex)?;

            written_files.push(format!("v1/customers/{id}.json"));
            written_files.push(format!("v1/customers/{id}.json.sig"));
            logs.push(format!(
                "Signed & verified v1/customers/{id}.json (rev {next_rev})."
            ));
        }

        // 3. Delete removed customers.
        let disk_customer_ids: Vec<String> = self.disk.customers.keys().cloned().collect();
        for id in disk_customer_ids {
            if self.staged_customers.contains_key(&id) {
                continue;
            }
            let json_path = repo_path
                .join("v1")
                .join("customers")
                .join(format!("{id}.json"));
            let sig_path = repo_path
                .join("v1")
                .join("customers")
                .join(format!("{id}.json.sig"));
            if json_path.exists() {
                fs::remove_file(&json_path).map_err(|e| {
                    format!("Failed to delete {}: {e}", json_path.display())
                })?;
                deleted_files.push(format!("v1/customers/{id}.json"));
            }
            if sig_path.exists() {
                fs::remove_file(&sig_path).map_err(|e| {
                    format!("Failed to delete {}: {e}", sig_path.display())
                })?;
                deleted_files.push(format!("v1/customers/{id}.json.sig"));
            }
            logs.push(format!("Removed v1/customers/{id}.json and .sig."));
        }

        // 4. Git add, commit (with Nyx0xX identity, no co-author), and optional push.
        let git_outcome = git_stage_commit_and_optional_push(&repo_path, commit_message, push)?;
        logs.extend(git_outcome.logs);

        // 5. Reload disk state so staged state matches committed disk state cleanly.
        self.reload_from_disk();
        let state = self.build_app_state_dto();

        Ok(PublishResultDto {
            success: true,
            committed: git_outcome.committed,
            pushed: git_outcome.pushed,
            commit_hash: git_outcome.commit_hash,
            written_files,
            deleted_files,
            logs,
            state,
        })
    }
}

fn verify_written_pair(json_path: &Path, sig_path: &Path, pubkey_hex: &str) -> Result<(), String> {
    let raw_json = fs::read(json_path)
        .map_err(|e| format!("Failed to re-read {} for verification: {e}", json_path.display()))?;
    if raw_json.contains(&b'\r') {
        return Err(format!(
            "Written file {} contains CR bytes; LF-only invariant violated.",
            json_path.display()
        ));
    }
    let raw_sig = fs::read_to_string(sig_path)
        .map_err(|e| format!("Failed to re-read {} for verification: {e}", sig_path.display()))?;
    if raw_sig.contains('\r') {
        return Err(format!(
            "Written signature {} contains CR bytes; LF-only invariant violated.",
            sig_path.display()
        ));
    }
    verify_detached_signature(&raw_json, raw_sig.trim(), pubkey_hex).map_err(|e| {
        format!(
            "Post-write Ed25519 verification failed for {}: {e}",
            json_path.display()
        )
    })
}

fn validate_customer_id(customer_id: &str) -> Result<(), String> {
    if customer_id.is_empty() || customer_id.len() > 64 {
        return Err(
            "customer_id must be between 1 and 64 characters matching [a-z0-9_-]+.".to_string(),
        );
    }
    if !customer_id
        .bytes()
        .all(|b| b.is_ascii_lowercase() || b.is_ascii_digit() || b == b'_' || b == b'-')
    {
        return Err(format!(
            "Invalid customer_id '{}': only lowercase ASCII letters, digits, '_' and '-' are allowed.",
            customer_id
        ));
    }
    Ok(())
}

fn is_sha256_hex(s: &str) -> bool {
    s.len() == 64 && s.bytes().all(|b| b.is_ascii_hexdigit())
}

fn clean_string_list(items: &[String]) -> Vec<String> {
    let mut out = Vec::new();
    let mut seen = BTreeSet::new();
    for raw in items {
        let trimmed = raw.trim();
        if !trimmed.is_empty() && seen.insert(trimmed.to_string()) {
            out.push(trimmed.to_string());
        }
    }
    out
}

fn clean_and_normalize_hwids(items: &[String]) -> Vec<String> {
    let mut out = Vec::new();
    let mut seen = BTreeSet::new();
    for raw in items {
        let norm = normalize_value(raw);
        if !norm.is_empty() && seen.insert(norm.clone()) {
            out.push(norm);
        }
    }
    out
}

fn generate_unique_studio_id(existing: &[StudioEntry]) -> Result<String, String> {
    for _ in 0..16 {
        let suffix = generate_random_salt_hex(6)
            .map_err(|e| format!("Failed to generate Studio entry ID: {e}"))?;
        let candidate = format!("std_{suffix}");
        if !existing.iter().any(|e| e.id == candidate) {
            return Ok(candidate);
        }
    }
    Err("Failed to generate a unique Studio entry ID after 16 attempts.".to_string())
}

fn repo_path_opt(path: &str) -> Option<&Path> {
    let trimmed = path.trim();
    if trimmed.is_empty() {
        None
    } else {
        Some(Path::new(trimmed))
    }
}

fn same_path_str(a: &str, b: &str) -> bool {
    let na = a.trim().replace('/', "\\").trim_end_matches('\\').to_string();
    let nb = b.trim().replace('/', "\\").trim_end_matches('\\').to_string();
    if cfg!(windows) {
        na.eq_ignore_ascii_case(&nb)
    } else {
        na == nb
    }
}

fn studio_semantically_eq(a: &StudioRegistryV1, b: &StudioRegistryV1) -> bool {
    if a.schema != b.schema
        || a.product != b.product
        || a.offline_grace_hours != b.offline_grace_hours
        || a.entries.len() != b.entries.len()
    {
        return false;
    }
    a.entries.iter().zip(b.entries.iter()).all(|(ea, eb)| {
        ea.id == eb.id
            && ea.label == eb.label
            && ea.status == eb.status
            && ea.tier == eb.tier
            && ea.salt == eb.salt
            && ea.key_hash == eb.key_hash
            && ea.hwid_hash == eb.hwid_hash
            && ea.expires_at == eb.expires_at
            && ea.features == eb.features
    })
}

fn customer_semantically_eq(a: &CustomerLicenseV1, b: &CustomerLicenseV1) -> bool {
    a.schema == b.schema
        && a.customer_id == b.customer_id
        && a.display_name == b.display_name
        && a.status == b.status
        && a.expires_at == b.expires_at
        && a.offline_grace_hours == b.offline_grace_hours
        && a.salt == b.salt
        && a.server_hwid_hashes == b.server_hwid_hashes
        && a.products.launcher.enabled == b.products.launcher.enabled
        && a.products.launcher.message == b.products.launcher.message
        && a.products.auth_server.enabled == b.products.auth_server.enabled
        && a.products.auth_server.max_users == b.products.auth_server.max_users
        && a.products.guard_server.enabled == b.products.guard_server.enabled
        && a.products.guard_server.allowed_mods == b.products.guard_server.allowed_mods
        && a.products.website.enabled == b.products.website.enabled
}

// ============================================================================
// Tauri v2 IPC Commands (strictly snake_case across Rust & TypeScript)
// ============================================================================

type Svc<'a> = tauri::State<'a, Arc<LicenseManagerService>>;

async fn off_main<T, F>(svc: &Svc<'_>, f: F) -> Result<T, String>
where
    T: Send + 'static,
    F: FnOnce(&LicenseManagerService) -> Result<T, String> + Send + 'static,
{
    let svc = Arc::clone(svc.inner());
    tauri::async_runtime::spawn_blocking(move || f(&svc))
        .await
        .map_err(|e| format!("Background task failed: {e}"))?
}

#[tauri::command(rename_all = "snake_case")]
pub async fn get_app_state(svc: Svc<'_>) -> Result<AppStateDto, String> {
    off_main(&svc, |s| s.get_app_state()).await
}

#[tauri::command(rename_all = "snake_case")]
pub async fn save_config(
    svc: Svc<'_>,
    repo_path: String,
    signing_key_path: String,
) -> Result<AppStateDto, String> {
    off_main(&svc, move |s| s.save_config(repo_path, signing_key_path)).await
}

#[tauri::command(rename_all = "snake_case")]
pub async fn generate_master_key(svc: Svc<'_>) -> Result<KeyStatusDto, String> {
    off_main(&svc, |s| s.generate_master_key()).await
}

#[tauri::command(rename_all = "snake_case")]
pub async fn init_license_repo(svc: Svc<'_>, target_dir: String) -> Result<RepoStatusDto, String> {
    off_main(&svc, move |s| s.init_license_repo(target_dir)).await
}

#[tauri::command(rename_all = "snake_case")]
pub async fn create_studio_license(
    svc: Svc<'_>,
    input: CreateStudioLicenseInput,
) -> Result<AppStateDto, String> {
    off_main(&svc, move |s| s.create_studio_license(input)).await
}

#[tauri::command(rename_all = "snake_case")]
pub async fn update_studio_license(
    svc: Svc<'_>,
    input: UpdateStudioLicenseInput,
) -> Result<AppStateDto, String> {
    off_main(&svc, move |s| s.update_studio_license(input)).await
}

#[tauri::command(rename_all = "snake_case")]
pub async fn upsert_customer_license(
    svc: Svc<'_>,
    input: UpsertCustomerInput,
) -> Result<AppStateDto, String> {
    off_main(&svc, move |s| s.upsert_customer_license(input)).await
}

#[tauri::command(rename_all = "snake_case")]
pub async fn delete_customer_license(
    svc: Svc<'_>,
    customer_id: String,
) -> Result<AppStateDto, String> {
    off_main(&svc, move |s| s.delete_customer_license(customer_id)).await
}

#[tauri::command(rename_all = "snake_case")]
pub async fn preview_publish(svc: Svc<'_>) -> Result<PublishPreviewDto, String> {
    off_main(&svc, |s| s.preview_publish()).await
}

#[tauri::command(rename_all = "snake_case")]
pub async fn dry_run_verify(svc: Svc<'_>) -> Result<DryRunResultDto, String> {
    off_main(&svc, |s| s.dry_run_verify()).await
}

#[tauri::command(rename_all = "snake_case")]
pub async fn sign_and_publish(
    svc: Svc<'_>,
    commit_message: String,
    push: bool,
) -> Result<PublishResultDto, String> {
    off_main(&svc, move |s| s.sign_and_publish(commit_message, push)).await
}

#[tauri::command(rename_all = "snake_case")]
pub async fn discard_staged_changes(svc: Svc<'_>) -> Result<AppStateDto, String> {
    off_main(&svc, |s| s.discard_staged_changes()).await
}

#[tauri::command(rename_all = "snake_case")]
pub async fn setup_git_repository(
    svc: Svc<'_>,
    repo_path: String,
    branch: String,
    remote_url: String,
) -> Result<AppStateDto, String> {
    off_main(&svc, move |s| {
        s.setup_git_repository(repo_path, branch, remote_url)
    })
    .await
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::process::Command;
    use tempfile::TempDir;

    fn setup_service() -> (TempDir, PathBuf, PathBuf, LicenseManagerService) {
        let tmp = TempDir::new().expect("tempdir");
        let appdata = tmp.path().join("appdata");
        let keys_dir = tmp.path().join("keys");
        let repo_dir = tmp.path().join("synaptix-licenses");

        let config_path = appdata.join("config.json");
        let vault_path = appdata.join("vault.json");
        let key_path = keys_dir.join("license-master.key");

        let svc = LicenseManagerService::with_paths(config_path, vault_path);
        svc.save_config(
            repo_dir.to_string_lossy().into_owned(),
            key_path.to_string_lossy().into_owned(),
        )
        .expect("save_config");

        (tmp, repo_dir, key_path, svc)
    }

    fn git_init_repo(repo_dir: &Path) {
        fs::create_dir_all(repo_dir).expect("mkdir repo");
        let status = Command::new("git")
            .current_dir(repo_dir)
            .args(["init"])
            .status()
            .expect("git init");
        assert!(status.success(), "git init must succeed");
    }

    #[test]
    fn master_key_refuses_overwrite_and_rejects_git_repo_path() {
        let (_tmp, repo_dir, _key_path, svc) = setup_service();
        git_init_repo(&repo_dir);

        // Reject saving a key path inside the git repo.
        let inside_repo = repo_dir.join("license-master.key");
        let err = svc
            .save_config(
                repo_dir.to_string_lossy().into_owned(),
                inside_repo.to_string_lossy().into_owned(),
            )
            .expect_err("must reject signing key inside repo");
        assert!(err.contains("Security violation"));

        // Generate key once -> succeeds.
        let first = svc.generate_master_key().expect("generate key");
        assert!(first.exists);
        assert_eq!(first.public_key_hex.as_ref().map(|s| s.len()), Some(64));

        // Second generate -> refuses overwrite.
        let overwrite_err = svc
            .generate_master_key()
            .expect_err("must refuse overwrite");
        assert!(overwrite_err.contains("Refusing to overwrite"));
    }

    #[test]
    fn studio_and_customer_workflow_publishes_verified_lf_signed_commits_without_leaks() {
        let (_tmp, repo_dir, _key_path, svc) = setup_service();
        git_init_repo(&repo_dir);

        let key = svc.generate_master_key().expect("keygen");
        let pubkey_hex = key.public_key_hex.expect("pubkey");

        let repo_status = svc
            .init_license_repo(repo_dir.to_string_lossy().into_owned())
            .expect("init repo");
        assert!(repo_status.gitattributes_valid);
        assert!(repo_status.has_studio_file);

        // Create Studio license with raw buyer HWID.
        let raw_studio_hwid = "BOARD-SN-99887766";
        let state = svc
            .create_studio_license(CreateStudioLicenseInput {
                label: "Studio Pro Buyer".to_string(),
                tier: "pro".to_string(),
                hwid: raw_studio_hwid.to_string(),
                expires_at: 0,
                features: vec!["edf-editor".to_string(), "spr-viewer".to_string()],
                notes: "Paid via invoice #101".to_string(),
            })
            .expect("create studio license");

        let created_id = state
            .last_created_studio_id
            .clone()
            .expect("last_created_studio_id");
        let created = state
            .studio_entries
            .iter()
            .find(|e| e.id == created_id)
            .expect("created entry");
        let plaintext_key = created
            .plaintext_key
            .clone()
            .expect("vault stores plaintext key");
        assert!(plaintext_key.starts_with("SYN-"));
        assert_eq!(created.plaintext_hwid.as_deref(), Some(raw_studio_hwid));
        assert_eq!(
            created.key_hash,
            salted_hash(&created.salt, &plaintext_key)
        );
        assert_eq!(
            created.hwid_hash,
            salted_hash(&created.salt, raw_studio_hwid)
        );

        // Upsert Customer license rejects max_users > 2532.
        let max_err = svc
            .upsert_customer_license(UpsertCustomerInput {
                customer_id: "acme_rf".to_string(),
                display_name: "Acme RF".to_string(),
                status: LicenseStatus::Active,
                expires_at: 0,
                offline_grace_hours: 24,
                server_hwids: vec!["VPS-NODE-ALPHA-01".to_string()],
                extra_hwid_hashes: vec![],
                launcher_enabled: true,
                launcher_message: String::new(),
                auth_enabled: true,
                auth_max_users: 2533,
                guard_enabled: true,
                guard_allowed_mods: vec!["mod_a".to_string()],
                website_enabled: true,
                notes: "Main cluster".to_string(),
            })
            .expect_err("must reject max_users > 2532");
        assert!(max_err.contains("2532"));

        // Valid Customer upsert succeeds.
        let raw_server_hwid = "VPS-NODE-ALPHA-01";
        svc.upsert_customer_license(UpsertCustomerInput {
            customer_id: "acme_rf".to_string(),
            display_name: "Acme RF".to_string(),
            status: LicenseStatus::Active,
            expires_at: 0,
            offline_grace_hours: 24,
            server_hwids: vec![raw_server_hwid.to_string()],
            extra_hwid_hashes: vec![],
            launcher_enabled: true,
            launcher_message: "Welcome".to_string(),
            auth_enabled: true,
            auth_max_users: 2532,
            guard_enabled: true,
            guard_allowed_mods: vec!["mod_a".to_string()],
            website_enabled: true,
            notes: "Main cluster".to_string(),
        })
        .expect("upsert customer");

        // Preview & dry-run pass with zero plaintext leaks.
        let preview = svc.preview_publish().expect("preview");
        assert!(preview.has_changes);
        assert!(preview.leak_check_passed);
        for f in &preview.files {
            assert!(!f.staged_json.contains(&plaintext_key));
            assert!(!f.staged_json.contains(raw_studio_hwid));
            assert!(!f.staged_json.contains(raw_server_hwid));
        }

        let dry = svc.dry_run_verify().expect("dry run");
        assert!(dry.passed, "dry run must pass: {:?}", dry.errors);
        assert!(dry.key_ok);
        assert!(dry.gitattributes_ok);
        assert!(dry.leak_check_passed);

        // Publish commit-only (push == false).
        let pub1 = svc
            .sign_and_publish("Publish initial studio and acme_rf licenses".to_string(), false)
            .expect("publish 1");
        assert!(pub1.success);
        assert!(pub1.committed);
        assert!(!pub1.pushed);
        assert!(pub1.commit_hash.is_some());
        assert!(!pub1.state.has_staged_changes);

        // Verify disk files are LF-only and signatures verify with pubkey.
        for rel in ["v1/studio/licenses.json", "v1/customers/acme_rf.json"] {
            let jp = repo_dir.join(rel);
            let sp = repo_dir.join(format!("{rel}.sig"));
            let jb = fs::read(&jp).expect("read json");
            let sb = fs::read_to_string(&sp).expect("read sig");
            assert!(!jb.contains(&b'\r'), "{rel} must be LF-only");
            assert!(!sb.contains('\r'), "{rel}.sig must be LF-only");
            verify_detached_signature(&jb, sb.trim(), &pubkey_hex)
                .expect("written signature must verify");
        }

        // Verify Git commit author/committer identity and absence of co-author trailers.
        let log_out = Command::new("git")
            .current_dir(&repo_dir)
            .args(["log", "-1", "--format=%an|%ae|%cn|%ce|%B"])
            .output()
            .expect("git log");
        let log_str = String::from_utf8_lossy(&log_out.stdout);
        assert!(log_str.starts_with("Nyx0xX|nyx0xx.ops@gmail.com|Nyx0xX|nyx0xx.ops@gmail.com|"));
        assert!(!log_str.to_ascii_lowercase().contains("co-authored-by"));

        // Update Studio license -> revision bumps monotonically from 1 to 2.
        svc.update_studio_license(UpdateStudioLicenseInput {
            id: created_id,
            label: None,
            tier: None,
            status: Some(LicenseStatus::Suspended),
            expires_at: None,
            features: None,
            notes: Some("Temporarily suspended".to_string()),
            hwid: None,
        })
        .expect("suspend studio license");

        let pub2 = svc
            .sign_and_publish("Suspend studio license".to_string(), false)
            .expect("publish 2");
        assert_eq!(pub2.state.studio_revision, 2);

        // Delete customer license and verify discard vs publish deletion.
        let after_del = svc
            .delete_customer_license("acme_rf".to_string())
            .expect("delete customer");
        assert!(after_del.customers.is_empty());
        assert!(after_del.has_staged_changes);

        let discarded = svc.discard_staged_changes().expect("discard");
        assert_eq!(discarded.customers.len(), 1);
        assert!(!discarded.has_staged_changes);

        svc.delete_customer_license("acme_rf".to_string())
            .expect("delete customer again");
        let pub3 = svc
            .sign_and_publish("Remove acme_rf customer".to_string(), false)
            .expect("publish 3");
        assert!(pub3.committed);
        assert!(!repo_dir.join("v1/customers/acme_rf.json").exists());
        assert!(!repo_dir.join("v1/customers/acme_rf.json.sig").exists());
    }

    #[test]
    fn setup_git_repository_initializes_main_branch_and_rejects_credential_urls() {
        let (_tmp, repo_dir, _key_path, svc) = setup_service();

        // Reject embedded PATs and userinfo credentials before touching the repo.
        for bad_url in [
            "https://ghp_1234567890abcdef@github.com/Nyx0xX/synaptix-licenses.git",
            "https://github_pat_secret123@github.com/Nyx0xX/synaptix-licenses.git",
            "https://nyx0xx:secretpass@github.com/Nyx0xX/synaptix-licenses.git",
            "https://user@github.com/Nyx0xX/synaptix-licenses.git",
            "http://github.com/Nyx0xX/synaptix-licenses.git",
        ] {
            let err = svc
                .setup_git_repository(
                    repo_dir.to_string_lossy().into_owned(),
                    "main".to_string(),
                    bad_url.to_string(),
                )
                .expect_err("must reject credential/insecure remote URL");
            assert!(
                err.contains("Security violation") || err.contains("Unsupported Git remote URL"),
                "unexpected error for {bad_url}: {err}"
            );
        }

        // Clean HTTPS URL initializes repo on `main` and sets `origin`.
        let clean_https = "https://github.com/Nyx0xX/synaptix-licenses.git";
        let state = svc
            .setup_git_repository(
                repo_dir.to_string_lossy().into_owned(),
                "  ".to_string(), // defaults to "main"
                clean_https.to_string(),
            )
            .expect("setup_git_repository with clean HTTPS");
        assert!(state.repo_status.exists);
        assert!(state.repo_status.is_git_repo);
        assert_eq!(state.repo_status.git_remote_url.as_deref(), Some(clean_https));

        // Verify HEAD symbolic ref points to refs/heads/main even before first commit.
        let sym_ref = Command::new("git")
            .current_dir(&repo_dir)
            .args(["symbolic-ref", "--short", "HEAD"])
            .output()
            .expect("git symbolic-ref");
        assert!(sym_ref.status.success());
        assert_eq!(String::from_utf8_lossy(&sym_ref.stdout).trim(), "main");

        // Re-running with a clean SSH URL updates `origin` in place.
        let clean_ssh = "git@github.com:Nyx0xX/synaptix-licenses.git";
        let updated = svc
            .setup_git_repository(
                repo_dir.to_string_lossy().into_owned(),
                "main".to_string(),
                clean_ssh.to_string(),
            )
            .expect("setup_git_repository updates origin to clean SSH");
        assert_eq!(
            updated.repo_status.git_remote_url.as_deref(),
            Some(clean_ssh)
        );
    }

    #[test]
    fn upstream_retry_detection_and_first_push_ergonomics() {
        use crate::repo::{is_missing_upstream_error, resolve_push_branch};

        // 1. Unit assertions on upstream detection & branch fallback helpers.
        assert!(is_missing_upstream_error(
            "fatal: The current branch main has no upstream branch."
        ));
        assert!(is_missing_upstream_error(
            "To push the current branch and set the remote as upstream, use\n    git push --set-upstream origin main"
        ));
        assert!(is_missing_upstream_error(
            "fatal: no upstream configured for branch 'main'"
        ));
        assert!(!is_missing_upstream_error(
            "fatal: Authentication failed for 'https://github.com/Nyx0xX/synaptix-licenses.git'"
        ));

        assert_eq!(resolve_push_branch(Some("main")), "main");
        assert_eq!(resolve_push_branch(Some("release/v1")), "release/v1");
        assert_eq!(resolve_push_branch(Some("HEAD")), "main");
        assert_eq!(resolve_push_branch(Some("   ")), "main");
        assert_eq!(resolve_push_branch(None), "main");

        // 2. End-to-end first-push retry against a local bare remote with no upstream configured.
        let (tmp, repo_dir, _key_path, svc) = setup_service();
        let bare_dir = tmp.path().join("origin-bare.git");
        fs::create_dir_all(&bare_dir).expect("mkdir bare");
        let bare_init = Command::new("git")
            .current_dir(&bare_dir)
            .args(["init", "--bare"])
            .status()
            .expect("git init --bare");
        assert!(bare_init.success());

        // Initialize repo on `main` and wire local bare origin directly for offline test.
        svc.setup_git_repository(
            repo_dir.to_string_lossy().into_owned(),
            "main".to_string(),
            String::new(),
        )
        .expect("setup local repo");
        let add_remote = Command::new("git")
            .current_dir(&repo_dir)
            .args([
                "remote",
                "add",
                "origin",
                bare_dir.to_string_lossy().as_ref(),
            ])
            .status()
            .expect("git remote add");
        assert!(add_remote.success());

        svc.generate_master_key().expect("keygen");
        svc.init_license_repo(repo_dir.to_string_lossy().into_owned())
            .expect("init license repo");

        let pub_res = svc
            .sign_and_publish("Initial signed publish with auto-upstream".to_string(), true)
            .expect("first push should auto-retry with -u origin main");
        assert!(pub_res.committed);
        assert!(pub_res.pushed);
        assert!(
            pub_res
                .logs
                .iter()
                .any(|l| l.contains("No upstream branch configured; retrying git push -u origin main")),
            "expected upstream retry log, got: {:?}",
            pub_res.logs
        );
    }
}
