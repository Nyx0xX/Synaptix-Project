use super::*;
use std::io::{Read, Write};
use std::net::TcpListener;

fn read_http_req(s: &mut std::net::TcpStream) -> String {
    let mut raw = Vec::new();
    let mut buf = [0u8; 1024];
    let mut hdr_end = None;
    while raw.len() < 16 * 1024 {
        let Ok(n) = s.read(&mut buf) else { break };
        if n == 0 {
            break;
        }
        raw.extend_from_slice(&buf[..n]);
        if let Some(pos) = raw.windows(4).position(|w| w == b"\r\n\r\n") {
            hdr_end = Some(pos + 4);
            break;
        }
    }
    if let Some(end) = hdr_end {
        let hdr = String::from_utf8_lossy(&raw[..end]);
        let cl = hdr
            .lines()
            .find_map(|l| l.split_once(':').filter(|(k, _)| k.eq_ignore_ascii_case("content-length")).and_then(|(_, v)| v.trim().parse::<usize>().ok()))
            .unwrap_or(0);
        while raw.len() < end + cl {
            let Ok(n) = s.read(&mut buf) else { break };
            if n == 0 {
                break;
            }
            raw.extend_from_slice(&buf[..n]);
        }
    }
    String::from_utf8_lossy(&raw).into_owned()
}

fn serve_once(status: &str, body: &'static str) -> String {
    let listener = TcpListener::bind("127.0.0.1:0").unwrap();
    let base = format!("http://127.0.0.1:{}", listener.local_addr().unwrap().port());
    let status = status.to_owned();
    std::thread::spawn(move || {
        if let Ok((mut s, _)) = listener.accept() {
            let _ = read_http_req(&mut s);
            let _ = write!(
                s,
                "HTTP/1.1 {status}\r\nContent-Type: application/json\r\nContent-Length: {}\r\nConnection: close\r\n\r\n{body}",
                body.len()
            );
        }
    });
    base
}

#[test]
fn login_preserves_world_codes_and_rejects_non_https_remote() {
    let err = login("http://auth.example.com", "alice", "secret123", None, None).unwrap_err();
    assert_eq!(err.code, "auth.invalidUrl");

    let body = r#"{"session_token":"tok","account_serial":42,"billing_type":1,"cash_balance":100,"is_staff":false,"worlds":[{"code":5,"name":"Titan","world_type":0,"open":true,"service":true,"online_users":12},{"code":2,"name":"Nova","world_type":3,"open":true,"service":false,"online_users":3}]}"#;
    let base = serve_once("200 OK", body);
    let hwid = "a".repeat(64);
    let sess = login(&base, "alice", "secret123", Some("123456"), Some(&hwid)).unwrap();
    assert_eq!(sess.login.account_serial, 42);
    assert_eq!(sess.worlds.len(), 2);
    assert_eq!(sess.worlds[0].code, 2);
    assert!(!sess.worlds[0].open);
    assert_eq!(sess.worlds[1].code, 5);
    assert!(sess.worlds[1].open);
    assert_eq!(sess.populations, vec![3, 12]);
}

#[test]
fn login_serializes_client_hwid_hash_only_when_present() {
    let listener = TcpListener::bind("127.0.0.1:0").unwrap();
    let base = format!("http://127.0.0.1:{}", listener.local_addr().unwrap().port());
    let (tx, rx) = std::sync::mpsc::channel();
    std::thread::spawn(move || {
        let body = r#"{"session_token":"tok","account_serial":7,"billing_type":1,"cash_balance":0,"is_staff":false,"worlds":[]}"#;
        for _ in 0..2 {
            if let Ok((mut s, _)) = listener.accept() {
                let req = read_http_req(&mut s);
                let _ = tx.send(req);
                let _ = write!(
                    s,
                    "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: {}\r\nConnection: close\r\n\r\n{body}",
                    body.len()
                );
            }
        }
    });

    let hwid = "0123456789abcdef".repeat(4);
    login(&base, "alice", "secret123", None, Some(&hwid)).unwrap();
    let req1 = rx.recv().unwrap();
    assert!(req1.contains(&format!(r#""client_hwid_hash":"{hwid}""#)));

    login(&base, "alice", "secret123", None, Some("   ")).unwrap();
    let req2 = rx.recv().unwrap();
    assert!(!req2.contains("client_hwid_hash"));
}

#[test]
fn enter_world_rejects_redirects() {
    let listener = TcpListener::bind("127.0.0.1:0").unwrap();
    let base = format!("http://127.0.0.1:{}", listener.local_addr().unwrap().port());
    std::thread::spawn(move || {
        if let Ok((mut s, _)) = listener.accept() {
            let _ = read_http_req(&mut s);
            let _ = write!(s, "HTTP/1.1 302 Found\r\nLocation: http://evil.example/\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
        }
    });
    assert!(enter_world(&base, "tok", 1).is_err());
}
