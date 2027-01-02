//! Hardened HTTPS transport for fetching signed license documents and detached `.sig` files.
//!
//! Enforces HTTPS-only URLs (loopback HTTP allowed strictly in debug/test builds),
//! `max_redirects(0)`, a 5-second global timeout, a 256 KiB JSON cap, and a 1024 B `.sig` cap.

use std::time::Duration;

use thiserror::Error;

/// Global HTTP request timeout (connect + TLS + read) in seconds.
pub const FETCH_TIMEOUT_SECS: u64 = 5;

/// Maximum permitted byte size for a signed license JSON document (256 KiB).
pub const MAX_LICENSE_JSON_BYTES: u64 = 256 * 1024;

/// Maximum permitted byte size for a detached `.sig` file (1024 B).
pub const MAX_SIG_BYTES: u64 = 1024;

/// Errors returned while downloading a signed license JSON and its detached signature.
#[derive(Debug, Error)]
pub enum FetchError {
    /// The URL violated the HTTPS-only transport policy.
    #[error("refused disallowed license URL (HTTPS required): {0}")]
    DisallowedUrl(String),

    /// The server attempted an HTTP redirect, which is prohibited (`max_redirects(0)`).
    #[error("HTTP redirects are disallowed for license fetches: {0}")]
    RedirectDisallowed(String),

    /// The server responded with a non-2xx HTTP status code.
    #[error("HTTP {status} fetching {url}")]
    HttpStatus { url: String, status: u16 },

    /// A network or TLS error prevented receiving a response.
    #[error("network error fetching {url}: {message}")]
    Transport { url: String, message: String },

    /// Reading the response body failed or exceeded the configured byte limit.
    #[error("body read failed or exceeded size limit for {url}: {message}")]
    BodyTooLargeOrReadFailed { url: String, message: String },

    /// The detached `.sig` file was not valid UTF-8.
    #[error("detached signature response was not valid UTF-8")]
    InvalidSignatureUtf8,
}

/// Returns `true` when `url` is permitted by the license transport policy.
///
/// - In release builds (`!debug_assertions && !test`): **strictly `https://` only**.
/// - In debug and test builds (`debug_assertions || test`): `https://` plus loopback HTTP
///   (`http://127.0.0.1`, `http://localhost`, `http://[::1]`) with a strict host boundary.
pub fn url_allowed(url: &str) -> bool {
    let trimmed = url.trim();
    let lower = trimmed.to_ascii_lowercase();
    if let Some(rest) = lower.strip_prefix("https://") {
        return !rest.is_empty() && !rest.starts_with('/');
    }

    #[cfg(any(debug_assertions, test))]
    {
        ["http://127.0.0.1", "http://localhost", "http://[::1]"]
            .iter()
            .any(|prefix| {
                lower
                    .strip_prefix(prefix)
                    .is_some_and(|rest| rest.is_empty() || rest.starts_with([':', '/']))
            })
    }

    #[cfg(not(any(debug_assertions, test)))]
    {
        false
    }
}

fn fetch_limited_bytes(url: &str, max_bytes: u64) -> Result<Vec<u8>, FetchError> {
    if !url_allowed(url) {
        return Err(FetchError::DisallowedUrl(url.to_string()));
    }

    #[cfg(windows)]
    let tls_provider = ureq::tls::TlsProvider::NativeTls;
    #[cfg(not(windows))]
    let tls_provider = ureq::tls::TlsProvider::Rustls;

    let tls_config = ureq::tls::TlsConfig::builder()
        .provider(tls_provider)
        .root_certs(ureq::tls::RootCerts::WebPki)
        .build();

    let agent: ureq::Agent = ureq::Agent::config_builder()
        .tls_config(tls_config)
        .timeout_global(Some(Duration::from_secs(FETCH_TIMEOUT_SECS)))
        .max_redirects(0)
        .http_status_as_error(false)
        .build()
        .into();

    let mut response = agent.get(url).call().map_err(|err| match err {
        ureq::Error::TooManyRedirects => FetchError::RedirectDisallowed(url.to_string()),
        other => FetchError::Transport {
            url: url.to_string(),
            message: other.to_string(),
        },
    })?;

    let status = response.status().as_u16();
    if (300..400).contains(&status) {
        return Err(FetchError::RedirectDisallowed(url.to_string()));
    }
    if !(200..300).contains(&status) {
        return Err(FetchError::HttpStatus {
            url: url.to_string(),
            status,
        });
    }

    response
        .body_mut()
        .with_config()
        .limit(max_bytes)
        .read_to_vec()
        .map_err(|err| FetchError::BodyTooLargeOrReadFailed {
            url: url.to_string(),
            message: err.to_string(),
        })
}

