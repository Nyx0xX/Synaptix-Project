mod audit;

use std::fs::{self, OpenOptions};
use std::io::Write;
use std::path::Path;
use std::process::ExitCode;

use synaptix_license_core::{
    check_plaintext_leaks, decode_hex, generate_seed_hex, salted_hash, sign_bytes,
    verify_detached_signature, CustomerLicenseV1, StudioRegistryV1, MAX_AUTH_SERVER_USERS,
    SCHEMA_VERSION,
};
use zeroize::Zeroizing;

const TEMPLATE_GITATTRIBUTES: &str =
    include_str!("../../../templates/github-pages-repo/.gitattributes");
const TEMPLATE_STUDIO_LICENSES: &str =
    include_str!("../../../templates/github-pages-repo/v1/studio/licenses.json");
const TEMPLATE_README: &str = include_str!("../../../templates/github-pages-repo/README.md");

fn main() -> ExitCode {
    let args: Vec<String> = std::env::args().skip(1).collect();
    match run(&args) {
        Ok(()) => ExitCode::SUCCESS,
        Err(msg) => {
            eprintln!("error: {msg}");
            ExitCode::FAILURE
        }
    }
}

fn run(args: &[String]) -> Result<(), String> {
    if args.is_empty() || matches!(args[0].as_str(), "-h" | "--help" | "help") {
        print_usage();
        return Ok(());
    }

    match args[0].as_str() {
        "keygen" => {
            if args.len() != 2 {
                return Err("usage: synaptix-license-cli keygen <secret-file>".to_string());
            }
            cmd_keygen(Path::new(&args[1]))
        }
        "sign" => cmd_sign(&args[1..]),
        "verify" => {
            if args.len() != 3 {
                return Err(
                    "usage: synaptix-license-cli verify <pubkey-hex> <json-file>".to_string()
                );
            }
            cmd_verify(&args[1], Path::new(&args[2]))
        }
        "hash" => {
            if args.len() != 3 {
                return Err("usage: synaptix-license-cli hash <salt> <value>".to_string());
            }
            cmd_hash(&args[1], &args[2])
        }
        "init-repo" => {
            if args.len() != 2 {
                return Err("usage: synaptix-license-cli init-repo <target-dir>".to_string());
            }
            cmd_init_repo(Path::new(&args[1]))
        }
        "check-repo" => {
            if args.len() != 3 {
                return Err(
                    "usage: synaptix-license-cli check-repo <repo-dir> <pubkey-hex>".to_string(),
                );
            }
            cmd_check_repo(Path::new(&args[1]), &args[2])
        }
        other => Err(format!(
            "unknown subcommand `{other}` (run with --help for usage)"
        )),
    }
}

fn print_usage() {
    println!(
        "\
synaptix-license-cli — Headless owner CLI for SynaptixLicense v1

USAGE:
  synaptix-license-cli keygen <secret-file>
  synaptix-license-cli sign [--normalize-lf] <secret-file> <json-file>
  synaptix-license-cli verify <pubkey-hex> <json-file>
  synaptix-license-cli hash <salt> <value>
  synaptix-license-cli init-repo <target-dir>
  synaptix-license-cli check-repo <repo-dir> <pubkey-hex>"
    );
}

fn cmd_keygen(secret_path: &Path) -> Result<(), String> {
    if secret_path.exists() {
        return Err(format!(
            "refusing to overwrite existing secret key file: {}",
            secret_path.display()
        ));
    }

    if let Some(parent) = secret_path.parent() {
        if !parent.as_os_str().is_empty() {
            fs::create_dir_all(parent).map_err(|err| {
                format!(
                    "failed to create parent directory {}: {err}",
                    parent.display()
                )
            })?;
        }
    }

    let (seed_hex, pubkey_hex) =
        generate_seed_hex().map_err(|err| format!("key generation failed: {err}"))?;
    let seed_hex = Zeroizing::new(seed_hex);
    let seed_line = Zeroizing::new(format!("{}\n", seed_hex.as_str()));

    let mut file = OpenOptions::new()
        .write(true)
        .create_new(true)
        .open(secret_path)
        .map_err(|err| {
            format!(
                "refusing to overwrite or unable to create {}: {err}",
                secret_path.display()
            )
        })?;

    file.write_all(seed_line.as_bytes())
        .map_err(|err| format!("failed to write secret key {}: {err}", secret_path.display()))?;

    println!("{pubkey_hex}");
    Ok(())
}

