use std::fs;
use std::path::Path;
use std::process::{Command, Output};
use tempfile::TempDir;

fn cli_bin() -> &'static str {
    env!("CARGO_BIN_EXE_synaptix-license-cli")
}

fn run_cli(args: &[&str]) -> Output {
    Command::new(cli_bin())
        .args(args)
        .output()
        .expect("failed to execute synaptix-license-cli")
}

fn assert_ok(out: &Output, ctx: &str) -> String {
    assert!(
        out.status.success(),
        "{ctx} failed (status {:?})\nstdout:\n{}\nstderr:\n{}",
        out.status.code(),
        String::from_utf8_lossy(&out.stdout),
        String::from_utf8_lossy(&out.stderr)
    );
    String::from_utf8_lossy(&out.stdout).into_owned()
}

fn assert_err(out: &Output, ctx: &str) -> String {
    assert!(
        !out.status.success(),
        "{ctx} unexpectedly succeeded\nstdout:\n{}\nstderr:\n{}",
        String::from_utf8_lossy(&out.stdout),
        String::from_utf8_lossy(&out.stderr)
    );
    String::from_utf8_lossy(&out.stderr).into_owned()
}

fn write_lf(path: &Path, content: &str) {
    let lf = content.replace("\r\n", "\n");
    fs::write(path, lf.as_bytes()).expect("write LF file");
}

fn valid_customer_json(max_users: u32, hwid_hash: &str) -> String {
    format!(
        "{{\n  \"schema\": 1,\n  \"customer_id\": \"acme\",\n  \"display_name\": \"Acme RF\",\n  \"status\": \"active\",\n  \"revision\": 1,\n  \"generated_at\": 1765843200,\n  \"expires_at\": 0,\n  \"offline_grace_hours\": 24,\n  \"salt\": \"0123456789abcdef\",\n  \"server_hwid_hashes\": [\n    \"{hwid_hash}\"\n  ],\n  \"products\": {{\n    \"launcher\": {{\n      \"enabled\": true,\n      \"message\": \"\"\n    }},\n    \"auth_server\": {{\n      \"enabled\": true,\n      \"max_users\": {max_users}\n    }},\n    \"guard_server\": {{\n      \"enabled\": true,\n      \"allowed_mods\": [\"core\"]\n    }},\n    \"website\": {{\n      \"enabled\": true\n    }}\n  }}\n}}\n"
    )
}

