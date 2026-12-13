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

fn capture_post_once(status: &str, body: &'static str) -> (String, std::sync::mpsc::Receiver<String>) {
    let listener = TcpListener::bind("127.0.0.1:0").unwrap();
    let base = format!("http://127.0.0.1:{}", listener.local_addr().unwrap().port());
    let (tx, rx) = std::sync::mpsc::channel();
    let status = status.to_owned();
    std::thread::spawn(move || {
        if let Ok((mut s, _)) = listener.accept() {
            let req = read_http_req(&mut s);
            let _ = tx.send(req);
            let _ = write!(
                s,
                "HTTP/1.1 {status}\r\nContent-Type: application/json\r\nContent-Length: {}\r\nConnection: close\r\n\r\n{body}",
                body.len()
            );
        }
    });
    (base, rx)
}

#[test]
fn change_password_and_reset_pin_send_optional_totp_code() {
    let (base, rx) = capture_post_once("200 OK", "{}");
    change_password(&base, "alice", "oldpass12", "newpass12", Some("654321")).unwrap();
    let req = rx.recv().unwrap();
    assert!(req.contains(r#""totp_code":"654321""#), "{req}");

    let (base2, rx2) = capture_post_once("200 OK", "{}");
    reset_game_pin(&base2, "alice", "secret123", Some("112233")).unwrap();
    let req2 = rx2.recv().unwrap();
    assert!(req2.contains(r#""totp_code":"112233""#), "{req2}");
}

#[test]
fn rejects_non_https_remote_url_and_parses_api_error() {
    let err = register_account("http://evil.example", "alice", "secret123", None, None).unwrap_err();
    assert_eq!(err.code, "auth.invalidUrl");

    let (base, _) = capture_post_once("401 Unauthorized", r#"{"code":"auth.totp_required","message":"2FA required"}"#);
    let err = reset_game_pin(&base, "alice", "secret123", None).unwrap_err();
    assert_eq!(err.code, "auth.totp_required");
}
