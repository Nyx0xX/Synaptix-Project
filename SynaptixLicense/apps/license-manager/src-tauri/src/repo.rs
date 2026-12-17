use std::collections::BTreeMap;
use std::fs::{self, OpenOptions};
use std::io::Write;
use std::path::Path;
use std::process::Command;

#[cfg(windows)]
use std::os::windows::process::CommandExt;

use synaptix_license_core::{
    generate_seed_hex, public_key_from_seed_hex, to_canonical_lf_json, CustomerLicenseV1,
    StudioRegistryV1, DEFAULT_STUDIO_GRACE_HOURS, SCHEMA_VERSION,
};

use crate::config::{ensure_path_outside_git_repo, write_atomic_lf};
use crate::models::{KeyStatusDto, RepoStatusDto};

#[cfg(windows)]
const CREATE_NO_WINDOW: u32 = 0x0800_0000;

const GIT_AUTHOR_NAME: &str = "Nyx0xX";
const GIT_AUTHOR_EMAIL: &str = "nyx0xx.ops@gmail.com";

pub const GITATTRIBUTES_DEFAULT: &str = "* text=auto\n*.json -text\n*.sig -text\n";

const REPO_README_DEFAULT: &str = r#"# Synaptix Licenses (Public Signed Registry)

This repository serves signed SynaptixLicense v1 payloads over GitHub Pages:

`https://nyx0xx.github.io/synaptix-licenses/v1/...`

## Layout

- `v1/studio/licenses.json` + `.sig` — Studio Tool license registry (salted SHA-256 hashes only)
- `v1/customers/<customer_id>.json` + `.sig` — Per-customer deployment licenses

## Binary-Exact Invariant

`.gitattributes` enforces `*.json -text` and `*.sig -text` so Git never alters LF line endings.
Ed25519 detached signatures cover the exact raw UTF-8 LF bytes of each `.json` file.

## Security Notice

- NEVER commit private signing keys (`license-master.key`) to this repository.
- NEVER commit local operator vaults (`vault.json`), plaintext license keys, or raw HWIDs.
"#;

#[derive(Debug, Clone)]
pub struct DiskRepoState {
    pub studio: Option<StudioRegistryV1>,
    pub studio_raw: String,
    pub studio_has_sig: bool,
    pub customers: BTreeMap<String, DiskCustomerFile>,
    pub warnings: Vec<String>,
}

#[derive(Debug, Clone)]
pub struct DiskCustomerFile {
    pub license: CustomerLicenseV1,
    pub raw_json: String,
    pub has_sig: bool,
}

pub fn empty_studio_registry() -> StudioRegistryV1 {
    StudioRegistryV1 {
        schema: SCHEMA_VERSION,
        product: "studio".to_string(),
        revision: 0,
        generated_at: 0,
        offline_grace_hours: DEFAULT_STUDIO_GRACE_HOURS,
        entries: Vec::new(),
    }
}

pub fn format_pubkey_fingerprint(pubkey_hex: &str) -> String {
    let upper = pubkey_hex.trim().to_ascii_uppercase();
    let short: String = upper.chars().take(16).collect();
    let mut parts = Vec::new();
    let chars: Vec<char> = short.chars().collect();
    for chunk in chars.chunks(4) {
        parts.push(chunk.iter().collect::<String>());
    }
    parts.join(":")
}

pub fn read_seed_hex_from_file(key_path: &Path) -> Result<String, String> {
    let raw = fs::read_to_string(key_path).map_err(|e| {
        format!(
            "Failed to read master signing key {}: {e}",
            key_path.display()
        )
    })?;
    let trimmed = raw.trim().to_string();
    if trimmed.len() != 64 || !trimmed.bytes().all(|b| b.is_ascii_hexdigit()) {
        return Err(format!(
            "Invalid signing key format in {}: expected 64 hex characters (32-byte Ed25519 seed).",
            key_path.display()
        ));
    }
    Ok(trimmed)
}

pub fn inspect_signing_key(key_path: &Path) -> KeyStatusDto {
    let path_str = key_path.to_string_lossy().into_owned();
    if !key_path.exists() {
        return KeyStatusDto {
            path: path_str,
            exists: false,
            public_key_hex: None,
            fingerprint: None,
            error: None,
        };
    }

    match read_seed_hex_from_file(key_path).and_then(|seed| {
        public_key_from_seed_hex(&seed)
            .map_err(|e| format!("Failed to derive public key from {}: {e}", key_path.display()))
    }) {
        Ok(pubkey_hex) => {
            let fingerprint = format_pubkey_fingerprint(&pubkey_hex);
            KeyStatusDto {
                path: path_str,
                exists: true,
                public_key_hex: Some(pubkey_hex),
                fingerprint: Some(fingerprint),
                error: None,
            }
        }
        Err(err) => KeyStatusDto {
            path: path_str,
            exists: true,
            public_key_hex: None,
            fingerprint: None,
            error: Some(err),
        },
    }
}

