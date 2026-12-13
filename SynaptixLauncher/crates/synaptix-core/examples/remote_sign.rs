//! Key and signature tool for the signed remote config (owner-side, not shipped).
//!   cargo run -p synaptix-core --example remote_sign -- keygen <secret-file>
//!   cargo run -p synaptix-core --example remote_sign -- sign <secret-file> <json-file>
//!   cargo run -p synaptix-core --example remote_sign -- verify <public-key-hex> <json-file>
//!   cargo run -p synaptix-core --example remote_sign -- check-manifest <manifest.json>
//! `keygen` writes the secret seed (hex) and prints the public key (hex) for
//! `src-tauri/remote_pubkey.hex`. `sign` writes `<json-file>.sig`. Keep the secret file offline.
use ed25519_dalek::{Signer, SigningKey};

fn hex(bytes: &[u8]) -> String {
    bytes.iter().map(|b| format!("{b:02x}")).collect()
}

fn unhex32(text: &str) -> Option<[u8; 32]> {
    let t = text.trim();
    if t.len() != 64 {
        return None;
    }
    let mut out = [0u8; 32];
    for (i, byte) in out.iter_mut().enumerate() {
        *byte = u8::from_str_radix(t.get(i * 2..i * 2 + 2)?, 16).ok()?;
    }
    Some(out)
}

fn main() {
    let args: Vec<String> = std::env::args().skip(1).collect();
    match args.iter().map(String::as_str).collect::<Vec<_>>().as_slice() {
        ["keygen", secret_file] => {
            if std::path::Path::new(secret_file).exists() {
                return eprintln!("refusing to overwrite {secret_file}");
            }
            let mut seed = [0u8; 32];
            getrandom::fill(&mut seed).expect("no OS randomness");
            std::fs::write(secret_file, hex(&seed)).expect("cannot write the secret file");
            println!("public key: {}", hex(&SigningKey::from_bytes(&seed).verifying_key().to_bytes()));
        }
        ["sign", secret_file, json_file] => {
            let seed = unhex32(&std::fs::read_to_string(secret_file).expect("cannot read the secret file")).expect("secret file is not 64 hex characters");
            let json = std::fs::read(json_file).expect("cannot read the json file");
            let sig = SigningKey::from_bytes(&seed).sign(&json);
            std::fs::write(format!("{json_file}.sig"), hex(&sig.to_bytes())).expect("cannot write the signature");
            println!("wrote {json_file}.sig");
        }
        ["verify", public_key, json_file] => {
            let json = std::fs::read(json_file).expect("cannot read the json file");
            let sig = std::fs::read_to_string(format!("{json_file}.sig")).expect("cannot read the .sig file");
            match synaptix_core::patcher::signature::verify_hex(&json, sig.trim(), public_key) {
                Ok(()) => println!("signature ok"),
                Err(e) => {
                    eprintln!("signature rejected: {e}");
                    std::process::exit(1);
                }
            }
        }
        ["check-manifest", file] => {
            let bytes = std::fs::read(file).expect("cannot read the manifest");
            match synaptix_core::patcher::manifest::parse(&bytes, false) {
                Ok(m) => println!("manifest ok: {} file(s)", m.entries.len()),
                Err(e) => {
                    eprintln!("manifest rejected: {e}");
                    std::process::exit(1);
                }
            }
        }
        _ => eprintln!("usage: remote_sign keygen <secret-file> | sign <secret-file> <json-file> | verify <public-key-hex> <json-file> | check-manifest <file>"),
    }
}
