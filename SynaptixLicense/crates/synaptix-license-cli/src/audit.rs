use std::fs;
use std::path::{Path, PathBuf};

/// Checks whether a byte slice contains any CR (`\r`, 0x0D) byte.
pub fn contains_cr(bytes: &[u8]) -> bool {
    bytes.contains(&b'\r')
}

/// Normalizes CRLF (`\r\n`) and lone CR (`\r`) line endings to LF (`\n`).
pub fn normalize_lf(bytes: &[u8]) -> Vec<u8> {
    let mut out = Vec::with_capacity(bytes.len());
    let mut i = 0;
    while i < bytes.len() {
        if bytes[i] == b'\r' {
            if i + 1 < bytes.len() && bytes[i + 1] == b'\n' {
                i += 1;
            }
            out.push(b'\n');
        } else {
            out.push(bytes[i]);
        }
        i += 1;
    }
    out
}

/// Validates that `<repo_dir>/.gitattributes` exists and contains both
/// `*.json -text` and `*.sig -text` rules.
pub fn check_gitattributes(repo_dir: &Path) -> Result<(), Vec<String>> {
    let attr_path = repo_dir.join(".gitattributes");
    let content = match fs::read_to_string(&attr_path) {
        Ok(c) => c,
        Err(err) => {
            return Err(vec![format!(
                "missing or unreadable .gitattributes at {}: {err}",
                attr_path.display()
            )]);
        }
    };

    let mut has_json_no_text = false;
    let mut has_sig_no_text = false;

    for raw_line in content.lines() {
        let line = raw_line.trim();
        if line.is_empty() || line.starts_with('#') {
            continue;
        }
        let mut parts = line.split_whitespace();
        if let Some(pattern) = parts.next() {
            let attrs: Vec<&str> = parts.collect();
            if pattern == "*.json" && attrs.contains(&"-text") {
                has_json_no_text = true;
            }
            if pattern == "*.sig" && attrs.contains(&"-text") {
                has_sig_no_text = true;
            }
        }
    }

    let mut errors = Vec::new();
    if !has_json_no_text {
        errors.push(".gitattributes is missing required rule: *.json -text".to_string());
    }
    if !has_sig_no_text {
        errors.push(".gitattributes is missing required rule: *.sig -text".to_string());
    }

    if errors.is_empty() {
        Ok(())
    } else {
        Err(errors)
    }
}

/// Detects raw formatted Synaptix license keys (`SYN-<4>-<4>-<4>-<4>`).
pub fn find_raw_license_key_pattern(text: &str) -> bool {
    let bytes = text.as_bytes();
    if bytes.len() < 23 {
        return false;
    }
    for i in 0..=bytes.len() - 23 {
        if i > 0 && bytes[i - 1].is_ascii_alphanumeric() {
            continue;
        }
        if i + 23 < bytes.len() && bytes[i + 23].is_ascii_alphanumeric() {
            continue;
        }
        let s = &bytes[i..i + 23];
        let prefix_ok = s[0].eq_ignore_ascii_case(&b'S')
            && s[1].eq_ignore_ascii_case(&b'Y')
            && s[2].eq_ignore_ascii_case(&b'N')
            && s[3] == b'-';
        if !prefix_ok {
            continue;
        }
        if s[8] != b'-' || s[13] != b'-' || s[18] != b'-' {
            continue;
        }
        let groups_ok = s[4..8].iter().all(|b| b.is_ascii_alphanumeric())
            && s[9..13].iter().all(|b| b.is_ascii_alphanumeric())
            && s[14..18].iter().all(|b| b.is_ascii_alphanumeric())
            && s[19..23].iter().all(|b| b.is_ascii_alphanumeric());
        if groups_ok {
            return true;
        }
    }
    false
}

/// Scans raw text for plaintext secret leaks (license keys, GitHub PAT prefixes, private key blocks).
pub fn scan_text_for_leaks(text: &str, label: &str) -> Vec<String> {
    let mut findings = Vec::new();

    if find_raw_license_key_pattern(text) {
        findings.push(format!(
            "{label}: detected plaintext formatted license key pattern (only salted hashes may be published)"
        ));
    }

    let pat_prefixes = [
        concat!("gh", "p_"),
        concat!("github_", "pat_"),
        concat!("gh", "o_"),
        concat!("gh", "u_"),
        concat!("gh", "s_"),
        concat!("gh", "r_"),
    ];
    for prefix in pat_prefixes {
        if text.contains(prefix) {
            findings.push(format!(
                "{label}: detected potential GitHub token prefix ({prefix})"
            ));
        }
    }

    let pem_marker = concat!("-----BEGIN ", "PRIVATE KEY-----");
    if text.contains(pem_marker) {
        findings.push(format!("{label}: detected PEM private key block"));
    }

    findings
}

const FORBIDDEN_RAW_FIELDS: &[&str] = &[
    "hwid",
    "hwids",
    "raw_hwid",
    "plaintext_hwid",
    "server_hwid",
    "server_hwids",
    "machine_guid",
    "baseboard_serial",
    "license_key",
    "raw_key",
    "plaintext_key",
    "key",
    "private_key",
    "secret_key",
    "secret_seed",
    "signing_key",
    "github_pat",
    "github_token",
    "pat",
    "vault",
];