fn cmd_sign(args: &[String]) -> Result<(), String> {
    let mut normalize_lf = false;
    let mut positional: Vec<&str> = Vec::new();

    for arg in args {
        if arg == "--normalize-lf" {
            normalize_lf = true;
        } else if arg.starts_with('-') {
            return Err(format!("unknown flag for sign: {arg}"));
        } else {
            positional.push(arg.as_str());
        }
    }

    if positional.len() != 2 {
        return Err(
            "usage: synaptix-license-cli sign [--normalize-lf] <secret-file> <json-file>"
                .to_string(),
        );
    }

    let secret_path = Path::new(positional[0]);
    let json_path = Path::new(positional[1]);

    let secret_text = Zeroizing::new(fs::read_to_string(secret_path).map_err(|err| {
        format!(
            "failed to read secret key file {}: {err}",
            secret_path.display()
        )
    })?);

    let mut json_bytes = fs::read(json_path)
        .map_err(|err| format!("failed to read JSON file {}: {err}", json_path.display()))?;

    if audit::contains_cr(&json_bytes) {
        if normalize_lf {
            json_bytes = audit::normalize_lf(&json_bytes);
            fs::write(json_path, &json_bytes).map_err(|err| {
                format!(
                    "failed to write LF-normalized JSON {}: {err}",
                    json_path.display()
                )
            })?;
        } else {
            return Err(format!(
                "{} contains CR/CRLF line endings; signed manifests must be LF-only (pass --normalize-lf to convert in place)",
                json_path.display()
            ));
        }
    }

    let sig_hex = sign_bytes(&json_bytes, secret_text.trim())
        .map_err(|err| format!("signing failed: {err}"))?;
    let sig_line = format!("{sig_hex}\n");
    let sig_path = audit::sig_path_for(json_path);

    fs::write(&sig_path, sig_line.as_bytes())
        .map_err(|err| format!("failed to write signature {}: {err}", sig_path.display()))?;

    println!("wrote {}", sig_path.display());
    Ok(())
}

fn cmd_verify(pubkey_hex: &str, json_path: &Path) -> Result<(), String> {
    let json_bytes = fs::read(json_path)
        .map_err(|err| format!("failed to read JSON file {}: {err}", json_path.display()))?;
    let sig_path = audit::sig_path_for(json_path);
    let sig_bytes = fs::read(&sig_path)
        .map_err(|err| format!("failed to read signature file {}: {err}", sig_path.display()))?;
    let sig_text = std::str::from_utf8(&sig_bytes)
        .map_err(|err| format!("signature file {} is not UTF-8: {err}", sig_path.display()))?;

    verify_detached_signature(&json_bytes, sig_text.trim(), pubkey_hex.trim())
        .map_err(|err| format!("signature verification failed: {err}"))?;
    let summary = validate_any_v1_manifest(&json_bytes)?;
    println!("verified ok: {summary}");
    Ok(())
}

fn cmd_hash(salt: &str, value: &str) -> Result<(), String> {
    if salt.is_empty() {
        return Err("salt must not be empty".to_string());
    }
    println!("{}", salted_hash(salt, value));
    Ok(())
}

fn write_lf_file(path: &Path, content: &str) -> Result<(), String> {
    let lf = audit::normalize_lf(content.as_bytes());
    fs::write(path, &lf)
        .map_err(|err| format!("failed to write {}: {err}", path.display()))
}