/// Downloads the raw bytes of `json_url` (max 256 KiB) and its detached hex signature
/// at `<json_url>.sig` (max 1024 B).
///
/// The returned JSON bytes are untouched so Ed25519 verification runs over exact wire bytes.
pub fn fetch_signed(json_url: &str) -> Result<(Vec<u8>, String), FetchError> {
    let trimmed = json_url.trim();
    if !url_allowed(trimmed) {
        return Err(FetchError::DisallowedUrl(trimmed.to_string()));
    }

    let raw_json = fetch_limited_bytes(trimmed, MAX_LICENSE_JSON_BYTES)?;
    let sig_url = format!("{trimmed}.sig");
    let sig_bytes = fetch_limited_bytes(&sig_url, MAX_SIG_BYTES)?;
    let sig_text = String::from_utf8(sig_bytes).map_err(|_| FetchError::InvalidSignatureUtf8)?;
    Ok((raw_json, sig_text))
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::{Read, Write};
    use std::net::TcpListener;

    fn serve(routes: Vec<(&'static str, &'static str, Vec<u8>)>, requests: usize) -> String {
        let listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let base = format!("http://127.0.0.1:{}", listener.local_addr().unwrap().port());
        std::thread::spawn(move || {
            for _ in 0..requests {
                let Ok((mut stream, _)) = listener.accept() else {
                    return;
                };
                let mut raw = Vec::new();
                let mut buf = [0u8; 1024];
                while !raw.windows(4).any(|w| w == b"\r\n\r\n") && raw.len() < 16 * 1024 {
                    match stream.read(&mut buf) {
                        Ok(0) | Err(_) => break,
                        Ok(n) => raw.extend_from_slice(&buf[..n]),
                    }
                }
                let head = String::from_utf8_lossy(&raw).into_owned();
                let path = head.split_whitespace().nth(1).unwrap_or("/").to_owned();
                let (status, extra_hdr, body) = match routes.iter().find(|(p, _, _)| *p == path) {
                    Some((_, st, b)) => (*st, "", b.clone()),
                    None => ("404 Not Found", "", Vec::new()),
                };
                let _ = write!(
                    stream,
                    "HTTP/1.1 {status}\r\n{extra_hdr}Content-Length: {}\r\nConnection: close\r\n\r\n",
                    body.len()
                );
                let _ = stream.write_all(&body);
            }
        });
        base
    }

    #[test]
    fn url_policy_enforces_https_and_strict_loopback_boundaries() {
        assert!(url_allowed(
            "https://nyx0xx.github.io/synaptix-licenses/v1/studio/licenses.json"
        ));
        assert!(url_allowed("http://127.0.0.1:8080/v1/studio/licenses.json"));
        assert!(url_allowed("http://localhost:9000/test.json"));
        assert!(url_allowed("http://[::1]:8080/test.json"));

        assert!(!url_allowed("http://example.com/v1/studio/licenses.json"));
        assert!(!url_allowed("http://127.0.0.1.evil.com/test.json"));
        assert!(!url_allowed("http://localhost.evil.com/test.json"));
        assert!(!url_allowed("ftp://127.0.0.1/test.json"));
        assert!(!url_allowed("https://"));
    }

    #[test]
    fn fetch_signed_downloads_exact_json_and_sig() {
        let base = serve(
            vec![
                ("/licenses.json", "200 OK", b"{\"schema\":1}\n".to_vec()),
                ("/licenses.json.sig", "200 OK", b"deadbeef\n".to_vec()),
            ],
            2,
        );
        let (json, sig) = fetch_signed(&format!("{base}/licenses.json")).unwrap();
        assert_eq!(json, b"{\"schema\":1}\n");
        assert_eq!(sig.trim(), "deadbeef");
    }

    #[test]
    fn fetch_signed_rejects_non_https_remote_urls() {
        let err = fetch_signed("http://example.com/licenses.json").unwrap_err();
        assert!(matches!(err, FetchError::DisallowedUrl(_)));
    }

    #[test]
    fn fetch_signed_rejects_redirects() {
        let listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let base = format!("http://127.0.0.1:{}", listener.local_addr().unwrap().port());
        std::thread::spawn(move || {
            if let Ok((mut stream, _)) = listener.accept() {
                let mut buf = [0u8; 1024];
                let _ = stream.read(&mut buf);
                let _ = write!(
                    stream,
                    "HTTP/1.1 302 Found\r\nLocation: https://evil.example/x.json\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"
                );
            }
        });

        let err = fetch_signed(&format!("{base}/licenses.json")).unwrap_err();
        assert!(matches!(err, FetchError::RedirectDisallowed(_)));
    }

    #[test]
    fn fetch_signed_rejects_oversize_json_and_oversize_sig() {
        let big_json = vec![b' '; (MAX_LICENSE_JSON_BYTES as usize) + 64];
        let base_json = serve(vec![("/big.json", "200 OK", big_json)], 1);
        let err_json = fetch_signed(&format!("{base_json}/big.json")).unwrap_err();
        assert!(matches!(err_json, FetchError::BodyTooLargeOrReadFailed { .. }));

        let big_sig = vec![b'a'; (MAX_SIG_BYTES as usize) + 32];
        let base_sig = serve(
            vec![
                ("/ok.json", "200 OK", b"{}".to_vec()),
                ("/ok.json.sig", "200 OK", big_sig),
            ],
            2,
        );
        let err_sig = fetch_signed(&format!("{base_sig}/ok.json")).unwrap_err();
        assert!(matches!(err_sig, FetchError::BodyTooLargeOrReadFailed { .. }));
    }
}