#[test]
fn full_roundtrip_and_failure_gates() {
    let tmp = TempDir::new().expect("tempdir");
    let key_path = tmp.path().join("keys").join("nested").join("master.key");
    let repo_dir = tmp.path().join("synaptix-licenses");

    // 1. keygen creates parent dirs, writes 64-hex LF seed, prints 64-hex pubkey
    let pubkey_out = assert_ok(
        &run_cli(&["keygen", key_path.to_str().unwrap()]),
        "keygen initial",
    );
    let pubkey_hex = pubkey_out.trim().to_string();
    assert_eq!(pubkey_hex.len(), 64, "pubkey must be 64 hex chars");
    assert!(pubkey_hex.chars().all(|c| c.is_ascii_hexdigit()));

    let key_bytes = fs::read(&key_path).expect("read key file");
    assert!(!key_bytes.contains(&b'\r'), "key file must be LF-only");
    assert_eq!(String::from_utf8(key_bytes.clone()).unwrap().trim().len(), 64);

    // 2. keygen refuses to overwrite existing secret file
    let err = assert_err(
        &run_cli(&["keygen", key_path.to_str().unwrap()]),
        "keygen overwrite refusal",
    );
    assert!(
        err.to_ascii_lowercase().contains("exists")
            || err.to_ascii_lowercase().contains("overwrite"),
        "unexpected overwrite error: {err}"
    );
    assert_eq!(
        fs::read(&key_path).unwrap(),
        key_bytes,
        "original key file must remain untouched"
    );

    // 3. init-repo creates template files (LF-only)
    assert_ok(
        &run_cli(&["init-repo", repo_dir.to_str().unwrap()]),
        "init-repo initial",
    );
    let studio_json = repo_dir.join("v1").join("studio").join("licenses.json");
    assert!(repo_dir.join(".gitattributes").is_file());
    assert!(studio_json.is_file());
    assert!(repo_dir.join("v1").join("customers").join(".gitkeep").is_file());
    assert!(repo_dir.join("README.md").is_file());
    assert!(!fs::read(&studio_json).unwrap().contains(&b'\r'));

    // init-repo refuses to clobber existing v1/studio/licenses.json
    assert_err(
        &run_cli(&["init-repo", repo_dir.to_str().unwrap()]),
        "init-repo clobber refusal",
    );

    // 4. hash produces deterministic, case/whitespace-normalized salted SHA-256
    let salt = "a1b2c3d4e5f60718";
    let h1 = assert_ok(&run_cli(&["hash", salt, "  board-serial-001  "]), "hash 1")
        .trim()
        .to_string();
    let h2 = assert_ok(&run_cli(&["hash", salt, "BOARD-SERIAL-001"]), "hash 2")
        .trim()
        .to_string();
    assert_eq!(h1.len(), 64);
    assert_eq!(h1, h2, "hash must normalize trim + uppercase");

    // 5. Write valid customer manifest and sign both studio & customer manifests
    let customer_json = repo_dir.join("v1").join("customers").join("acme.json");
    write_lf(&customer_json, &valid_customer_json(2532, &h1));

    assert_ok(
        &run_cli(&[
            "sign",
            key_path.to_str().unwrap(),
            studio_json.to_str().unwrap(),
        ]),
        "sign studio",
    );
    assert_ok(
        &run_cli(&[
            "sign",
            key_path.to_str().unwrap(),
            customer_json.to_str().unwrap(),
        ]),
        "sign customer",
    );

    let studio_sig = fs::read(repo_dir.join("v1/studio/licenses.json.sig")).unwrap();
    assert!(!studio_sig.contains(&b'\r'), ".sig must be LF-only");
    assert_eq!(String::from_utf8(studio_sig).unwrap().trim().len(), 128);

    // 6. verify passes for both studio & customer manifests
    assert_ok(
        &run_cli(&["verify", &pubkey_hex, studio_json.to_str().unwrap()]),
        "verify studio",
    );
    assert_ok(
        &run_cli(&["verify", &pubkey_hex, customer_json.to_str().unwrap()]),
        "verify customer",
    );

    // verify rejects wrong public key
    let wrong_pubkey = "0".repeat(64);
    assert_err(
        &run_cli(&["verify", &wrong_pubkey, studio_json.to_str().unwrap()]),
        "verify wrong pubkey",
    );

    // 7. check-repo passes on clean signed repository
    assert_ok(
        &run_cli(&["check-repo", repo_dir.to_str().unwrap(), &pubkey_hex]),
        "check-repo clean",
    );
}

#[test]
fn sign_rejects_crlf_unless_normalized() {
    let tmp = TempDir::new().expect("tempdir");
    let key_path = tmp.path().join("master.key");
    let pubkey_hex = assert_ok(&run_cli(&["keygen", key_path.to_str().unwrap()]), "keygen")
        .trim()
        .to_string();

    let crlf_json = tmp.path().join("licenses.json");
    fs::write(
        &crlf_json,
        "{\r\n  \"schema\": 1,\r\n  \"product\": \"studio\",\r\n  \"revision\": 1,\r\n  \"generated_at\": 1,\r\n  \"offline_grace_hours\": 72,\r\n  \"entries\": []\r\n}\r\n",
    )
    .unwrap();

    // Without --normalize-lf, sign must reject CRLF
    assert_err(
        &run_cli(&["sign", key_path.to_str().unwrap(), crlf_json.to_str().unwrap()]),
        "sign crlf rejection",
    );

    // With --normalize-lf, sign normalizes and verifies cleanly
    assert_ok(
        &run_cli(&[
            "sign",
            "--normalize-lf",
            key_path.to_str().unwrap(),
            crlf_json.to_str().unwrap(),
        ]),
        "sign --normalize-lf",
    );
    assert!(!fs::read(&crlf_json).unwrap().contains(&b'\r'));
    assert_ok(
        &run_cli(&["verify", &pubkey_hex, crlf_json.to_str().unwrap()]),
        "verify after normalize-lf",
    );
}

