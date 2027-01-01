//! Offline Synaptix Security Operator CLI (`synaptix-sec-cli`).
//!
//! NEVER ship this binary or any `.key` files to players!
//! Subcommands:
//!   keygen-ed25519  <out_dir> <prefix>
//!   keygen-x25519   <out_dir> <prefix>
//!   sign-manifest   <client_root> <signing_key_hex_file> <kid> <build_id> <out_manifest_json> <file1> [file2 ...]
//!   verify-manifest <client_root> <manifest_json> <sig_file> <kid> <pubkey_hex_file>
//!   decrypt-log     <x25519_secret_hex_file> <in_synlog> [out_txt]
//!   scan-binary     <pe_file> [--allow-pdb]

#![forbid(unsafe_code)]

use std::fs;
use std::path::Path;
use std::process::ExitCode;
use std::time::{SystemTime, UNIX_EPOCH};

mod leak_scan;

use ed25519_dalek::SigningKey;
use leak_scan::scan_file_for_leaks;
use synaptix_shield::integrity::{
    build_manifest, sign_manifest, verify_manifest_and_files, TrustedKeyRing,
};
use synaptix_shield::sealed_log::{decrypt_sealed_log_file, X25519Keypair};
use synaptix_shield::{decode_hex_32, fill_random};
use zeroize::Zeroizing;

fn main() -> ExitCode {
    let args: Vec<String> = std::env::args().collect();
    if args.len() < 2 {
        print_usage();
        return ExitCode::from(2);
    }
    let res = match args[1].as_str() {
        "keygen-ed25519" => cmd_keygen_ed25519(&args[2..]),
        "keygen-x25519" => cmd_keygen_x25519(&args[2..]),
        "sign-manifest" => cmd_sign_manifest(&args[2..]),
        "verify-manifest" => cmd_verify_manifest(&args[2..]),
        "decrypt-log" => cmd_decrypt_log(&args[2..]),
        "scan-binary" => cmd_scan_binary(&args[2..]),
        _ => {
            print_usage();
            Err(format!("unknown subcommand '{}'", args[1]))
        }
    };
    match res {
        Ok(()) => ExitCode::SUCCESS,
        Err(msg) => {
            eprintln!("[ERROR] {msg}");
            ExitCode::FAILURE
        }
    }
}

fn print_usage() {
    eprintln!(
        "synaptix-sec-cli (OFFLINE OPERATOR TOOL — NEVER SHIP TO PLAYERS)\n\
         Usage:\n\
         \tkeygen-ed25519  <out_dir> <prefix>\n\
         \tkeygen-x25519   <out_dir> <prefix>\n\
         \tsign-manifest   <client_root> <sk_hex_file> <kid> <build_id> <out_manifest.json> <rel_file>...\n\
         \tverify-manifest <client_root> <manifest.json> <manifest.sig> <kid> <pk_hex_file>\n\
         \tdecrypt-log     <x25519_sk_hex_file> <in.synlog> [out.txt]\n\
         \tscan-binary     <pe_file> [--allow-pdb]"
    );
}

fn cmd_keygen_ed25519(args: &[String]) -> Result<(), String> {
    if args.len() != 2 {
        return Err("expected: keygen-ed25519 <out_dir> <prefix>".to_string());
    }
    let dir = Path::new(&args[0]);
    let prefix = &args[1];
    fs::create_dir_all(dir).map_err(|e| e.to_string())?;
    let sk_path = dir.join(format!("{prefix}.key"));
    let pk_path = dir.join(format!("{prefix}.pub.hex"));
    if sk_path.exists() {
        return Err(format!("refusing to overwrite existing secret key: {}", sk_path.display()));
    }
    let mut seed = Zeroizing::new([0u8; 32]);
    fill_random(&mut *seed).map_err(|e| e.to_string())?;
    let sk = SigningKey::from_bytes(&seed);
    let pk_hex = hex::encode(sk.verifying_key().to_bytes());
    let sk_hex = Zeroizing::new(hex::encode(*seed));
    fs::write(&sk_path, format!("{}\n", *sk_hex)).map_err(|e| e.to_string())?;
    fs::write(&pk_path, format!("{pk_hex}\n")).map_err(|e| e.to_string())?;
    println!("[OK] Ed25519 pubkey ({}): {pk_hex}", pk_path.display());
    println!("[KEEP SECRET] Ed25519 private key saved to {}", sk_path.display());
    Ok(())
}

fn cmd_keygen_x25519(args: &[String]) -> Result<(), String> {
    if args.len() != 2 {
        return Err("expected: keygen-x25519 <out_dir> <prefix>".to_string());
    }
    let dir = Path::new(&args[0]);
    let prefix = &args[1];
    fs::create_dir_all(dir).map_err(|e| e.to_string())?;
    let sk_path = dir.join(format!("{prefix}.key"));
    let pk_path = dir.join(format!("{prefix}.pub.hex"));
    if sk_path.exists() {
        return Err(format!("refusing to overwrite existing secret key: {}", sk_path.display()));
    }
    let kp = X25519Keypair::generate().map_err(|e| e.to_string())?;
    let pk_hex = hex::encode(kp.public);
    let sk_hex = Zeroizing::new(hex::encode(*kp.secret));
    fs::write(&sk_path, format!("{}\n", *sk_hex)).map_err(|e| e.to_string())?;
    fs::write(&pk_path, format!("{pk_hex}\n")).map_err(|e| e.to_string())?;
    println!("[OK] X25519 log-sealing pubkey ({}): {pk_hex}", pk_path.display());
    println!("[KEEP SECRET] X25519 private key saved to {}", sk_path.display());
    Ok(())
}

