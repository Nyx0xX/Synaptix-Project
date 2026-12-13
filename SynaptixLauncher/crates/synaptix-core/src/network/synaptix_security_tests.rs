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

fn capture_once(body: &'static str) -> (String, std::sync::mpsc::Receiver<String>) {
    let listener = TcpListener::bind("127.0.0.1:0").unwrap();
    let base = format!("http://127.0.0.1:{}", listener.local_addr().unwrap().port());
    let (tx, rx) = std::sync::mpsc::channel();
    std::thread::spawn(move || {
        if let Ok((mut s, _)) = listener.accept() {
            let req = read_http_req(&mut s);
            let _ = tx.send(req);
            let _ = write!(
                s,
                "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: {}\r\nConnection: close\r\n\r\n{body}",
                body.len()
            );
        }
    });
    (base, rx)
}

#[test]
fn security_endpoints_forward_totp_code_and_reject_remote_http() {
    assert_eq!(get_profile("http://remote.example", "tok").unwrap_err().code, "auth.invalidUrl");

    let (b1, r1) = capture_once(r#"{"secret":"ABC","otpauth_uri":"otpauth://totp/x"}"#);
    let dto = totp_setup(&b1, "alice", "pass1234", Some("123456")).unwrap();
    assert_eq!(dto.secret, "ABC");
    assert!(r1.recv().unwrap().contains(r#""totp_code":"123456""#));

    let (b2, r2) = capture_once("{}");
    send_email_verify(&b2, "alice", "pass1234", Some("222333")).unwrap();
    assert!(r2.recv().unwrap().contains(r#""totp_code":"222333""#));

    let (b3, r3) = capture_once(r#"{"birth_date":"2000-01-02"}"#);
    assert_eq!(set_birthday(&b3, "alice", "pass1234", "2000-01-02", Some("444555")).unwrap(), "2000-01-02");
    assert!(r3.recv().unwrap().contains(r#""totp_code":"444555""#));
}