#[test]
fn check_repo_catches_tampering_missing_sig_gitattributes_and_leaks() {
    let tmp = TempDir::new().expect("tempdir");
    let key_path = tmp.path().join("master.key");
    let pubkey_hex = assert_ok(&run_cli(&["keygen", key_path.to_str().unwrap()]), "keygen")
        .trim()
        .to_string();

    // Helper to build a fresh valid repo
    let setup_repo = |name: &str| -> std::path::PathBuf {
        let dir = tmp.path().join(name);
        assert_ok(&run_cli(&["init-repo", dir.to_str().unwrap()]), "init-repo");
        let studio = dir.join("v1").join("studio").join("licenses.json");
        assert_ok(
            &run_cli(&["sign", key_path.to_str().unwrap(), studio.to_str().unwrap()]),
            "sign studio",
        );
        dir
    };

    // Case A: tampered JSON after signing
    {
        let repo = setup_repo("tampered");
        let studio = repo.join("v1/studio/licenses.json");
        let mut content = fs::read_to_string(&studio).unwrap();
        content = content.replace("\"revision\": 0", "\"revision\": 9");
        write_lf(&studio, &content);
        assert_err(
            &run_cli(&["check-repo", repo.to_str().unwrap(), &pubkey_hex]),
            "check-repo tampered JSON",
        );
    }

    // Case B: missing .sig file
    {
        let repo = setup_repo("missing-sig");
        fs::remove_file(repo.join("v1/studio/licenses.json.sig")).unwrap();
        assert_err(
            &run_cli(&["check-repo", repo.to_str().unwrap(), &pubkey_hex]),
            "check-repo missing .sig",
        );
    }

    // Case C: missing .gitattributes or missing *.sig -text rule
    {
        let repo = setup_repo("bad-gitattributes");
        write_lf(&repo.join(".gitattributes"), "* text=auto\n*.json -text\n");
        assert_err(
            &run_cli(&["check-repo", repo.to_str().unwrap(), &pubkey_hex]),
            "check-repo missing *.sig -text",
        );
        fs::remove_file(repo.join(".gitattributes")).unwrap();
        assert_err(
            &run_cli(&["check-repo", repo.to_str().unwrap(), &pubkey_hex]),
            "check-repo missing .gitattributes",
        );
    }

    // Case D: plaintext formatted license key leak in signed manifest
    {
        let repo = setup_repo("key-leak");
        let studio = repo.join("v1/studio/licenses.json");
        let fake_key = format!("{}-{}-{}-{}-{}", "SYN", "1234", "ABCD", "5678", "EF90");
        let leaked = format!(
            "{{\n  \"schema\": 1,\n  \"product\": \"studio\",\n  \"revision\": 1,\n  \"generated_at\": 100,\n  \"offline_grace_hours\": 72,\n  \"entries\": [\n    {{\n      \"id\": \"lic-1\",\n      \"label\": \"Leaked {fake_key}\",\n      \"status\": \"active\",\n      \"tier\": \"pro\",\n      \"salt\": \"0123456789abcdef\",\n      \"key_hash\": \"{}\",\n      \"hwid_hash\": \"{}\",\n      \"expires_at\": 0,\n      \"features\": []\n    }}\n  ]\n}}\n",
            "a".repeat(64),
            "b".repeat(64)
        );
        write_lf(&studio, &leaked);
        assert_ok(
            &run_cli(&["sign", key_path.to_str().unwrap(), studio.to_str().unwrap()]),
            "sign leaked studio",
        );
        let err = assert_err(
            &run_cli(&["check-repo", repo.to_str().unwrap(), &pubkey_hex]),
            "check-repo plaintext key leak",
        );
        assert!(
            err.to_ascii_lowercase().contains("license key"),
            "expected key leak message, got: {err}"
        );
    }

    // Case E: forbidden raw HWID field in signed manifest
    {
        let repo = setup_repo("raw-hwid-leak");
        let studio = repo.join("v1/studio/licenses.json");
        let leaked = format!(
            "{{\n  \"schema\": 1,\n  \"product\": \"studio\",\n  \"revision\": 1,\n  \"generated_at\": 100,\n  \"offline_grace_hours\": 72,\n  \"entries\": [\n    {{\n      \"id\": \"lic-1\",\n      \"label\": \"User\",\n      \"status\": \"active\",\n      \"tier\": \"pro\",\n      \"salt\": \"0123456789abcdef\",\n      \"key_hash\": \"{}\",\n      \"hwid_hash\": \"{}\",\n      \"raw_hwid\": \"BASEBOARD-9999\",\n      \"expires_at\": 0,\n      \"features\": []\n    }}\n  ]\n}}\n",
            "a".repeat(64),
            "b".repeat(64)
        );
        write_lf(&studio, &leaked);
        assert_ok(
            &run_cli(&["sign", key_path.to_str().unwrap(), studio.to_str().unwrap()]),
            "sign raw hwid studio",
        );
        assert_err(
            &run_cli(&["check-repo", repo.to_str().unwrap(), &pubkey_hex]),
            "check-repo raw_hwid leak",
        );
    }

    // Case F: customer auth_server.max_users > 2532 rejected
    {
        let repo = setup_repo("max-users-exceeded");
        let customer = repo.join("v1/customers/acme.json");
        write_lf(&customer, &valid_customer_json(3000, &"c".repeat(64)));
        assert_ok(
            &run_cli(&[
                "sign",
                key_path.to_str().unwrap(),
                customer.to_str().unwrap(),
            ]),
            "sign customer over max_users",
        );
        let err = assert_err(
            &run_cli(&["check-repo", repo.to_str().unwrap(), &pubkey_hex]),
            "check-repo max_users > 2532",
        );
        assert!(err.contains("2532"), "expected 2532 cap error, got: {err}");
    }

    // Case G: schema != 1 rejected
    {
        let repo = setup_repo("bad-schema");
        let studio = repo.join("v1/studio/licenses.json");
        write_lf(
            &studio,
            "{\n  \"schema\": 2,\n  \"product\": \"studio\",\n  \"revision\": 1,\n  \"generated_at\": 1,\n  \"offline_grace_hours\": 72,\n  \"entries\": []\n}\n",
        );
        assert_ok(
            &run_cli(&["sign", key_path.to_str().unwrap(), studio.to_str().unwrap()]),
            "sign schema 2",
        );
        assert_err(
            &run_cli(&["verify", &pubkey_hex, studio.to_str().unwrap()]),
            "verify schema != 1",
        );
        assert_err(
            &run_cli(&["check-repo", repo.to_str().unwrap(), &pubkey_hex]),
            "check-repo schema != 1",
        );
    }

    // Case H: GitHub PAT leak in signed manifest rejected
    {
        let repo = setup_repo("pat-leak");
        let customer = repo.join("v1/customers/acme.json");
        let fake_pat = format!("{}abcdefghijklmnopqrstuvwxyz0123456789", concat!("gh", "p_"));
        let json = valid_customer_json(100, &"d".repeat(64))
            .replace("\"message\": \"\"", &format!("\"message\": \"{fake_pat}\""));
        write_lf(&customer, &json);
        assert_ok(
            &run_cli(&[
                "sign",
                key_path.to_str().unwrap(),
                customer.to_str().unwrap(),
            ]),
            "sign pat leak",
        );
        assert_err(
            &run_cli(&["check-repo", repo.to_str().unwrap(), &pubkey_hex]),
            "check-repo pat leak",
        );
    }
}
