//! Shared test helpers for signed `SynaptixLicense v1` loopback HTTP integration tests.

use std::io::{Read, Write};
use std::net::TcpListener;

use synaptix_license_core::crypto::{generate_seed_hex, sign_bytes, to_canonical_lf_json};
use synaptix_license_core::schema::{
    AuthServerProductConfig, CustomerLicenseV1, CustomerProductsV1, GuardServerProductConfig,
    LauncherProductConfig, LicenseStatus, WebsiteProductConfig,
};
use synaptix_license_core::{DEFAULT_LAUNCHER_GRACE_HOURS, SCHEMA_VERSION};

pub const TEST_CUSTOMER_ID: &str = "rf_alpha";
pub const BASE_NOW: u64 = 1_765_000_000;

pub fn make_customer_license(
    revision: u64,
    status: LicenseStatus,
    expires_at: u64,
    launcher_enabled: bool,
    launcher_message: &str,
) -> CustomerLicenseV1 {
    CustomerLicenseV1 {
        schema: SCHEMA_VERSION,
        customer_id: TEST_CUSTOMER_ID.to_owned(),
        display_name: "RF Alpha".to_owned(),
        status,
        revision,
        generated_at: BASE_NOW,
        expires_at,
        offline_grace_hours: DEFAULT_LAUNCHER_GRACE_HOURS,
        salt: "00112233445566778899aabbccddeeff".to_owned(),
        server_hwid_hashes: vec![],
        products: CustomerProductsV1 {
            launcher: LauncherProductConfig {
                enabled: launcher_enabled,
                message: launcher_message.to_owned(),
            },
            auth_server: AuthServerProductConfig { enabled: true, max_users: 1000 },
            guard_server: GuardServerProductConfig { enabled: true, allowed_mods: vec![] },
            website: WebsiteProductConfig { enabled: true },
        },
    }
}

pub fn sign_license(doc: &CustomerLicenseV1, seed_hex: &str) -> (Vec<u8>, String) {
    let raw = to_canonical_lf_json(doc).expect("canonical json");
    let sig = sign_bytes(&raw, seed_hex).expect("ed25519 sign");
    (raw, sig)
}

pub fn new_keypair() -> (String, String) {
    generate_seed_hex().expect("generate ed25519 keypair")
}

/// Serves `<path>` and `<path>.sig` over loopback HTTP for 2 requests.
pub fn serve_signed_doc(path: &'static str, raw_json: Vec<u8>, sig_hex: String) -> String {
    let sig_path = format!("{path}.sig");
    let sig_bytes = format!("{sig_hex}\n").into_bytes();
    let listener = TcpListener::bind("127.0.0.1:0").expect("bind loopback");
    let base = format!("http://127.0.0.1:{}", listener.local_addr().unwrap().port());

    std::thread::spawn(move || {
        for _ in 0..2 {
            let Ok((mut stream, _)) = listener.accept() else {
                return;
            };
            let mut req = Vec::new();
            let mut buf = [0u8; 1024];
            while !req.windows(4).any(|w| w == b"\r\n\r\n") && req.len() < 16 * 1024 {
                match stream.read(&mut buf) {
                    Ok(0) | Err(_) => break,
                    Ok(n) => req.extend_from_slice(&buf[..n]),
                }
            }
            let head = String::from_utf8_lossy(&req);
            let req_path = head.split_whitespace().nth(1).unwrap_or("/");
            let (status, body): (&str, &[u8]) = if req_path == path {
                ("200 OK", &raw_json)
            } else if req_path == sig_path {
                ("200 OK", &sig_bytes)
            } else {
                ("404 Not Found", b"")
            };
            let _ = write!(
                stream,
                "HTTP/1.1 {status}\r\nContent-Length: {}\r\nConnection: close\r\n\r\n",
                body.len()
            );
            let _ = stream.write_all(body);
        }
    });

    format!("{base}{path}")
}

/// Returns a closed loopback URL that fails immediately to simulate offline mode.
#[allow(dead_code)]
pub fn unreachable_url() -> String {
    let listener = TcpListener::bind("127.0.0.1:0").expect("bind ephemeral");
    let port = listener.local_addr().unwrap().port();
    drop(listener);
    format!("http://127.0.0.1:{port}/v1/customers/{TEST_CUSTOMER_ID}.json")
}