fn cmd_init_repo(target_dir: &Path) -> Result<(), String> {
    let studio_dir = target_dir.join("v1").join("studio");
    let customers_dir = target_dir.join("v1").join("customers");
    let studio_file = studio_dir.join("licenses.json");

    if studio_file.exists() {
        return Err(format!(
            "refusing to clobber existing studio registry: {}",
            studio_file.display()
        ));
    }

    fs::create_dir_all(&studio_dir).map_err(|err| {
        format!(
            "failed to create directory {}: {err}",
            studio_dir.display()
        )
    })?;
    fs::create_dir_all(&customers_dir).map_err(|err| {
        format!(
            "failed to create directory {}: {err}",
            customers_dir.display()
        )
    })?;

    write_lf_file(&target_dir.join(".gitattributes"), TEMPLATE_GITATTRIBUTES)?;
    write_lf_file(&studio_file, TEMPLATE_STUDIO_LICENSES)?;
    write_lf_file(&customers_dir.join(".gitkeep"), "")?;
    write_lf_file(&target_dir.join("README.md"), TEMPLATE_README)?;

    println!("initialized license repository at {}", target_dir.display());
    Ok(())
}

fn cmd_check_repo(repo_dir: &Path, pubkey_hex: &str) -> Result<(), String> {
    if !repo_dir.is_dir() {
        return Err(format!(
            "repository directory does not exist: {}",
            repo_dir.display()
        ));
    }

    let mut errors: Vec<String> = Vec::new();

    if let Err(err) = decode_hex::<32>(pubkey_hex.trim()) {
        errors.push(format!("invalid public key hex: {err}"));
    }

    if let Err(attr_errors) = audit::check_gitattributes(repo_dir) {
        errors.extend(attr_errors);
    }

    errors.extend(audit::scan_repo_for_forbidden_files(repo_dir));

    let json_files = match audit::collect_v1_json_files(repo_dir) {
        Ok(files) => files,
        Err(err) => {
            errors.push(err);
            Vec::new()
        }
    };

    if json_files.is_empty() {
        errors.push("no JSON manifests found under v1/".to_string());
    }

    let expected_studio = repo_dir.join("v1").join("studio").join("licenses.json");
    if !expected_studio.is_file() {
        errors.push("missing required studio registry: v1/studio/licenses.json".to_string());
    }

    if let Ok(sig_files) = audit::collect_v1_sig_files(repo_dir) {
        for sig_path in sig_files {
            if let Some(sig_str) = sig_path.to_str() {
                if let Some(json_str) = sig_str.strip_suffix(".sig") {
                    if !Path::new(json_str).is_file() {
                        let rel = sig_path.strip_prefix(repo_dir).unwrap_or(&sig_path);
                        errors.push(format!(
                            "{}: orphan .sig file has no matching .json manifest",
                            rel.display()
                        ));
                    }
                }
            }
        }
    }

    let mut verified_count = 0usize;

    for json_path in &json_files {
        let rel = json_path.strip_prefix(repo_dir).unwrap_or(json_path);
        let rel_norm = rel.to_string_lossy().replace('\\', "/");

        let json_bytes = match fs::read(json_path) {
            Ok(b) => b,
            Err(err) => {
                errors.push(format!("{rel_norm}: failed to read file: {err}"));
                continue;
            }
        };

        if audit::contains_cr(&json_bytes) {
            errors.push(format!(
                "{rel_norm}: contains CR/CRLF line endings (must be LF-only)"
            ));
        }

        let sig_path = audit::sig_path_for(json_path);
        let sig_bytes = match fs::read(&sig_path) {
            Ok(b) => Some(b),
            Err(_) => {
                errors.push(format!(
                    "{rel_norm}: missing matching signature file {rel_norm}.sig"
                ));
                None
            }
        };

        if let Some(sig_raw) = sig_bytes {
            if audit::contains_cr(&sig_raw) {
                errors.push(format!(
                    "{rel_norm}.sig: contains CR/CRLF line endings (must be LF-only)"
                ));
            }
            match std::str::from_utf8(&sig_raw) {
                Ok(sig_text) => {
                    if let Err(err) =
                        verify_detached_signature(&json_bytes, sig_text.trim(), pubkey_hex.trim())
                    {
                        errors.push(format!("{rel_norm}: signature verification failed: {err}"));
                    } else {
                        verified_count += 1;
                    }
                }
                Err(err) => {
                    errors.push(format!("{rel_norm}.sig: invalid UTF-8: {err}"));
                }
            }
        }

        match std::str::from_utf8(&json_bytes) {
            Ok(text) => {
                errors.extend(audit::scan_text_for_leaks(text, &rel_norm));
                for finding in check_plaintext_leaks(text) {
                    let msg = format!("{rel_norm}: {finding}");
                    if !errors.contains(&msg) {
                        errors.push(msg);
                    }
                }
            }
            Err(err) => {
                errors.push(format!("{rel_norm}: invalid UTF-8: {err}"));
                continue;
            }
        }

        match serde_json::from_slice::<serde_json::Value>(&json_bytes) {
            Ok(val) => {
                audit::scan_json_value_for_forbidden_fields(&val, &rel_norm, "", &mut errors);
            }
            Err(err) => {
                errors.push(format!("{rel_norm}: invalid JSON syntax: {err}"));
                continue;
            }
        }

        let schema_result = if rel_norm == "v1/studio/licenses.json" {
            validate_studio_manifest(&json_bytes).map(|_| ())
        } else if rel_norm.starts_with("v1/customers/") {
            validate_customer_manifest(&json_bytes, true).map(|_| ())
        } else {
            validate_any_v1_manifest(&json_bytes).map(|_| ())
        };

        if let Err(err) = schema_result {
            errors.push(format!("{rel_norm}: {err}"));
        }
    }

    if !errors.is_empty() {
        for err in &errors {
            eprintln!("  - {err}");
        }
        return Err(format!("check-repo failed with {} error(s)", errors.len()));
    }

    println!(
        "check-repo ok: verified {verified_count} manifest(s) in {}",
        repo_dir.display()
    );
    Ok(())
}