pub fn generate_master_key_file(
    key_path: &Path,
    configured_repo_path: Option<&Path>,
) -> Result<KeyStatusDto, String> {
    ensure_path_outside_git_repo(key_path, configured_repo_path, "master signing key")?;

    if key_path.exists() {
        return Err(format!(
            "Refusing to overwrite existing master signing key at {}. Back up or remove it manually if rotation is intended.",
            key_path.display()
        ));
    }

    if let Some(parent) = key_path.parent() {
        fs::create_dir_all(parent).map_err(|e| {
            format!(
                "Failed to create key directory {}: {e}",
                parent.display()
            )
        })?;
    }

    let (seed_hex, pubkey_hex) =
        generate_seed_hex().map_err(|e| format!("Failed to generate Ed25519 master key: {e}"))?;

    let mut file = OpenOptions::new()
        .write(true)
        .create_new(true)
        .open(key_path)
        .map_err(|e| {
            format!(
                "Failed to create master signing key {}: {e}",
                key_path.display()
            )
        })?;
    file.write_all(format!("{seed_hex}\n").as_bytes())
        .map_err(|e| {
            format!(
                "Failed to write master signing key {}: {e}",
                key_path.display()
            )
        })?;
    file.sync_all().ok();

    Ok(KeyStatusDto {
        path: key_path.to_string_lossy().into_owned(),
        exists: true,
        fingerprint: Some(format_pubkey_fingerprint(&pubkey_hex)),
        public_key_hex: Some(pubkey_hex),
        error: None,
    })
}

pub fn gitattributes_has_required_rules(content: &str) -> bool {
    let mut has_json = false;
    let mut has_sig = false;
    for raw_line in content.lines() {
        let line = raw_line.trim();
        if line.is_empty() || line.starts_with('#') {
            continue;
        }
        let tokens: Vec<&str> = line.split_whitespace().collect();
        if tokens.len() >= 2 {
            let pattern = tokens[0];
            let has_neg_text = tokens[1..].iter().any(|t| *t == "-text");
            if pattern == "*.json" && has_neg_text {
                has_json = true;
            }
            if pattern == "*.sig" && has_neg_text {
                has_sig = true;
            }
        }
    }
    has_json && has_sig
}

pub fn ensure_repo_gitattributes(repo_path: &Path) -> Result<bool, String> {
    let attr_path = repo_path.join(".gitattributes");
    if !attr_path.exists() {
        write_atomic_lf(&attr_path, GITATTRIBUTES_DEFAULT.as_bytes())?;
        return Ok(true);
    }

    let existing = fs::read_to_string(&attr_path)
        .map_err(|e| format!("Failed to read {}: {e}", attr_path.display()))?;
    if gitattributes_has_required_rules(&existing) && !existing.contains('\r') {
        return Ok(false);
    }

    let mut normalized = existing.replace("\r\n", "\n");
    if !normalized.is_empty() && !normalized.ends_with('\n') {
        normalized.push('\n');
    }
    let has_json = normalized.lines().any(|l| {
        let tokens: Vec<&str> = l.split_whitespace().collect();
        tokens.len() >= 2 && tokens[0] == "*.json" && tokens[1..].contains(&"-text")
    });
    let has_sig = normalized.lines().any(|l| {
        let tokens: Vec<&str> = l.split_whitespace().collect();
        tokens.len() >= 2 && tokens[0] == "*.sig" && tokens[1..].contains(&"-text")
    });
    if !has_json {
        normalized.push_str("*.json -text\n");
    }
    if !has_sig {
        normalized.push_str("*.sig -text\n");
    }
    write_atomic_lf(&attr_path, normalized.as_bytes())?;
    Ok(true)
}

fn new_git_command(repo_path: &Path) -> Command {
    let mut cmd = Command::new("git");
    cmd.current_dir(repo_path);
    #[cfg(windows)]
    {
        cmd.creation_flags(CREATE_NO_WINDOW);
    }
    cmd
}

