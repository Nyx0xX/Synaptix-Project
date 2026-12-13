//! Password recovery & email verification HTTP/JSON client for `Synaptix-AuthServer`.
use serde::Serialize;

use super::synaptix_account::post_json_bytes;
use super::synaptix_auth::SynaptixAuthError;

#[derive(Serialize)]
struct ForgotPasswordReq<'a> {
    identifier: &'a str,
    #[serde(skip_serializing_if = "Option::is_none")]
    birth_date: Option<&'a str>,
}

#[derive(Serialize)]
struct ResetPasswordReq<'a> {
    account_id: &'a str,
    code: &'a str,
    new_password: &'a str,
}

#[derive(Serialize)]
struct VerifyEmailReq<'a> {
    account_id: &'a str,
    code: &'a str,
}

pub fn forgot_password(
    api_url: &str,
    identifier: &str,
    birth_date: Option<&str>,
) -> Result<(), SynaptixAuthError> {
    let base = api_url.trim().trim_end_matches('/');
    let url = format!("{base}/api/v1/client/forgot-password");
    let clean_birth = birth_date.map(str::trim).filter(|s| !s.is_empty());
    post_json_bytes(
        &url,
        None,
        &ForgotPasswordReq {
            identifier: identifier.trim(),
            birth_date: clean_birth,
        },
        64 * 1024,
    )?;
    Ok(())
}

pub fn reset_password(
    api_url: &str,
    account_id: &str,
    code: &str,
    new_password: &str,
) -> Result<(), SynaptixAuthError> {
    let base = api_url.trim().trim_end_matches('/');
    let url = format!("{base}/api/v1/client/reset-password");
    post_json_bytes(
        &url,
        None,
        &ResetPasswordReq {
            account_id: account_id.trim(),
            code: code.trim(),
            new_password,
        },
        64 * 1024,
    )?;
    Ok(())
}

pub fn verify_email(
    api_url: &str,
    account_id: &str,
    code: &str,
) -> Result<(), SynaptixAuthError> {
    let base = api_url.trim().trim_end_matches('/');
    let url = format!("{base}/api/v1/client/email/verify");
    post_json_bytes(
        &url,
        None,
        &VerifyEmailReq {
            account_id: account_id.trim(),
            code: code.trim(),
        },
        64 * 1024,
    )?;
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::{Read, Write};
    use std::net::TcpListener;

    #[test]
    fn recovery_rejects_remote_http_and_forwards_trimmed_fields() {
        assert_eq!(forgot_password("http://remote.example", "alice", None).unwrap_err().code, "auth.invalidUrl");

        let listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let base = format!("http://127.0.0.1:{}", listener.local_addr().unwrap().port());
        let (tx, rx) = std::sync::mpsc::channel();
        std::thread::spawn(move || {
            if let Ok((mut s, _)) = listener.accept() {
                let mut raw = Vec::new();
                let mut buf = [0u8; 1024];
                while !raw.windows(4).any(|w| w == b"\r\n\r\n") && raw.len() < 16 * 1024 {
                    let Ok(n) = s.read(&mut buf) else { break };
                    if n == 0 { break; }
                    raw.extend_from_slice(&buf[..n]);
                }
                if let Some(end) = raw.windows(4).position(|w| w == b"\r\n\r\n").map(|p| p + 4) {
                    let cl = String::from_utf8_lossy(&raw[..end]).lines()
                        .find_map(|l| l.split_once(':').filter(|(k, _)| k.eq_ignore_ascii_case("content-length")).and_then(|(_, v)| v.trim().parse::<usize>().ok()))
                        .unwrap_or(0);
                    while raw.len() < end + cl {
                        let Ok(n) = s.read(&mut buf) else { break };
                        if n == 0 { break; }
                        raw.extend_from_slice(&buf[..n]);
                    }
                }
                let _ = tx.send(String::from_utf8_lossy(&raw).into_owned());
                let _ = write!(s, "HTTP/1.1 200 OK\r\nContent-Length: 2\r\nConnection: close\r\n\r\n{{}}");
            }
        });
        verify_email(&base, " alice ", " 123456 ").unwrap();
        let req = rx.recv().unwrap();
        assert!(req.contains(r#""account_id":"alice""#));
        assert!(req.contains(r#""code":"123456""#));
    }
}
