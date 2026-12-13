//! (File name avoids "patch"/"setup"/"update": Windows treats such 32-bit test exes as installers and demands elevation.)
//! Phase 5 gate: hostile manifest, bad signature, resume, repair, all against a local HTTP server.
use std::collections::HashMap;
use std::io::{Read, Write};
use std::net::TcpListener;
use std::path::Path;
use std::sync::atomic::AtomicBool;
use std::sync::{Arc, Mutex};

use ed25519_dalek::{Signer, SigningKey};
use sha2::{Digest, Sha256};
use synaptix_core::patcher::sync::{sync, Outcome, SyncConfig};

type Routes = HashMap<String, Vec<u8>>;

struct Server {
    base: String,
    requests: Arc<Mutex<Vec<String>>>,
}

/// Serves `routes` with Range support; one thread per connection.
fn serve(routes: Routes) -> Server {
    let listener = TcpListener::bind("127.0.0.1:0").unwrap();
    let base = format!("http://127.0.0.1:{}", listener.local_addr().unwrap().port());
    let requests = Arc::new(Mutex::new(Vec::new()));
    let (routes, log) = (Arc::new(routes), requests.clone());
    std::thread::spawn(move || {
        for stream in listener.incoming().flatten() {
            let (routes, log) = (routes.clone(), log.clone());
            std::thread::spawn(move || handle(stream, &routes, &log));
        }
    });
    Server { base, requests }
}