fn run_git_capture(repo_path: &Path, args: &[&str]) -> Result<String, String> {
    let output = new_git_command(repo_path)
        .args(args)
        .output()
        .map_err(|e| format!("Failed to invoke git {:?}: {e}", args))?;
    if output.status.success() {
        Ok(String::from_utf8_lossy(&output.stdout).trim().to_string())
    } else {
        let stderr = String::from_utf8_lossy(&output.stderr).trim().to_string();
        let stdout = String::from_utf8_lossy(&output.stdout).trim().to_string();
        let detail = if !stderr.is_empty() { stderr } else { stdout };
        Err(format!("git {} failed: {detail}", args.join(" ")))
    }
}

pub fn inspect_repo(repo_path: &Path) -> RepoStatusDto {
    let path_str = repo_path.to_string_lossy().into_owned();
    if path_str.trim().is_empty() || !repo_path.exists() {
        return RepoStatusDto {
            path: path_str,
            exists: false,
            is_git_repo: false,
            has_gitattributes: false,
            gitattributes_valid: false,
            has_studio_file: false,
            git_branch: None,
            git_remote_url: None,
            git_dirty: false,
            error: None,
        };
    }

    let is_git_repo = repo_path.join(".git").exists();
    let attr_path = repo_path.join(".gitattributes");
    let has_gitattributes = attr_path.exists();
    let gitattributes_valid = if has_gitattributes {
        fs::read_to_string(&attr_path)
            .map(|c| gitattributes_has_required_rules(&c))
            .unwrap_or(false)
    } else {
        false
    };
    let has_studio_file = repo_path
        .join("v1")
        .join("studio")
        .join("licenses.json")
        .exists();

    let (git_branch, git_remote_url, git_dirty, error) = if is_git_repo {
        let branch = run_git_capture(repo_path, &["rev-parse", "--abbrev-ref", "HEAD"]).ok();
        let remote = run_git_capture(repo_path, &["remote", "get-url", "origin"]).ok();
        let (dirty, err) = match run_git_capture(repo_path, &["status", "--porcelain"]) {
            Ok(out) => (!out.trim().is_empty(), None),
            Err(e) => (false, Some(e)),
        };
        (branch, remote, dirty, err)
    } else {
        (None, None, false, None)
    };

    RepoStatusDto {
        path: path_str,
        exists: true,
        is_git_repo,
        has_gitattributes,
        gitattributes_valid,
        has_studio_file,
        git_branch,
        git_remote_url,
        git_dirty,
        error,
    }
}

pub fn init_license_repo_dir(target_dir: &Path) -> Result<RepoStatusDto, String> {
    if target_dir.as_os_str().is_empty() {
        return Err("Target repository directory cannot be empty.".to_string());
    }

    let studio_dir = target_dir.join("v1").join("studio");
    let customers_dir = target_dir.join("v1").join("customers");

    fs::create_dir_all(&studio_dir)
        .map_err(|e| format!("Failed to create {}: {e}", studio_dir.display()))?;
    fs::create_dir_all(&customers_dir)
        .map_err(|e| format!("Failed to create {}: {e}", customers_dir.display()))?;

    ensure_repo_gitattributes(target_dir)?;

    let studio_file = studio_dir.join("licenses.json");
    if !studio_file.exists() {
        let empty = empty_studio_registry();
        let bytes = to_canonical_lf_json(&empty)
            .map_err(|e| format!("Failed to serialize empty Studio registry: {e}"))?;
        write_atomic_lf(&studio_file, &bytes)?;
    }

    let gitkeep = customers_dir.join(".gitkeep");
    if !gitkeep.exists() {
        write_atomic_lf(&gitkeep, b"")?;
    }

    let readme = target_dir.join("README.md");
    if !readme.exists() {
        write_atomic_lf(&readme, REPO_README_DEFAULT.as_bytes())?;
    }

    Ok(inspect_repo(target_dir))
}