fn cmd_sign_manifest(args: &[String]) -> Result<(), String> {
    if args.len() < 6 {
        return Err("expected: sign-manifest <client_root> <sk_hex_file> <kid> <build_id> <out_manifest.json> <rel_file>...".to_string());
    }
    let root = Path::new(&args[0]);
    let sk_hex = Zeroizing::new(fs::read_to_string(&args[1]).map_err(|e| e.to_string())?);
    let seed = Zeroizing::new(decode_hex_32(&sk_hex).map_err(|e| e.to_string())?);
    let sk = SigningKey::from_bytes(&seed);
    let kid = &args[2];
    let build_id = &args[3];
    let out_manifest = Path::new(&args[4]);
    let rel_files: Vec<String> = args[5..].to_vec();
    let now = SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|d| d.as_secs())
        .unwrap_or(0);

    let manifest = build_manifest(root, &rel_files, kid, build_id, now).map_err(|e| e.to_string())?;
    let (canonical, sig_hex) = sign_manifest(&manifest, &sk).map_err(|e| e.to_string())?;
    if let Some(parent) = out_manifest.parent() {
        fs::create_dir_all(parent).map_err(|e| e.to_string())?;
    }
    let sig_path = out_manifest.with_extension("sig");
    fs::write(out_manifest, &canonical).map_err(|e| e.to_string())?;
    fs::write(&sig_path, format!("{sig_hex}\n")).map_err(|e| e.to_string())?;
    println!(
        "[OK] Signed {} files -> {} & {}",
        manifest.files.len(),
        out_manifest.display(),
        sig_path.display()
    );
    Ok(())
}

fn cmd_verify_manifest(args: &[String]) -> Result<(), String> {
    if args.len() != 5 {
        return Err("expected: verify-manifest <client_root> <manifest.json> <manifest.sig> <kid> <pk_hex_file>".to_string());
    }
    let root = Path::new(&args[0]);
    let manifest_bytes = fs::read(&args[1]).map_err(|e| e.to_string())?;
    let sig_hex = fs::read_to_string(&args[2]).map_err(|e| e.to_string())?;
    let kid = &args[3];
    let pk_hex = fs::read_to_string(&args[4]).map_err(|e| e.to_string())?;
    let mut ring = TrustedKeyRing::new();
    ring.insert_hex(kid, &pk_hex).map_err(|e| e.to_string())?;
    let report =
        verify_manifest_and_files(root, &manifest_bytes, &sig_hex, &ring).map_err(|e| e.to_string())?;
    println!(
        "[OK] Verified build='{}' kid='{}' files={} manifest_sha256={}",
        report.build_id,
        report.kid,
        report.verified_files,
        hex::encode(report.manifest_sha256)
    );
    Ok(())
}

fn cmd_decrypt_log(args: &[String]) -> Result<(), String> {
    if args.len() < 2 || args.len() > 3 {
        return Err("expected: decrypt-log <x25519_sk_hex_file> <in.synlog> [out.txt]".to_string());
    }
    let sk_hex = Zeroizing::new(fs::read_to_string(&args[0]).map_err(|e| e.to_string())?);
    let sk = Zeroizing::new(decode_hex_32(&sk_hex).map_err(|e| e.to_string())?);
    let dec = decrypt_sealed_log_file(Path::new(&args[1]), &sk).map_err(|e| e.to_string())?;
    if args.len() == 3 {
        fs::write(&args[2], &dec.plaintext).map_err(|e| e.to_string())?;
        println!(
            "[OK] Decrypted kid={} chunks={} truncated_tail={} bytes={} -> {}",
            dec.key_id,
            dec.intact_chunks,
            dec.truncated_tail,
            dec.plaintext.len(),
            args[2]
        );
    } else {
        print!("{}", String::from_utf8_lossy(&dec.plaintext));
        if dec.truncated_tail {
            eprintln!(
                "[WARN] Tail frame was truncated (crash log); recovered {} intact chunks.",
                dec.intact_chunks
            );
        }
    }
    Ok(())
}

fn cmd_scan_binary(args: &[String]) -> Result<(), String> {
    if args.is_empty() || args.len() > 2 {
        return Err("expected: scan-binary <pe_file> [--allow-pdb]".to_string());
    }
    let allow_pdb = args.get(1).map(|s| s == "--allow-pdb").unwrap_or(false);
    let report = scan_file_for_leaks(Path::new(&args[0]), &[], !allow_pdb)
        .map_err(|e| e.to_string())?;
    if report.is_clean() {
        println!("[OK] Binary clean ({} bytes, 0 leaks): {}", report.file_size, args[0]);
        Ok(())
    } else {
        let json = serde_json::to_string_pretty(&report).unwrap_or_default();
        eprintln!("{json}");
        Err(format!(
            "binary leak scan FAILED: {} finding(s) in {}",
            report.findings.len(),
            args[0]
        ))
    }
}
