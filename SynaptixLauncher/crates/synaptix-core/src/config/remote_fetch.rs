//! Downloads for remote config and the race-online counts. Blocking (call from a worker
//! thread), 5 s budget, small size caps. Trust comes from the signature, not from TLS alone.
use std::time::Duration;

const TIMEOUT: Duration = Duration::from_secs(5);
const MAX_CONFIG_BYTES: u64 = 256 * 1024;
const MAX_STATUS_BYTES: u64 = 16 * 1024;
const FILE_TIMEOUT: Duration = Duration::from_secs(120);

/// HTTPS only, except loopback HTTP so a local test server can be used during development.
pub fn url_allowed(url: &str) -> bool {
    let lower = url.to_ascii_lowercase();
    if lower.starts_with("https://") {
        return true;
    }
    ["http://127.0.0.1", "http://localhost", "http://[::1]"]
        .iter()
        .any(|p| lower.strip_prefix(p).is_some_and(|rest| rest.is_empty() || rest.starts_with([':', '/'])))
}

fn get(url: &str, limit: u64) -> Option<Vec<u8>> {
    let agent: ureq::Agent = ureq::Agent::config_builder()
        .ip_family(ureq::config::IpFamily::Ipv4Only)
        .timeout_global(Some(TIMEOUT))
        .max_redirects(0)
        .build()
        .into();
    let mut response = agent.get(url).call().ok()?;
    if !response.status().is_success() {
        return None;
    }
    response.body_mut().with_config().limit(limit).read_to_vec().ok()
}

/// The config JSON and its detached hex signature (`<url>.sig`). `None` on any failure.
pub fn fetch_signed(url: &str) -> Option<(Vec<u8>, String)> {
    if !url_allowed(url) {
        log::warn!("[Remote] refusing non-HTTPS url");
        return None;
    }
    let json = get(url, MAX_CONFIG_BYTES)?;
    let sig = String::from_utf8(get(&format!("{url}.sig"), 1024)?).ok()?;
    Some((json, sig))
}

/// Any HTTPS (or loopback HTTP) body up to `limit` bytes; `None` on failure or a refused URL.
pub fn fetch_limited(url: &str, limit: u64) -> Option<Vec<u8>> {
    if !url_allowed(url) {
        log::warn!("[Fetch] refusing non-HTTPS url");
        return None;
    }
    get(url, limit)
}

/// A file download (launcher update): same URL rule, a long timeout, at most `limit` bytes.
pub fn fetch_file(url: &str, limit: u64) -> Option<Vec<u8>> {
    if !url_allowed(url) {
        log::warn!("[Fetch] refusing non-HTTPS url");
        return None;
    }
    let agent: ureq::Agent = ureq::Agent::config_builder()
        .ip_family(ureq::config::IpFamily::Ipv4Only)
        .timeout_global(Some(FILE_TIMEOUT))
        .max_redirects(0)
        .build()
        .into();
    let mut response = agent.get(url).call().ok()?;
    if !response.status().is_success() {
        return None;
    }
    response.body_mut().with_config().limit(limit).read_to_vec().ok()
}

/// Plain text body for the race-online counts (decorative data, parsed defensively).
pub fn fetch_status_text(url: &str) -> Option<String> {
    if !url_allowed(url) {
        return None;
    }
    String::from_utf8(get(url, MAX_STATUS_BYTES)?).ok()
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::{Read, Write};
    use std::net::TcpListener;

    /// One-shot-per-request HTTP server answering `routes` (path -> body); 404 otherwise.
    fn serve(routes: Vec<(&'static str, Vec<u8>)>, requests: usize) -> String {
        let listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let base = format!("http://127.0.0.1:{}", listener.local_addr().unwrap().port());
        std::thread::spawn(move || {
            for _ in 0..requests {
                let Ok((mut s, _)) = listener.accept() else { return };
                let mut raw = Vec::new();
                let mut buf = [0u8; 1024];
                while !raw.windows(4).any(|w| w == &[13u8, 10, 13, 10][..]) && raw.len() < 16 * 1024 {
                    match s.read(&mut buf) {
                        Ok(0) | Err(_) => break,
                        Ok(n) => raw.extend_from_slice(&buf[..n]),
                    }
                }
                let head = String::from_utf8_lossy(&raw).into_owned();
                let path = head.split_whitespace().nth(1).unwrap_or("/").to_owned();
                let (status, body) = match routes.iter().find(|(p, _)| *p == path) {
                    Some((_, b)) => ("200 OK", b.clone()),
                    None => ("404 Not Found", Vec::new()),
                };
                let _ = write!(s, "HTTP/1.1 {status}\r\nContent-Length: {}\r\nConnection: close\r\n\r\n", body.len());
                let _ = s.write_all(&body);
            }
        });
        base
    }

    #[test]
    fn url_policy_is_https_or_loopback_http() {
        assert!(url_allowed("https://cdn.example.com/remote.json"));
        assert!(url_allowed("http://127.0.0.1:8080/remote.json"));
        assert!(url_allowed("http://localhost/x"));
        assert!(!url_allowed("http://example.com/remote.json"));
        assert!(!url_allowed("http://127.0.0.1.evil.com/x"));
        assert!(!url_allowed("ftp://127.0.0.1/x"));
    }

    #[test]
    fn fetches_config_and_signature() {
        let base = serve(vec![("/remote.json", b"{\"a\":1}".to_vec()), ("/remote.json.sig", b"abcd\n".to_vec())], 2);
        let (json, sig) = fetch_signed(&format!("{base}/remote.json")).unwrap();
        assert_eq!((json.as_slice(), sig.trim()), (&b"{\"a\":1}"[..], "abcd"));
    }

    #[test]
    fn missing_signature_or_config_gives_none() {
        let base = serve(vec![("/remote.json", b"{}".to_vec())], 3);
        assert!(fetch_signed(&format!("{base}/remote.json")).is_none());
        assert!(fetch_signed(&format!("{base}/nope.json")).is_none());
    }

    #[test]
    fn oversize_body_is_refused() {
        let base = serve(vec![("/big", vec![b'x'; 20 * 1024])], 1);
        assert!(fetch_status_text(&format!("{base}/big")).is_none());
    }

    #[test]
    fn status_text_refuses_non_https_remote_and_redirects() {
        assert!(fetch_status_text("http://example.com/online.txt").is_none());
        let listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let base = format!("http://127.0.0.1:{}", listener.local_addr().unwrap().port());
        std::thread::spawn(move || {
            if let Ok((mut s, _)) = listener.accept() {
                let mut buf = [0u8; 1024];
                let _ = s.read(&mut buf);
                let _ = write!(s, "HTTP/1.1 302 Found\r\nLocation: http://evil.example/\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
            }
        });
        assert!(fetch_limited(&format!("{base}/x"), 1024).is_none());
    }
}