/// Recursively inspects a JSON tree for forbidden plaintext HWID, key, or credential fields.
pub fn scan_json_value_for_forbidden_fields(
    value: &serde_json::Value,
    file_label: &str,
    json_path: &str,
    findings: &mut Vec<String>,
) {
    match value {
        serde_json::Value::Object(map) => {
            for (k, v) in map {
                let child_path = if json_path.is_empty() {
                    k.clone()
                } else {
                    format!("{json_path}.{k}")
                };
                let lower = k.to_ascii_lowercase();
                if FORBIDDEN_RAW_FIELDS.contains(&lower.as_str()) {
                    findings.push(format!(
                        "{file_label}: forbidden plaintext/raw field `{child_path}` found in published manifest"
                    ));
                }
                scan_json_value_for_forbidden_fields(v, file_label, &child_path, findings);
            }
        }
        serde_json::Value::Array(items) => {
            for (idx, item) in items.iter().enumerate() {
                let child_path = format!("{json_path}[{idx}]");
                scan_json_value_for_forbidden_fields(item, file_label, &child_path, findings);
            }
        }
        _ => {}
    }
}

/// Walks `<repo_dir>` (excluding `.git`) and flags forbidden secret files such as `*.key` or `vault.json`.
pub fn scan_repo_for_forbidden_files(repo_dir: &Path) -> Vec<String> {
    let mut findings = Vec::new();
    collect_forbidden_files(repo_dir, repo_dir, &mut findings);
    findings
}

fn collect_forbidden_files(root: &Path, dir: &Path, findings: &mut Vec<String>) {
    let Ok(entries) = fs::read_dir(dir) else {
        return;
    };
    let mut paths: Vec<PathBuf> = entries.flatten().map(|e| e.path()).collect();
    paths.sort();

    for path in paths {
        if let Some(name) = path.file_name().and_then(|n| n.to_str()) {
            if name == ".git" {
                continue;
            }
            if path.is_dir() {
                collect_forbidden_files(root, &path, findings);
                continue;
            }
            let lower = name.to_ascii_lowercase();
            let rel = path.strip_prefix(root).unwrap_or(&path).display();
            if lower.ends_with(".key")
                || lower.ends_with(".pem")
                || lower.ends_with(".p12")
                || lower.ends_with(".pfx")
                || lower == "vault.json"
            {
                findings.push(format!(
                    "{rel}: forbidden private key or vault file present in public license repository"
                ));
            }
        }
    }
}

/// Recursively collects all `.json` files under `<repo_dir>/v1`, sorted deterministically.
pub fn collect_v1_json_files(repo_dir: &Path) -> Result<Vec<PathBuf>, String> {
    let v1_dir = repo_dir.join("v1");
    if !v1_dir.is_dir() {
        return Err(format!("missing v1 directory at {}", v1_dir.display()));
    }
    let mut files = Vec::new();
    walk_extension(&v1_dir, "json", &mut files)?;
    files.sort();
    Ok(files)
}

/// Recursively collects all `.sig` files under `<repo_dir>/v1`, sorted deterministically.
pub fn collect_v1_sig_files(repo_dir: &Path) -> Result<Vec<PathBuf>, String> {
    let v1_dir = repo_dir.join("v1");
    if !v1_dir.is_dir() {
        return Err(format!("missing v1 directory at {}", v1_dir.display()));
    }
    let mut files = Vec::new();
    walk_extension(&v1_dir, "sig", &mut files)?;
    files.sort();
    Ok(files)
}

fn walk_extension(dir: &Path, ext: &str, out: &mut Vec<PathBuf>) -> Result<(), String> {
    let entries = fs::read_dir(dir)
        .map_err(|err| format!("failed to read directory {}: {err}", dir.display()))?;
    for entry in entries {
        let entry = entry.map_err(|err| format!("failed to read directory entry: {err}"))?;
        let path = entry.path();
        if path.is_dir() {
            walk_extension(&path, ext, out)?;
        } else if path
            .extension()
            .and_then(|e| e.to_str())
            .is_some_and(|e| e.eq_ignore_ascii_case(ext))
        {
            out.push(path);
        }
    }
    Ok(())
}

/// Appends `.sig` to a file path (e.g. `licenses.json` -> `licenses.json.sig`).
pub fn sig_path_for(json_path: &Path) -> PathBuf {
    let mut os = json_path.as_os_str().to_os_string();
    os.push(".sig");
    PathBuf::from(os)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn normalizes_crlf_and_lone_cr() {
        assert_eq!(normalize_lf(b"a\r\nb\rc\n"), b"a\nb\nc\n");
        assert!(contains_cr(b"hello\r\n"));
        assert!(!contains_cr(b"hello\n"));
    }

    #[test]
    fn detects_raw_license_key_and_tokens() {
        let fake_key = format!("{}-{}-{}-{}-{}", "SYN", "AB12", "CD34", "EF56", "GH78");
        assert!(find_raw_license_key_pattern(&fake_key));
        assert!(find_raw_license_key_pattern(&format!(
            "{{\"note\":\"{fake_key}\"}}"
        )));
        assert!(!find_raw_license_key_pattern(
            "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"
        ));

        let fake_pat = format!("{}1234567890abcdef", concat!("gh", "p_"));
        let leaks = scan_text_for_leaks(&fake_pat, "test.json");
        assert!(!leaks.is_empty());
    }

    #[test]
    fn detects_forbidden_json_fields() {
        let val: serde_json::Value =
            serde_json::json!({"entries": [{"hwid_hash": "abc", "raw_hwid": "123"}]});
        let mut findings = Vec::new();
        scan_json_value_for_forbidden_fields(&val, "test.json", "", &mut findings);
        assert_eq!(findings.len(), 1);
        assert!(findings[0].contains("raw_hwid"));
    }
}
