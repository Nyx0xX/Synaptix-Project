//! Launcher self-update download against a local HTTP server: only a file that matches the
//! signed size and SHA-256 is kept.
use std::io::{Read, Write};
use std::net::TcpListener;

use sha2::{Digest, Sha256};
use synaptix_core::config::remote::LauncherUpdate;
use synaptix_core::self_update::{download, UpdateError};

const EXE: &[u8] = b"MZ pretend this is the new launcher";

fn serve_once(body: &'static [u8]) -> String {
    let listener = TcpListener::bind("127.0.0.1:0").unwrap();
    let url = format!("http://127.0.0.1:{}/SynaptixLauncher.exe", listener.local_addr().unwrap().port());
    std::thread::spawn(move || {
        for mut s in listener.incoming().flatten() {
            let mut raw = Vec::new();
            let mut buf = [0u8; 512];
            while !raw.windows(4).any(|w| w == &[13u8, 10, 13, 10][..]) && raw.len() < 8192 {
                match s.read(&mut buf) {
                    Ok(0) | Err(_) => break,
                    Ok(n) => raw.extend_from_slice(&buf[..n]),
                }
            }
            let _ = write!(s, "HTTP/1.1 200 OK\r\nContent-Length: {}\r\nConnection: close\r\n\r\n", body.len());
            let _ = s.write_all(body);
        }
    });
    url
}

fn offer(url: String, size: u64, sha256: String) -> LauncherUpdate {
    LauncherUpdate { version: "9.9.9".into(), url, size, sha256 }
}

fn sha(bytes: &[u8]) -> String {
    Sha256::digest(bytes).iter().map(|b| format!("{b:02x}")).collect()
}

#[test]
fn a_matching_download_is_written() {
    let dir = tempfile::tempdir().unwrap();
    let dest = dir.path().join("Launcher.exe.new");
    download(&offer(serve_once(EXE), EXE.len() as u64, sha(EXE).to_uppercase()), &dest).unwrap();
    assert_eq!(std::fs::read(&dest).unwrap(), EXE);
}

#[test]
fn a_wrong_hash_or_size_is_rejected_and_nothing_is_written() {
    let dir = tempfile::tempdir().unwrap();
    let dest = dir.path().join("Launcher.exe.new");
    let bad_hash = download(&offer(serve_once(EXE), EXE.len() as u64, sha(b"something else")), &dest);
    assert!(matches!(bad_hash, Err(UpdateError::Mismatch)));
    let bad_size = download(&offer(serve_once(EXE), EXE.len() as u64 + 5, sha(EXE)), &dest);
    assert!(bad_size.is_err());
    assert!(!dest.exists());
}

#[test]
fn an_unreachable_server_is_a_download_error() {
    let dir = tempfile::tempdir().unwrap();
    let dest = dir.path().join("Launcher.exe.new");
    let result = download(&offer("http://127.0.0.1:1/x.exe".into(), 10, "a".repeat(64)), &dest);
    assert!(matches!(result, Err(UpdateError::Download)));
}