pub fn load_disk_repo_state(repo_path: &Path) -> DiskRepoState {
    let mut state = DiskRepoState {
        studio: None,
        studio_raw: String::new(),
        studio_has_sig: false,
        customers: BTreeMap::new(),
        warnings: Vec::new(),
    };

    if repo_path.as_os_str().is_empty() || !repo_path.exists() {
        return state;
    }

    let studio_path = repo_path.join("v1").join("studio").join("licenses.json");
    if studio_path.exists() {
        match fs::read_to_string(&studio_path) {
            Ok(raw) => match serde_json::from_str::<StudioRegistryV1>(&raw) {
                Ok(parsed) => {
                    if parsed.schema != SCHEMA_VERSION {
                        state.warnings.push(format!(
                            "v1/studio/licenses.json has unsupported schema {} (expected {}).",
                            parsed.schema, SCHEMA_VERSION
                        ));
                    }
                    state.studio_has_sig = repo_path
                        .join("v1")
                        .join("studio")
                        .join("licenses.json.sig")
                        .exists();
                    state.studio_raw = raw;
                    state.studio = Some(parsed);
                }
                Err(e) => {
                    state.warnings.push(format!(
                        "Failed to parse v1/studio/licenses.json: {e}"
                    ));
                }
            },
            Err(e) => {
                state
                    .warnings
                    .push(format!("Failed to read v1/studio/licenses.json: {e}"));
            }
        }
    }

    let customers_dir = repo_path.join("v1").join("customers");
    if customers_dir.is_dir() {
        match fs::read_dir(&customers_dir) {
            Ok(entries) => {
                for entry in entries.flatten() {
                    let path = entry.path();
                    if !path.is_file() {
                        continue;
                    }
                    let ext = path.extension().and_then(|s| s.to_str()).unwrap_or("");
                    if !ext.eq_ignore_ascii_case("json") {
                        continue;
                    }
                    let file_name = path
                        .file_name()
                        .and_then(|s| s.to_str())
                        .unwrap_or("unknown.json")
                        .to_string();
                    match fs::read_to_string(&path) {
                        Ok(raw) => match serde_json::from_str::<CustomerLicenseV1>(&raw) {
                            Ok(parsed) => {
                                if parsed.schema != SCHEMA_VERSION {
                                    state.warnings.push(format!(
                                        "v1/customers/{file_name} has unsupported schema {} (expected {}).",
                                        parsed.schema, SCHEMA_VERSION
                                    ));
                                }
                                let sig_path =
                                    customers_dir.join(format!("{file_name}.sig"));
                                let has_sig = sig_path.exists();
                                state.customers.insert(
                                    parsed.customer_id.clone(),
                                    DiskCustomerFile {
                                        license: parsed,
                                        raw_json: raw,
                                        has_sig,
                                    },
                                );
                            }
                            Err(e) => {
                                state.warnings.push(format!(
                                    "Failed to parse v1/customers/{file_name}: {e}"
                                ));
                            }
                        },
                        Err(e) => {
                            state.warnings.push(format!(
                                "Failed to read v1/customers/{file_name}: {e}"
                            ));
                        }
                    }
                }
            }
            Err(e) => {
                state
                    .warnings
                    .push(format!("Failed to list v1/customers directory: {e}"));
            }
        }
    }

    state
}

pub struct GitPublishOutcome {
    pub committed: bool,
    pub pushed: bool,
    pub commit_hash: Option<String>,
    pub logs: Vec<String>,
}

pub fn is_missing_upstream_error(detail: &str) -> bool {
    let lower = detail.to_ascii_lowercase();
    lower.contains("has no upstream branch")
        || lower.contains("set-upstream")
        || lower.contains("no upstream configured")
}

pub fn resolve_push_branch(branch_opt: Option<&str>) -> String {
    match branch_opt.map(str::trim) {
        Some(b) if !b.is_empty() && b != "HEAD" => b.to_string(),
        _ => "main".to_string(),
    }
}

fn redact_potential_credentials(text: &str) -> String {
    let mut out = String::with_capacity(text.len());
    for word in text.split_inclusive(char::is_whitespace) {
        let lower = word.to_ascii_lowercase();
        if lower.contains("ghp_")
            || lower.contains("github_pat_")
            || ((lower.starts_with("https://") || lower.starts_with("http://"))
                && word
                    .split_once("://")
                    .and_then(|(_, rest)| rest.split('/').next())
                    .map(|authority| authority.contains('@'))
                    .unwrap_or(false))
        {
            out.push_str("<redacted-credential>");
            if let Some(last) = word.chars().last() {
                if last.is_whitespace() {
                    out.push(last);
                }
            }
        } else {
            out.push_str(word);
        }
    }
    out
}