fn handle(mut s: std::net::TcpStream, routes: &Routes, log: &Mutex<Vec<String>>) {
    // A request can arrive in several TCP segments: read until the blank line ends the header.
    let mut raw = Vec::new();
    let mut buf = [0u8; 1024];
    while !raw.windows(4).any(|w| w == &[13u8, 10, 13, 10][..]) && raw.len() < 16 * 1024 {
        match s.read(&mut buf) {
            Ok(0) | Err(_) => break,
            Ok(n) => raw.extend_from_slice(&buf[..n]),
        }
    }
    let head = String::from_utf8_lossy(&raw).into_owned();
    let path = head.split_whitespace().nth(1).unwrap_or("/").replace("%20", " ");
    let range = head.lines().find_map(|l| l.to_ascii_lowercase().strip_prefix("range: bytes=").map(|r| r.trim_end_matches('-').parse::<usize>().unwrap_or(0)));
    log.lock().unwrap().push(format!("{path} range={range:?}"));
    let Some(body) = routes.get(&path) else {
        let _ = s.write_all(b"HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
        return;
    };
    let (status, slice) = match range {
        Some(from) if from <= body.len() => ("206 Partial Content", &body[from..]),
        _ => ("200 OK", &body[..]),
    };
    let _ = write!(s, "HTTP/1.1 {status}\r\nContent-Length: {}\r\nConnection: close\r\n\r\n", slice.len());
    let _ = s.write_all(slice);
}

fn hex(b: &[u8]) -> String {
    b.iter().map(|x| format!("{x:02x}")).collect()
}

struct Fixture {
    key: SigningKey,
    routes: Routes,
}

impl Fixture {
    fn new(files: &[(&str, &[u8])]) -> Self {
        let mut f = Self { key: SigningKey::from_bytes(&[5; 32]), routes: Routes::new() };
        let entries: Vec<String> = files
            .iter()
            .map(|(p, b)| {
                f.routes.insert(format!("/files/{p}"), b.to_vec());
                format!(r#"{{"path":"{p}","size":{},"sha256":"{}"}}"#, b.len(), hex(&Sha256::digest(b)))
            })
            .collect();
        f.set_manifest(&format!(r#"{{"schema":2,"files":[{}]}}"#, entries.join(",")));
        f
    }

    fn set_manifest(&mut self, json: &str) {
        self.routes.insert("/manifest.json".into(), json.as_bytes().to_vec());
        self.routes.insert("/manifest.json.sig".into(), hex(&self.key.sign(json.as_bytes()).to_bytes()).into_bytes());
    }

    fn pubkey(&self) -> String {
        hex(&self.key.verifying_key().to_bytes())
    }
}

fn run(server: &Server, dir: &Path, key: String) -> Result<Outcome, synaptix_core::patcher::PatchError> {
    let cfg = SyncConfig { base_url: server.base.clone(), game_dir: dir.to_path_buf(), public_key_hex: key };
    sync(&cfg, &AtomicBool::new(false), &|_| {})
}

#[test]
fn downloads_missing_files_and_then_reports_up_to_date() {
    let fx = Fixture::new(&[("Data/a.bin", b"alpha"), ("b file.bin", b"bravo")]);
    let key = fx.pubkey();
    let server = serve(fx.routes);
    let dir = tempfile::tempdir().unwrap();
    assert_eq!(run(&server, dir.path(), key.clone()).unwrap(), Outcome::Updated(2));
    assert_eq!(std::fs::read(dir.path().join("Data/a.bin")).unwrap(), b"alpha");
    assert_eq!(std::fs::read(dir.path().join("b file.bin")).unwrap(), b"bravo");
    assert_eq!(run(&server, dir.path(), key).unwrap(), Outcome::UpToDate);
}

#[test]
fn modified_file_is_repaired() {
    let fx = Fixture::new(&[("x.bin", b"original")]);
    let key = fx.pubkey();
    let server = serve(fx.routes);
    let dir = tempfile::tempdir().unwrap();
    std::fs::write(dir.path().join("x.bin"), b"tampered").unwrap(); // same length, other bytes
    assert_eq!(run(&server, dir.path(), key).unwrap(), Outcome::Updated(1));
    assert_eq!(std::fs::read(dir.path().join("x.bin")).unwrap(), b"original");
}

#[test]
fn interrupted_download_resumes_from_the_part_file() {
    let body = vec![7u8; 100_000];
    let fx = Fixture::new(&[("big.bin", &body)]);
    let key = fx.pubkey();
    let server = serve(fx.routes);
    let dir = tempfile::tempdir().unwrap();
    std::fs::write(dir.path().join("big.bin.part"), &body[..40_000]).unwrap();
    assert_eq!(run(&server, dir.path(), key).unwrap(), Outcome::Updated(1));
    assert_eq!(std::fs::read(dir.path().join("big.bin")).unwrap(), body);
    assert!(!dir.path().join("big.bin.part").exists());
    assert!(server.requests.lock().unwrap().iter().any(|r| r.contains("big.bin") && r.contains("range=Some(40000)")));
}

#[test]
fn hostile_manifest_cannot_write_outside_the_game_directory() {
    let mut fx = Fixture::new(&[]);
    let evil = hex(&Sha256::digest(b"evil"));
    fx.set_manifest(&format!(r#"{{"schema":2,"files":[{{"path":"../escaped.dll","size":4,"sha256":"{evil}"}}]}}"#));
    fx.routes.insert("/files/../escaped.dll".into(), b"evil".to_vec());
    let key = fx.pubkey();
    let server = serve(fx.routes);
    let root = tempfile::tempdir().unwrap();
    let game = root.path().join("game");
    std::fs::create_dir(&game).unwrap();
    let err = run(&server, &game, key).unwrap_err();
    assert_eq!(err.code(), "patch.path");
    assert!(!root.path().join("escaped.dll").exists());
}

#[test]
fn bad_signature_touches_nothing() {
    let fx = Fixture::new(&[("x.bin", b"data")]);
    let wrong_key = hex(&SigningKey::from_bytes(&[9; 32]).verifying_key().to_bytes());
    let server = serve(fx.routes);
    let dir = tempfile::tempdir().unwrap();
    let err = run(&server, dir.path(), wrong_key).unwrap_err();
    assert_eq!(err.code(), "patch.signature");
    assert_eq!(std::fs::read_dir(dir.path()).unwrap().count(), 0);
}

#[test]
fn content_that_does_not_match_the_manifest_is_rejected_and_not_installed() {
    let mut fx = Fixture::new(&[("x.bin", b"expected")]);
    fx.routes.insert("/files/x.bin".into(), b"swapped!".to_vec()); // same size, wrong hash
    let key = fx.pubkey();
    let server = serve(fx.routes);
    let dir = tempfile::tempdir().unwrap();
    let err = run(&server, dir.path(), key).unwrap_err();
    assert_eq!(err.code(), "patch.hash");
    assert!(!dir.path().join("x.bin").exists() && !dir.path().join("x.bin.part").exists());
}
