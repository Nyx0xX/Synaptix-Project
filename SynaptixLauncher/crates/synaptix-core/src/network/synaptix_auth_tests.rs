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
    let err = login("http://auth.example.com", "alice", "secret123", None).unwrap_err();
    assert_eq!(err.code, "auth.invalidUrl");

    let body = r#"{"session_token":"tok","account_serial":42,"billing_type":1,"cash_balance":100,"is_staff":false,"worlds":[{"code":5,"name":"Titan","world_type":0,"open":true,"service":true,"online_users":12},{"code":2,"name":"Nova","world_type":3,"open":true,"service":false,"online_users":3}]}"#;
    let base = serve_once("200 OK", body);
    let sess = login(&base, "alice", "secret123", Some("123456")).unwrap();
    assert_eq!(sess.login.account_serial, 42);
    assert_eq!(sess.worlds.len(), 2);
    assert_eq!(sess.worlds[0].code, 2);
    assert!(!sess.worlds[0].open);
    assert_eq!(sess.worlds[1].code, 5);
    assert!(sess.worlds[1].open);
    assert_eq!(sess.populations, vec![3, 12]);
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