pub fn sanitize_git_branch(branch: &str) -> Result<String, String> {
    let trimmed = branch.trim();
    if trimmed.is_empty() {
        return Ok("main".to_string());
    }
    if trimmed.starts_with('-')
        || trimmed.starts_with('/')
        || trimmed.ends_with('/')
        || trimmed.ends_with('.')
        || trimmed.contains("..")
        || trimmed.contains("@{")
        || trimmed.contains("//")
        || trimmed.chars().any(|c| {
            c.is_whitespace()
                || c.is_control()
                || matches!(c, '~' | '^' | ':' | '?' | '*' | '[' | '\\')
        })
    {
        return Err(format!("Invalid Git branch name '{trimmed}'."));
    }
    Ok(trimmed.to_string())
}

pub fn validate_clean_git_remote_url(remote_url: &str) -> Result<String, String> {
    let trimmed = remote_url.trim();
    if trimmed.is_empty() {
        return Err("Git remote URL cannot be empty.".to_string());
    }
    if trimmed.starts_with('-') || trimmed.chars().any(|c| c.is_whitespace() || c.is_control()) {
        return Err("Git remote URL contains invalid characters or whitespace.".to_string());
    }
    let lower = trimmed.to_ascii_lowercase();
    if lower.contains("ghp_") || lower.contains("github_pat_") {
        return Err(
            "Security violation: Git remote URL must not contain embedded GitHub personal access tokens (ghp_ / github_pat_). Use a clean HTTPS or SSH URL instead."
                .to_string(),
        );
    }

    if let Some(rest) = trimmed.strip_prefix("https://") {
        let authority = rest.split('/').next().unwrap_or("");
        if authority.is_empty() {
            return Err("HTTPS Git remote URL is missing a host name.".to_string());
        }
        if authority.contains('@') {
            return Err(
                "Security violation: HTTPS Git remote URL must not contain embedded credentials or userinfo ('https://user@host'). Use a clean HTTPS URL with Windows Git Credential Manager."
                    .to_string(),
            );
        }
        return Ok(trimmed.to_string());
    }

    if let Some(rest) = trimmed.strip_prefix("git@") {
        if let Some((host, path)) = rest.split_once(':') {
            if !host.is_empty()
                && !path.is_empty()
                && !host.contains('@')
                && !host.contains('/')
                && !path.starts_with('/')
            {
                return Ok(trimmed.to_string());
            }
        }
        return Err(
            "Invalid SSH Git remote URL. Expected format: 'git@github.com:owner/repo.git'."
                .to_string(),
        );
    }

    Err(
        "Unsupported Git remote URL. Only clean 'https://...' or 'git@<host>:<owner>/<repo>.git' SSH URLs without embedded credentials are allowed."
            .to_string(),
    )
}

pub fn setup_git_repository_dir(
    repo_path: &Path,
    branch: &str,
    remote_url: &str,
) -> Result<(), String> {
    if repo_path.as_os_str().is_empty() {
        return Err("Repository path cannot be empty.".to_string());
    }

    let clean_branch = sanitize_git_branch(branch)?;
    let clean_remote = if remote_url.trim().is_empty() {
        None
    } else {
        Some(validate_clean_git_remote_url(remote_url)?)
    };

    fs::create_dir_all(repo_path).map_err(|e| {
        format!(
            "Failed to create repository directory {}: {e}",
            repo_path.display()
        )
    })?;

    if !repo_path.join(".git").exists() {
        if run_git_capture(repo_path, &["init", "-b", &clean_branch]).is_err() {
            run_git_capture(repo_path, &["init"])?;
            run_git_capture(repo_path, &["checkout", "-B", &clean_branch])?;
        }
    }

    if let Some(url) = clean_remote {
        let has_origin = run_git_capture(repo_path, &["remote", "get-url", "origin"]).is_ok();
        if has_origin {
            run_git_capture(repo_path, &["remote", "set-url", "origin", &url])?;
        } else {
            run_git_capture(repo_path, &["remote", "add", "origin", &url])?;
        }
    }

    Ok(())
}

