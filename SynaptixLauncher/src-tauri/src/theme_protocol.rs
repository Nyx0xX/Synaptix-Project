//! `theme://localhost/<id>/<path>` (`http://theme.localhost/...` on Windows).
//! Serves only files of packs that passed validation, resolved through `resolve_file`,
//! so relative `url()` in pack CSS keeps working and nothing outside `themes/` is reachable.
use synaptix_core::theme::resolve_file;
use tauri::http::{header, Response, StatusCode};
use tauri::{Manager, UriSchemeContext, Wry};

use crate::app_state::AppState;

pub fn handle(ctx: UriSchemeContext<'_, Wry>, request: tauri::http::Request<Vec<u8>>) -> Response<Vec<u8>> {
    let state = ctx.app_handle().state::<AppState>();
    let path = percent_decode(request.uri().path().trim_start_matches('/'));
    let Some((id, rel)) = path.split_once('/') else { return status(StatusCode::NOT_FOUND) };
    if !state.is_served(id) {
        return status(StatusCode::FORBIDDEN);
    }
    let Ok(file) = resolve_file(&state.themes_dir, id, rel) else { return status(StatusCode::NOT_FOUND) };
    match std::fs::read(&file) {
        Ok(bytes) => {
            let total = bytes.len() as u64;
            let range = request.headers().get(header::RANGE).and_then(|v| v.to_str().ok()).and_then(|v| parse_range(v, total));
            let mut builder = Response::builder()
                .header(header::CONTENT_TYPE, mime(rel))
                .header(header::ACCEPT_RANGES, "bytes")
                .header(header::ACCESS_CONTROL_ALLOW_ORIGIN, "*")
                .header(header::CACHE_CONTROL, "no-cache");
            let body = match range {
                // Audio needs ranges to seek and loop; everything else is served whole.
                Some((from, to)) => {
                    builder = builder.status(StatusCode::PARTIAL_CONTENT).header(header::CONTENT_RANGE, format!("bytes {from}-{to}/{total}"));
                    bytes[from as usize..=to as usize].to_vec()
                }
                None => bytes,
            };
            builder.body(body).unwrap_or_else(|_| status(StatusCode::INTERNAL_SERVER_ERROR))
        }
        Err(_) => status(StatusCode::NOT_FOUND),
    }
}

/// `bytes=a-b`, `bytes=a-` or `bytes=-n` against a body of `total` bytes, as inclusive offsets.
/// Anything else (several ranges, out of bounds) is ignored and the whole file is served.
fn parse_range(header: &str, total: u64) -> Option<(u64, u64)> {
    let spec = header.strip_prefix("bytes=")?;
    if total == 0 || spec.contains(',') {
        return None;
    }
    let (a, b) = spec.split_once('-')?;
    let (from, to) = match (a.trim(), b.trim()) {
        ("", n) => (total.checked_sub(n.parse().ok()?)?, total - 1),
        (a, "") => (a.parse().ok()?, total - 1),
        (a, b) => (a.parse().ok()?, b.parse::<u64>().ok()?.min(total - 1)),
    };
    (from <= to && to < total).then_some((from, to))
}

fn status(code: StatusCode) -> Response<Vec<u8>> {
    Response::builder().status(code).body(Vec::new()).expect("static response")
}

fn mime(rel: &str) -> &'static str {
    match rel.rsplit('.').next().map(str::to_ascii_lowercase).as_deref() {
        Some("css") => "text/css",
        Some("json") => "application/json",
        Some("woff2") => "font/woff2",
        Some("png") => "image/png",
        Some("jpg") => "image/jpeg",
        Some("webp") => "image/webp",
        Some("svg") => "image/svg+xml",
        Some("ogg") => "audio/ogg",
        Some("mp3") => "audio/mpeg",
        Some("wav") => "audio/wav",
        Some("webm") => "video/webm",
        _ => "application/octet-stream",
    }
}

fn percent_decode(s: &str) -> String {
    let b = s.as_bytes();
    let (mut out, mut i) = (Vec::with_capacity(b.len()), 0);
    while i < b.len() {
        let hex = |c: u8| (c as char).to_digit(16);
        match (b[i], b.get(i + 1).and_then(|c| hex(*c)), b.get(i + 2).and_then(|c| hex(*c))) {
            (b'%', Some(h), Some(l)) => {
                out.push((h * 16 + l) as u8);
                i += 3;
            }
            (c, _, _) => {
                out.push(c);
                i += 1;
            }
        }
    }
    String::from_utf8_lossy(&out).into_owned()
}

#[cfg(test)]
mod tests {
    use super::parse_range;

    #[test]
    fn ranges_are_clamped_and_bad_ones_ignored() {
        assert_eq!(parse_range("bytes=0-99", 1000), Some((0, 99)));
        assert_eq!(parse_range("bytes=900-", 1000), Some((900, 999)));
        assert_eq!(parse_range("bytes=-100", 1000), Some((900, 999)));
        assert_eq!(parse_range("bytes=500-5000", 1000), Some((500, 999)));
        assert_eq!(parse_range("bytes=2000-", 1000), None);
        assert_eq!(parse_range("bytes=0-1,5-6", 1000), None);
        assert_eq!(parse_range("items=0-1", 1000), None);
        assert_eq!(parse_range("bytes=0-", 0), None);
    }
}