fn validate_studio_manifest(json_bytes: &[u8]) -> Result<String, String> {
    let reg = StudioRegistryV1::parse_json(json_bytes)
        .map_err(|e| format!("invalid StudioRegistryV1: {e}"))?;
    reg.validate()
        .map_err(|e| format!("StudioRegistryV1 validation failed: {e}"))?;
    if reg.schema != SCHEMA_VERSION {
        return Err(format!(
            "unsupported schema version: {} (expected {SCHEMA_VERSION})",
            reg.schema
        ));
    }
    if reg.product != "studio" {
        return Err(format!(
            "expected product \"studio\", got \"{}\"",
            reg.product
        ));
    }
    Ok(format!(
        "StudioRegistryV1 (revision={}, entries={})",
        reg.revision,
        reg.entries.len()
    ))
}

fn validate_customer_manifest(json_bytes: &[u8], enforce_cap: bool) -> Result<String, String> {
    let lic = CustomerLicenseV1::parse_json(json_bytes)
        .map_err(|e| format!("invalid CustomerLicenseV1: {e}"))?;
    lic.validate()
        .map_err(|e| format!("CustomerLicenseV1 validation failed: {e}"))?;
    if lic.schema != SCHEMA_VERSION {
        return Err(format!(
            "unsupported schema version: {} (expected {SCHEMA_VERSION})",
            lic.schema
        ));
    }
    if enforce_cap && lic.products.auth_server.max_users > MAX_AUTH_SERVER_USERS {
        return Err(format!(
            "products.auth_server.max_users ({}) exceeds RF Online AoP 4.15 hard cap of {MAX_AUTH_SERVER_USERS}",
            lic.products.auth_server.max_users
        ));
    }
    Ok(format!(
        "CustomerLicenseV1 (customer_id={}, revision={})",
        lic.customer_id, lic.revision
    ))
}

fn validate_any_v1_manifest(json_bytes: &[u8]) -> Result<String, String> {
    let val: serde_json::Value = serde_json::from_slice(json_bytes)
        .map_err(|err| format!("invalid JSON syntax: {err}"))?;
    let schema = val
        .get("schema")
        .and_then(|v| v.as_u64())
        .ok_or_else(|| "missing integer `schema` field".to_string())?;
    if schema != u64::from(SCHEMA_VERSION) {
        return Err(format!(
            "unsupported schema version: {schema} (expected {SCHEMA_VERSION})"
        ));
    }

    if val.get("product").is_some() || val.get("entries").is_some() {
        validate_studio_manifest(json_bytes)
    } else if val.get("customer_id").is_some() || val.get("products").is_some() {
        validate_customer_manifest(json_bytes, true)
    } else {
        Err("JSON does not match StudioRegistryV1 or CustomerLicenseV1".to_string())
    }
}