pub fn git_stage_commit_and_optional_push(
    repo_path: &Path,
    commit_message: &str,
    push: bool,
) -> Result<GitPublishOutcome, String> {
    let mut logs = Vec::new();

    if !repo_path.join(".git").exists() {
        return Err(format!(
            "Repository {} is not a Git repository (.git not found). Initialize or clone it before publishing.",
            repo_path.display()
        ));
    }

    // Stage only known repository paths so stray local files are never accidentally committed.
    let mut add_args = vec!["add", "-A", "--", ".gitattributes", "v1"];
    if repo_path.join("README.md").exists() {
        add_args.push("README.md");
    }
    let add_out = new_git_command(repo_path)
        .args(&add_args)
        .output()
        .map_err(|e| format!("Failed to invoke git add: {e}"))?;
    if !add_out.status.success() {
        let stderr = String::from_utf8_lossy(&add_out.stderr).trim().to_string();
        return Err(format!("git add failed: {stderr}"));
    }
    logs.push(format!("Staged repository paths: {}", add_args[3..].join(", ")));

    // Check if anything is actually staged for commit.
    let diff_cached = new_git_command(repo_path)
        .args(["diff", "--cached", "--quiet"])
        .status()
        .map_err(|e| format!("Failed to check staged git diff: {e}"))?;

    let mut committed = false;
    let mut commit_hash = None;

    if !diff_cached.success() {
        let clean_msg = {
            let trimmed = commit_message.trim();
            if trimmed.is_empty() {
                "Update signed Synaptix licenses".to_string()
            } else {
                trimmed.to_string()
            }
        };

        let commit_out = new_git_command(repo_path)
            .env("GIT_AUTHOR_NAME", GIT_AUTHOR_NAME)
            .env("GIT_AUTHOR_EMAIL", GIT_AUTHOR_EMAIL)
            .env("GIT_COMMITTER_NAME", GIT_AUTHOR_NAME)
            .env("GIT_COMMITTER_EMAIL", GIT_AUTHOR_EMAIL)
            .args(["commit", "-m", &clean_msg])
            .output()
            .map_err(|e| format!("Failed to invoke git commit: {e}"))?;

        if !commit_out.status.success() {
            let stderr = String::from_utf8_lossy(&commit_out.stderr)
                .trim()
                .to_string();
            let stdout = String::from_utf8_lossy(&commit_out.stdout)
                .trim()
                .to_string();
            let detail = if !stderr.is_empty() { stderr } else { stdout };
            return Err(format!("git commit failed: {detail}"));
        }

        committed = true;
        commit_hash = run_git_capture(repo_path, &["rev-parse", "--short", "HEAD"]).ok();
        logs.push(format!(
            "Committed as {GIT_AUTHOR_NAME} <{GIT_AUTHOR_EMAIL}> ({})",
            commit_hash.as_deref().unwrap_or("HEAD")
        ));
    } else {
        logs.push("No staged Git diff to commit; repository tree already matches signed files.".to_string());
    }

    let mut pushed = false;
    if push {
        let push_out = new_git_command(repo_path)
            .args(["push"])
            .output()
            .map_err(|e| format!("Failed to invoke git push: {e}"))?;
        if !push_out.status.success() {
            let stderr = String::from_utf8_lossy(&push_out.stderr)
                .trim()
                .to_string();
            let stdout = String::from_utf8_lossy(&push_out.stdout)
                .trim()
                .to_string();
            let detail = if !stderr.is_empty() { stderr } else { stdout };

            if is_missing_upstream_error(&detail) {
                let detected_branch =
                    run_git_capture(repo_path, &["rev-parse", "--abbrev-ref", "HEAD"]).ok();
                let branch = resolve_push_branch(detected_branch.as_deref());
                logs.push(format!(
                    "No upstream branch configured; retrying git push -u origin {branch}"
                ));

                let retry_out = new_git_command(repo_path)
                    .args(["push", "-u", "origin", &branch])
                    .output()
                    .map_err(|e| format!("Failed to invoke git push -u origin {branch}: {e}"))?;
                if !retry_out.status.success() {
                    let retry_stderr = String::from_utf8_lossy(&retry_out.stderr)
                        .trim()
                        .to_string();
                    let retry_stdout = String::from_utf8_lossy(&retry_out.stdout)
                        .trim()
                        .to_string();
                    let retry_detail = if !retry_stderr.is_empty() {
                        retry_stderr
                    } else {
                        retry_stdout
                    };
                    return Err(format!(
                        "git push -u origin {branch} failed: {}",
                        redact_potential_credentials(&retry_detail)
                    ));
                }
                pushed = true;
                logs.push(format!(
                    "Pushed signed commit to origin/{branch} and configured upstream tracking."
                ));
            } else {
                return Err(format!(
                    "git push failed: {}",
                    redact_potential_credentials(&detail)
                ));
            }
        } else {
            pushed = true;
            logs.push("Pushed signed commit to configured Git remote.".to_string());
        }
    } else {
        logs.push("Push skipped (commit-only mode).".to_string());
    }

    Ok(GitPublishOutcome {
        committed,
        pushed,
        commit_hash,
        logs,
    })
}
