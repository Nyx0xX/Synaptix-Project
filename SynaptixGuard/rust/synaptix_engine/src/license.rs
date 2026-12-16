//! Zero-panic C-ABI license verification and canonical HWID FFI for SynaptixGuard (`SynaptixLicense v1`).
//!
//! All non-test code in this module strictly forbids panics (`.unwrap()`, `.expect()`,
//! `panic!()`, `unreachable!()`, and unchecked slice indexing) because `synaptix_engine`
//! compiles with `panic = "abort"` in Release builds.

use core::ffi::{c_char, CStr};

use synaptix_license_core::{
    default_customer_license_url, get_canonical_hwid, is_valid_customer_id, mask_hwid,
    verify_customer_bytes_at, verify_customer_online, CustomerVerifyResult, SignedCache,
    VerifyOutcome, DEFAULT_SERVER_GRACE_HOURS,
};

use crate::abi::{
    SynaptixLicenseRequest, SynaptixLicenseResult, SYNAPTIX_LICENSE_ABI_VERSION,
    SYNAPTIX_LICENSE_OUTCOME_EXPIRED, SYNAPTIX_LICENSE_OUTCOME_HWID_MISMATCH,
    SYNAPTIX_LICENSE_OUTCOME_INVALID_ARGUMENT, SYNAPTIX_LICENSE_OUTCOME_INVALID_KEY,
    SYNAPTIX_LICENSE_OUTCOME_REVOKED, SYNAPTIX_LICENSE_OUTCOME_ROLLBACK_DETECTED,
    SYNAPTIX_LICENSE_OUTCOME_SCHEMA_UNSUPPORTED, SYNAPTIX_LICENSE_OUTCOME_SIGNATURE_INVALID,
    SYNAPTIX_LICENSE_OUTCOME_SUSPENDED, SYNAPTIX_LICENSE_OUTCOME_UNREACHABLE_NO_CACHE,
    SYNAPTIX_LICENSE_OUTCOME_VALID, SYNAPTIX_LICENSE_OUTCOME_VALID_CACHED,
};

/// Official embedded Ed25519 verifying key (64 lowercase hex characters) for `SynaptixLicense v1`.
pub const OFFICIAL_PUBKEY_HEX: &str =
    "fe685eef61ab7fe6e072cbb5e5d0710bea4e89df3915c39f062375c13ee7a501";

/// Default file stem used for signed offline cache artifacts (`guard-license.{json,sig,meta,rev}`).
pub const DEFAULT_CACHE_STEM: &str = "guard-license";

#[inline]
pub(crate) fn outcome_to_code(outcome: VerifyOutcome) -> u32 {
    match outcome {
        VerifyOutcome::Valid => SYNAPTIX_LICENSE_OUTCOME_VALID,
        VerifyOutcome::ValidCached => SYNAPTIX_LICENSE_OUTCOME_VALID_CACHED,
        VerifyOutcome::Expired => SYNAPTIX_LICENSE_OUTCOME_EXPIRED,
        VerifyOutcome::Revoked => SYNAPTIX_LICENSE_OUTCOME_REVOKED,
        VerifyOutcome::Suspended => SYNAPTIX_LICENSE_OUTCOME_SUSPENDED,
        VerifyOutcome::HwidMismatch => SYNAPTIX_LICENSE_OUTCOME_HWID_MISMATCH,
        VerifyOutcome::InvalidKey => SYNAPTIX_LICENSE_OUTCOME_INVALID_KEY,
        VerifyOutcome::SignatureInvalid => SYNAPTIX_LICENSE_OUTCOME_SIGNATURE_INVALID,
        VerifyOutcome::RollbackDetected => SYNAPTIX_LICENSE_OUTCOME_ROLLBACK_DETECTED,
        VerifyOutcome::SchemaUnsupported => SYNAPTIX_LICENSE_OUTCOME_SCHEMA_UNSUPPORTED,
        VerifyOutcome::UnreachableNoCache => SYNAPTIX_LICENSE_OUTCOME_UNREACHABLE_NO_CACHE,
    }
}

/// Truncates `text` to at most `max_bytes` on a valid UTF-8 character boundary.
fn truncate_utf8_to_fit(text: &str, max_bytes: usize) -> &str {
    let clean = text.split('\0').next().unwrap_or("");
    if clean.len() <= max_bytes {
        return clean;
    }
    let mut end = max_bytes;
    while end > 0 && !clean.is_char_boundary(end) {
        end -= 1;
    }
    clean.get(..end).unwrap_or("")
}

/// Writes `text` into a fixed-size C buffer, truncating cleanly on UTF-8 char boundaries
/// and always NUL-terminating when `!dst.is_empty()`.
fn write_c_utf8_truncated(dst: &mut [c_char], text: &str) {
    if dst.is_empty() {
        return;
    }
    dst.fill(0);
    let max_bytes = dst.len().saturating_sub(1);
    let safe = truncate_utf8_to_fit(text, max_bytes);
    for (slot, &b) in dst.iter_mut().zip(safe.as_bytes().iter()) {
        *slot = b as c_char;
    }
}

/// Serializes `mods` as `'\n'`-separated UTF-8 slugs into `dst` (NUL-terminated).
///
/// Returns `(total_mod_count, mods_truncated)` where `mods_truncated` is `1` if any slug
/// did not fit without splitting mid-slug.
fn write_allowed_mods(dst: &mut [c_char], mods: &[String]) -> (u32, u8) {
    dst.fill(0);
    let total_count = mods.len().min(u32::MAX as usize) as u32;
    let max_bytes = dst.len().saturating_sub(1);
    let mut pos: usize = 0;
    let mut truncated: u8 = 0;

    for slug in mods {
        let clean = slug.split('\0').next().unwrap_or("");
        let bytes = clean.as_bytes();
        let sep_len = usize::from(pos > 0);
        let needed = match pos
            .checked_add(sep_len)
            .and_then(|v| v.checked_add(bytes.len()))
        {
            Some(v) => v,
            None => {
                truncated = 1;
                break;
            }
        };

        if needed > max_bytes {
            truncated = 1;
            break;
        }

        if sep_len == 1 {
            if let Some(slot) = dst.get_mut(pos) {
                *slot = b'\n' as c_char;
                pos += 1;
            } else {
                truncated = 1;
                break;
            }
        }

        let end = match pos.checked_add(bytes.len()) {
            Some(v) => v,
            None => {
                truncated = 1;
                break;
            }
        };

        if let Some(slice) = dst.get_mut(pos..end) {
            for (slot, &b) in slice.iter_mut().zip(bytes.iter()) {
                *slot = b as c_char;
            }
            pos = end;
        } else {
            truncated = 1;
            break;
        }
    }

    (total_count, truncated)
}

/// Safely decodes a nullable C string pointer as UTF-8.
///
/// - Null pointer or empty string `""` -> `Ok(None)`
/// - Non-empty valid UTF-8 string -> `Ok(Some(&str))`
/// - Invalid UTF-8 bytes -> `Err(())`
unsafe fn optional_c_str<'a>(ptr: *const c_char) -> Result<Option<&'a str>, ()> {
    if ptr.is_null() {
        return Ok(None);
    }
    match CStr::from_ptr(ptr).to_str() {
        Ok(s) if s.is_empty() => Ok(None),
        Ok(s) => Ok(Some(s)),
        Err(_) => Err(()),
    }
}

/// Sets a fail-closed invalid-argument result into an already zero-initialized `SynaptixLicenseResult`.
fn set_invalid_arg_result(out: &mut SynaptixLicenseResult, msg: &str) {
    *out = SynaptixLicenseResult::zeroed();
    out.abi_version = SYNAPTIX_LICENSE_ABI_VERSION;
    out.outcome_code = SYNAPTIX_LICENSE_OUTCOME_INVALID_ARGUMENT;
    write_c_utf8_truncated(&mut out.message, msg);
}

/// Populates a C-ABI `SynaptixLicenseResult` from a `CustomerVerifyResult` (fail-closed).
pub(crate) fn populate_result(out: &mut SynaptixLicenseResult, res: &CustomerVerifyResult) {
    *out = SynaptixLicenseResult::zeroed();
    out.abi_version = SYNAPTIX_LICENSE_ABI_VERSION;
    out.outcome_code = outcome_to_code(res.outcome);

    let allowed = res.is_allowed();
    out.allowed = u8::from(allowed);
    out.from_cache = u8::from(matches!(res.outcome, VerifyOutcome::ValidCached));
    out.revision = res.revision.unwrap_or(0);
    out.cached_at = res.cached_at.unwrap_or(0);

    if let Some(lic) = res.license.as_ref() {
        out.expires_at = lic.expires_at;
        let guard_enabled = allowed && lic.products.guard_server.enabled;
        out.guard_enabled = u8::from(guard_enabled);
        if guard_enabled {
            let (count, truncated) =
                write_allowed_mods(&mut out.allowed_mods, &lic.products.guard_server.allowed_mods);
            out.allowed_mods_count = count;
            out.mods_truncated = truncated;
        }
    }

    write_c_utf8_truncated(&mut out.message, &res.message);
}

/// Writes `text` (exact bytes + trailing NUL) into a caller-supplied C buffer if `cap` suffices.
unsafe fn write_exact_cstr(dst: *mut c_char, cap: u32, text: &str) -> Result<i32, i32> {
    let bytes = text.as_bytes();
    let needed = match bytes.len().checked_add(1) {
        Some(n) => n,
        None => return Err(-2),
    };
    let cap_usize = cap as usize;
    if cap_usize < needed || bytes.len() > (i32::MAX as usize) {
        return Err(-2);
    }
    let slice = core::slice::from_raw_parts_mut(dst, cap_usize);
    for (slot, &b) in slice.iter_mut().zip(bytes.iter()) {
        *slot = b as c_char;
    }
    if let Some(nul_slot) = slice.get_mut(bytes.len()) {
        *nul_slot = 0;
    }
    Ok(bytes.len() as i32)
}

/// Internal deterministic HWID buffer writer shared by FFI and unit tests.
unsafe fn write_hwid_to_buffers(
    hwid: &str,
    out_hwid: *mut c_char,
    out_cap: u32,
    out_masked: *mut c_char,
    masked_cap: u32,
) -> i32 {
    if out_hwid.is_null() && out_masked.is_null() {
        return -1;
    }

    if !out_hwid.is_null() && out_cap > 0 {
        core::ptr::write_bytes(out_hwid, 0, out_cap as usize);
    }
    if !out_masked.is_null() && masked_cap > 0 {
        core::ptr::write_bytes(out_masked, 0, masked_cap as usize);
    }

    let masked = if !out_masked.is_null() {
        Some(mask_hwid(hwid))
    } else {
        None
    };

    if !out_hwid.is_null() {
        let needed = match hwid.len().checked_add(1) {
            Some(n) => n,
            None => return -2,
        };
        if (out_cap as usize) < needed || hwid.len() > (i32::MAX as usize) {
            return -2;
        }
    }

    if let Some(ref masked_str) = masked {
        let needed = match masked_str.len().checked_add(1) {
            Some(n) => n,
            None => return -2,
        };
        if (masked_cap as usize) < needed || masked_str.len() > (i32::MAX as usize) {
            return -2;
        }
    }

    let mut primary_written: Option<i32> = None;

    if !out_hwid.is_null() {
        match write_exact_cstr(out_hwid, out_cap, hwid) {
            Ok(n) => primary_written = Some(n),
            Err(code) => return code,
        }
    }

    if let Some(ref masked_str) = masked {
        match write_exact_cstr(out_masked, masked_cap, masked_str) {
            Ok(n) => {
                if primary_written.is_none() {
                    primary_written = Some(n);
                }
            }
            Err(code) => return code,
        }
    }

    primary_written.unwrap_or(-1)
}

/// Evaluates a customer deployment license online (with signed offline grace cache fallback).
///
/// Return codes:
/// - `0`: evaluated (inspect `out_result->allowed != 0 && out_result->guard_enabled != 0`)
/// - `-1`: null pointer (`req` or `out_result`)
/// - `-2`: invalid ABI version or invalid arguments (e.g. invalid `customer_id` or non-UTF-8 string)
///
/// Never call inside `DllMain` (spawns a short-lived MTA thread when auto-resolving HWID and
/// performs HTTPS I/O).
#[no_mangle]
pub unsafe extern "C" fn synaptix_engine_verify_license(
    req: *const SynaptixLicenseRequest,
    out_result: *mut SynaptixLicenseResult,
) -> i32 {
    if out_result.is_null() {
        return -1;
    }

    let out = &mut *out_result;
    *out = SynaptixLicenseResult::zeroed();
    out.abi_version = SYNAPTIX_LICENSE_ABI_VERSION;

    if req.is_null() {
        set_invalid_arg_result(out, "Null SynaptixLicenseRequest pointer.");
        return -1;
    }

    let req_val = *req;
    if req_val.abi_version != SYNAPTIX_LICENSE_ABI_VERSION {
        set_invalid_arg_result(out, "Unsupported SynaptixLicenseRequest ABI version.");
        return -2;
    }

    let customer_id = match optional_c_str(req_val.customer_id) {
        Ok(Some(cid)) if is_valid_customer_id(cid) => cid,
        _ => {
            set_invalid_arg_result(out, "Invalid or missing customer_id.");
            return -2;
        }
    };

    let license_url_opt = match optional_c_str(req_val.license_url) {
        Ok(v) => v,
        Err(()) => {
            set_invalid_arg_result(out, "Invalid UTF-8 in license_url.");
            return -2;
        }
    };

    let pubkey_hex = match optional_c_str(req_val.pubkey_hex) {
        Ok(Some(pk)) => pk,
        Ok(None) => OFFICIAL_PUBKEY_HEX,
        Err(()) => {
            set_invalid_arg_result(out, "Invalid UTF-8 in pubkey_hex.");
            return -2;
        }
    };

    let cache_dir_opt = match optional_c_str(req_val.cache_dir) {
        Ok(v) => v,
        Err(()) => {
            set_invalid_arg_result(out, "Invalid UTF-8 in cache_dir.");
            return -2;
        }
    };

    let cache_stem = match optional_c_str(req_val.cache_stem) {
        Ok(Some(stem)) => stem,
        Ok(None) => DEFAULT_CACHE_STEM,
        Err(()) => {
            set_invalid_arg_result(out, "Invalid UTF-8 in cache_stem.");
            return -2;
        }
    };

    let server_hwid_opt = match optional_c_str(req_val.server_hwid) {
        Ok(v) => v,
        Err(()) => {
            set_invalid_arg_result(out, "Invalid UTF-8 in server_hwid.");
            return -2;
        }
    };

    let url_owned = match license_url_opt {
        Some(u) => u.to_string(),
        None => default_customer_license_url(customer_id),
    };

    let hwid_owned = match server_hwid_opt {
        Some(h) => h.to_string(),
        None => get_canonical_hwid(),
    };

    let cache = cache_dir_opt.map(|dir| SignedCache::new(dir, cache_stem));

    let grace_hours = if req_val.grace_override_hours == 0 {
        DEFAULT_SERVER_GRACE_HOURS
    } else {
        req_val.grace_override_hours
    };

    let verify_res = verify_customer_online(
        &url_owned,
        pubkey_hex,
        Some(customer_id),
        Some(hwid_owned.as_str()),
        cache.as_ref(),
        Some(grace_hours),
    );

    populate_result(out, &verify_res);
    0
}

/// Resolves the canonical server HWID and/or its UI-safe masked form into caller-provided buffers.
///
/// Return codes:
/// - `>= 0`: byte length (excluding NUL) written to the primary non-null buffer (`out_hwid` if
///   non-null, otherwise `out_masked`)
/// - `-1`: both `out_hwid` and `out_masked` are null
/// - `-2`: one or more requested buffers are too small for the string plus NUL terminator
///
/// Never call inside `DllMain` (spawns an MTA worker thread for WMI query).
#[no_mangle]
pub unsafe extern "C" fn synaptix_engine_get_hwid(
    out_hwid: *mut c_char,
    out_cap: u32,
    out_masked: *mut c_char,
    masked_cap: u32,
) -> i32 {
    if out_hwid.is_null() && out_masked.is_null() {
        return -1;
    }

    let hwid = get_canonical_hwid();
    write_hwid_to_buffers(&hwid, out_hwid, out_cap, out_masked, masked_cap)
}

/// Deterministically verifies a raw signed customer license JSON buffer in memory without disk I/O
/// or network access.
///
/// Return codes:
/// - `0`: evaluated (inspect `out_result->allowed != 0 && out_result->guard_enabled != 0`)
/// - `-1`: null required pointer (`raw_json`, `sig_hex`, or `out_result`)
/// - `-2`: invalid arguments (`raw_json_len == 0`, empty/invalid UTF-8 strings, invalid customer_id)
#[no_mangle]
pub unsafe extern "C" fn synaptix_engine_verify_license_bytes(
    raw_json: *const u8,
    raw_json_len: u32,
    sig_hex: *const c_char,
    pubkey_hex: *const c_char,
    expected_customer_id: *const c_char,
    server_hwid: *const c_char,
    now_unix: u64,
    out_result: *mut SynaptixLicenseResult,
) -> i32 {
    if out_result.is_null() {
        return -1;
    }

    let out = &mut *out_result;
    *out = SynaptixLicenseResult::zeroed();
    out.abi_version = SYNAPTIX_LICENSE_ABI_VERSION;

    if raw_json.is_null() || sig_hex.is_null() {
        set_invalid_arg_result(out, "Null raw_json or sig_hex pointer.");
        return -1;
    }

    if raw_json_len == 0 {
        set_invalid_arg_result(out, "raw_json_len must be greater than zero.");
        return -2;
    }

    let sig = match optional_c_str(sig_hex) {
        Ok(Some(s)) => s,
        _ => {
            set_invalid_arg_result(out, "Invalid or empty sig_hex.");
            return -2;
        }
    };

    let pubkey = match optional_c_str(pubkey_hex) {
        Ok(Some(pk)) => pk,
        Ok(None) => OFFICIAL_PUBKEY_HEX,
        Err(()) => {
            set_invalid_arg_result(out, "Invalid UTF-8 in pubkey_hex.");
            return -2;
        }
    };

    let expected_cid = match optional_c_str(expected_customer_id) {
        Ok(Some(cid)) if is_valid_customer_id(cid) => Some(cid),
        Ok(Some(_)) | Err(()) => {
            set_invalid_arg_result(out, "Invalid expected_customer_id.");
            return -2;
        }
        Ok(None) => None,
    };

    let hwid = match optional_c_str(server_hwid) {
        Ok(v) => v,
        Err(()) => {
            set_invalid_arg_result(out, "Invalid UTF-8 in server_hwid.");
            return -2;
        }
    };

    let json_slice = core::slice::from_raw_parts(raw_json, raw_json_len as usize);
    let verify_res = verify_customer_bytes_at(
        json_slice,
        sig,
        pubkey,
        expected_cid,
        hwid,
        now_unix,
    );

    populate_result(out, &verify_res);
    0
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::ffi::CString;
    use std::io::{Read, Write};
    use std::net::TcpListener;
    use std::path::PathBuf;
    use std::sync::atomic::{AtomicU64, Ordering};

    use synaptix_license_core::{
        generate_seed_hex, now_unix as core_now_unix, resolve_customer_license_at, salted_hash,
        sign_bytes, to_canonical_lf_json, AuthServerProductConfig, CustomerLicenseV1,
        CustomerProductsV1, GuardServerProductConfig, LauncherProductConfig, LicenseStatus,
        WebsiteProductConfig, SCHEMA_VERSION,
    };

    use crate::abi::SYNAPTIX_LICENSE_MAX_MODS_BYTES;

    static TEMP_DIR_SEQ: AtomicU64 = AtomicU64::new(1);

    struct TempTestDir(PathBuf);

    impl TempTestDir {
        fn new(label: &str) -> Self {
            let seq = TEMP_DIR_SEQ.fetch_add(1, Ordering::Relaxed);
            let dir = std::env::temp_dir().join(format!(
                "synaptix_engine_lic_test_{}_{}_{}",
                std::process::id(),
                seq,
                label
            ));
            let _ = std::fs::remove_dir_all(&dir);
            std::fs::create_dir_all(&dir).unwrap();
            Self(dir)
        }

        fn path(&self) -> &std::path::Path {
            &self.0
        }
    }

    impl Drop for TempTestDir {
        fn drop(&mut self) {
            let _ = std::fs::remove_dir_all(&self.0);
        }
    }

    fn cstr_from_buf(buf: &[c_char]) -> String {
        unsafe { CStr::from_ptr(buf.as_ptr()).to_string_lossy().into_owned() }
    }

    fn make_customer_license(
        customer_id: &str,
        revision: u64,
        status: LicenseStatus,
        expires_at: u64,
        hwids: &[&str],
        guard_enabled: bool,
        allowed_mods: Vec<String>,
    ) -> CustomerLicenseV1 {
        let salt = "0123456789abcdef0123456789abcdef".to_string();
        CustomerLicenseV1 {
            schema: SCHEMA_VERSION,
            customer_id: customer_id.to_string(),
            display_name: "RF Test".to_string(),
            status,
            revision,
            generated_at: 1_750_000_000,
            expires_at,
            offline_grace_hours: 24, // Launcher default; GuardServer overrides to 72h
            salt: salt.clone(),
            server_hwid_hashes: hwids.iter().map(|h| salted_hash(&salt, h)).collect(),
            products: CustomerProductsV1 {
                launcher: LauncherProductConfig {
                    enabled: true,
                    message: String::new(),
                },
                auth_server: AuthServerProductConfig {
                    enabled: true,
                    max_users: 1000,
                },
                guard_server: GuardServerProductConfig {
                    enabled: guard_enabled,
                    allowed_mods,
                },
                website: WebsiteProductConfig { enabled: true },
            },
        }
    }

    fn sign_doc(doc: &CustomerLicenseV1, seed_hex: &str) -> (Vec<u8>, String) {
        let raw = to_canonical_lf_json(doc).unwrap();
        let sig = sign_bytes(&raw, seed_hex).unwrap();
        (raw, sig)
    }

    fn spawn_mock_license_server(raw_json: Vec<u8>, sig_hex: String, requests: usize) -> String {
        let listener = TcpListener::bind("127.0.0.1:0").unwrap();
        let addr = listener.local_addr().unwrap();
        let base_url = format!("http://127.0.0.1:{}/v1/customers/rf_alpha.json", addr.port());
        let sig_body = format!("{sig_hex}\n").into_bytes();

        std::thread::spawn(move || {
            for _ in 0..requests {
                let Ok((mut stream, _)) = listener.accept() else {
                    return;
                };
                let mut req_buf = Vec::new();
                let mut chunk = [0u8; 1024];
                while !req_buf.windows(4).any(|w| w == b"\r\n\r\n") && req_buf.len() < 16 * 1024 {
                    match stream.read(&mut chunk) {
                        Ok(0) | Err(_) => break,
                        Ok(n) => req_buf.extend_from_slice(&chunk[..n]),
                    }
                }
                let head = String::from_utf8_lossy(&req_buf);
                let path = head.split_whitespace().nth(1).unwrap_or("/");
                let (status, body): (&str, &[u8]) = match path {
                    "/v1/customers/rf_alpha.json" => ("200 OK", &raw_json),
                    "/v1/customers/rf_alpha.json.sig" => ("200 OK", &sig_body),
                    _ => ("404 Not Found", b""),
                };
                let _ = write!(
                    stream,
                    "HTTP/1.1 {status}\r\nContent-Length: {}\r\nConnection: close\r\n\r\n",
                    body.len()
                );
                let _ = stream.write_all(body);
            }
        });

        base_url
    }

    fn base_bytes_verify(
        raw: &[u8],
        sig: &str,
        pubkey: &str,
        customer_id: Option<&str>,
        hwid: Option<&str>,
        now_unix: u64,
    ) -> (i32, SynaptixLicenseResult) {
        let c_sig = CString::new(sig).unwrap();
        let c_pub = CString::new(pubkey).unwrap();
        let c_cid = customer_id.map(|s| CString::new(s).unwrap());
        let c_hwid = hwid.map(|s| CString::new(s).unwrap());
        let mut out = SynaptixLicenseResult::zeroed();
        let rc = unsafe {
            synaptix_engine_verify_license_bytes(
                raw.as_ptr(),
                raw.len() as u32,
                c_sig.as_ptr(),
                c_pub.as_ptr(),
                c_cid.as_ref().map_or(core::ptr::null(), |s| s.as_ptr()),
                c_hwid.as_ref().map_or(core::ptr::null(), |s| s.as_ptr()),
                now_unix,
                &mut out,
            )
        };
        (rc, out)
    }

    #[test]
    fn official_pubkey_hex_is_64_valid_hex_chars() {
        assert_eq!(OFFICIAL_PUBKEY_HEX.len(), 64);
        assert!(OFFICIAL_PUBKEY_HEX.bytes().all(|b| b.is_ascii_hexdigit()));
    }

    #[test]
    fn bytes_verify_valid_and_allowed_mods_serialization() {
        let (seed, pubkey) = generate_seed_hex().unwrap();
        let doc = make_customer_license(
            "rf_alpha",
            12,
            LicenseStatus::Active,
            2_000_000_000,
            &["SRV-HWID-001"],
            true,
            vec![
                "fps_unlock".to_string(),
                "auto_loot".to_string(),
                "discord_rpc".to_string(),
            ],
        );
        let (raw, sig) = sign_doc(&doc, &seed);

        let (rc, res) = base_bytes_verify(
            &raw,
            &sig,
            &pubkey,
            Some("rf_alpha"),
            Some(" srv-hwid-001 "),
            1_800_000_000,
        );
        assert_eq!(rc, 0);
        assert_eq!(res.abi_version, SYNAPTIX_LICENSE_ABI_VERSION);
        assert_eq!(res.outcome_code, SYNAPTIX_LICENSE_OUTCOME_VALID);
        assert_eq!(res.allowed, 1);
        assert_eq!(res.guard_enabled, 1);
        assert_eq!(res.from_cache, 0);
        assert_eq!(res.mods_truncated, 0);
        assert_eq!(res.allowed_mods_count, 3);
        assert_eq!(res.expires_at, 2_000_000_000);
        assert_eq!(res.revision, 12);
        assert_eq!(res.cached_at, 0);
        assert_eq!(
            cstr_from_buf(&res.allowed_mods),
            "fps_unlock\nauto_loot\ndiscord_rpc"
        );
        assert!(!cstr_from_buf(&res.message).is_empty());
    }

    #[test]
    fn bytes_verify_guard_server_disabled_fails_closed_for_guard() {
        let (seed, pubkey) = generate_seed_hex().unwrap();
        let doc = make_customer_license(
            "rf_alpha",
            3,
            LicenseStatus::Active,
            0,
            &["SRV-HWID-001"],
            false,
            vec!["fps_unlock".to_string()],
        );
        let (raw, sig) = sign_doc(&doc, &seed);

        let (rc, res) = base_bytes_verify(
            &raw,
            &sig,
            &pubkey,
            Some("rf_alpha"),
            Some("SRV-HWID-001"),
            1_800_000_000,
        );
        assert_eq!(rc, 0);
        assert_eq!(res.outcome_code, SYNAPTIX_LICENSE_OUTCOME_VALID);
        assert_eq!(res.allowed, 1);
        assert_eq!(res.guard_enabled, 0);
        assert_eq!(res.allowed_mods_count, 0);
        assert_eq!(cstr_from_buf(&res.allowed_mods), "");
    }

    #[test]
    fn bytes_verify_revoked_suspended_expired_hwid_mismatch_and_invalid_sig() {
        let (seed, pubkey) = generate_seed_hex().unwrap();

        // Revoked
        let doc_rev = make_customer_license(
            "rf_alpha",
            4,
            LicenseStatus::Revoked,
            0,
            &["HWID-A"],
            true,
            vec!["*".to_string()],
        );
        let (raw_rev, sig_rev) = sign_doc(&doc_rev, &seed);
        let (rc, res) = base_bytes_verify(
            &raw_rev,
            &sig_rev,
            &pubkey,
            Some("rf_alpha"),
            Some("HWID-A"),
            1_800_000_000,
        );
        assert_eq!(rc, 0);
        assert_eq!(res.outcome_code, SYNAPTIX_LICENSE_OUTCOME_REVOKED);
        assert_eq!(res.allowed, 0);
        assert_eq!(res.guard_enabled, 0);
        assert_eq!(res.allowed_mods_count, 0);

        // Suspended
        let doc_sus = make_customer_license(
            "rf_alpha",
            5,
            LicenseStatus::Suspended,
            0,
            &["HWID-A"],
            true,
            vec!["*".to_string()],
        );
        let (raw_sus, sig_sus) = sign_doc(&doc_sus, &seed);
        let (rc, res) = base_bytes_verify(
            &raw_sus,
            &sig_sus,
            &pubkey,
            Some("rf_alpha"),
            Some("HWID-A"),
            1_800_000_000,
        );
        assert_eq!(rc, 0);
        assert_eq!(res.outcome_code, SYNAPTIX_LICENSE_OUTCOME_SUSPENDED);
        assert_eq!(res.allowed, 0);
        assert_eq!(res.guard_enabled, 0);

        // Expired
        let doc_exp = make_customer_license(
            "rf_alpha",
            6,
            LicenseStatus::Active,
            1_799_999_999,
            &["HWID-A"],
            true,
            vec!["*".to_string()],
        );
        let (raw_exp, sig_exp) = sign_doc(&doc_exp, &seed);
        let (rc, res) = base_bytes_verify(
            &raw_exp,
            &sig_exp,
            &pubkey,
            Some("rf_alpha"),
            Some("HWID-A"),
            1_800_000_000,
        );
        assert_eq!(rc, 0);
        assert_eq!(res.outcome_code, SYNAPTIX_LICENSE_OUTCOME_EXPIRED);
        assert_eq!(res.allowed, 0);
        assert_eq!(res.guard_enabled, 0);
        assert_eq!(res.expires_at, 1_799_999_999);

        // HWID mismatch
        let doc_ok = make_customer_license(
            "rf_alpha",
            7,
            LicenseStatus::Active,
            0,
            &["HWID-A"],
            true,
            vec!["*".to_string()],
        );
        let (raw_ok, sig_ok) = sign_doc(&doc_ok, &seed);
        let (rc, res) = base_bytes_verify(
            &raw_ok,
            &sig_ok,
            &pubkey,
            Some("rf_alpha"),
            Some("HWID-WRONG"),
            1_800_000_000,
        );
        assert_eq!(rc, 0);
        assert_eq!(res.outcome_code, SYNAPTIX_LICENSE_OUTCOME_HWID_MISMATCH);
        assert_eq!(res.allowed, 0);
        assert_eq!(res.guard_enabled, 0);

        // Invalid signature (tampered raw JSON)
        let mut tampered = raw_ok.clone();
        tampered.push(b' ');
        let (rc, res) = base_bytes_verify(
            &tampered,
            &sig_ok,
            &pubkey,
            Some("rf_alpha"),
            Some("HWID-A"),
            1_800_000_000,
        );
        assert_eq!(rc, 0);
        assert_eq!(res.outcome_code, SYNAPTIX_LICENSE_OUTCOME_SIGNATURE_INVALID);
        assert_eq!(res.allowed, 0);
        assert_eq!(res.guard_enabled, 0);
    }

    #[test]
    fn online_verify_populates_cache_and_offline_72h_grace_and_rollback() {
        let (seed, pubkey) = generate_seed_hex().unwrap();
        let temp = TempTestDir::new("online_cache");
        let hwid = "VPS-GUARD-7788";

        let doc_v5 = make_customer_license(
            "rf_alpha",
            5,
            LicenseStatus::Active,
            0,
            &[hwid],
            true,
            vec!["fps_unlock".to_string(), "uiconfig".to_string()],
        );
        let (raw_v5, sig_v5) = sign_doc(&doc_v5, &seed);

        // 1. Live loopback HTTP fetch via FFI `synaptix_engine_verify_license`
        let url = spawn_mock_license_server(raw_v5.clone(), sig_v5.clone(), 2);
        let c_cid = CString::new("rf_alpha").unwrap();
        let c_url = CString::new(url).unwrap();
        let c_pub = CString::new(pubkey.clone()).unwrap();
        let c_dir = CString::new(temp.path().to_string_lossy().as_ref()).unwrap();
        let c_hwid = CString::new(hwid).unwrap();

        let req = SynaptixLicenseRequest {
            abi_version: SYNAPTIX_LICENSE_ABI_VERSION,
            grace_override_hours: 0, // defaults to 72h
            customer_id: c_cid.as_ptr(),
            license_url: c_url.as_ptr(),
            pubkey_hex: c_pub.as_ptr(),
            cache_dir: c_dir.as_ptr(),
            cache_stem: core::ptr::null(), // defaults to "guard-license"
            server_hwid: c_hwid.as_ptr(),
        };

        let mut out = SynaptixLicenseResult::zeroed();
        let rc = unsafe { synaptix_engine_verify_license(&req, &mut out) };
        assert_eq!(rc, 0);
        assert_eq!(out.outcome_code, SYNAPTIX_LICENSE_OUTCOME_VALID);
        assert_eq!(out.allowed, 1);
        assert_eq!(out.guard_enabled, 1);
        assert_eq!(out.from_cache, 0);
        assert_eq!(out.revision, 5);
        assert_eq!(cstr_from_buf(&out.allowed_mods), "fps_unlock\nuiconfig");

        // Verify default stem files were created
        assert!(temp.path().join("guard-license.json").exists());
        assert!(temp.path().join("guard-license.sig").exists());
        assert!(temp.path().join("guard-license.meta").exists());
        assert!(temp.path().join("guard-license.rev").exists());

        // 2. Offline FFI fallback using unreachable URL (disallowed/refused -> None fetched -> cache hit)
        let c_unreachable = CString::new("ftp://unreachable.invalid/rf_alpha.json").unwrap();
        let req_offline = SynaptixLicenseRequest {
            license_url: c_unreachable.as_ptr(),
            ..req
        };
        let mut out_cached = SynaptixLicenseResult::zeroed();
        let rc_offline = unsafe { synaptix_engine_verify_license(&req_offline, &mut out_cached) };
        assert_eq!(rc_offline, 0);
        assert_eq!(out_cached.outcome_code, SYNAPTIX_LICENSE_OUTCOME_VALID_CACHED);
        assert_eq!(out_cached.allowed, 1);
        assert_eq!(out_cached.guard_enabled, 1);
        assert_eq!(out_cached.from_cache, 1);
        assert_eq!(out_cached.revision, 5);
        assert!(out_cached.cached_at > 0);

        // 3. Deterministic 72h offline grace boundary check (60h valid, 72h+1s expired)
        let cache = SignedCache::new(temp.path(), DEFAULT_CACHE_STEM);
        let t0 = core_now_unix();
        cache.write_verified(&raw_v5, &sig_v5, 5, t0).unwrap();

        // At +60h (beyond 24h doc default, within 72h GuardServer override) -> ValidCached
        let res_60h = resolve_customer_license_at(
            None,
            &pubkey,
            Some("rf_alpha"),
            Some(hwid),
            Some(&cache),
            Some(DEFAULT_SERVER_GRACE_HOURS),
            t0 + 60 * 3600,
        );
        let mut ffi_60h = SynaptixLicenseResult::zeroed();
        populate_result(&mut ffi_60h, &res_60h);
        assert_eq!(ffi_60h.outcome_code, SYNAPTIX_LICENSE_OUTCOME_VALID_CACHED);
        assert_eq!(ffi_60h.allowed, 1);
        assert_eq!(ffi_60h.guard_enabled, 1);
        assert_eq!(ffi_60h.from_cache, 1);

        // At +72h + 1s -> Expired (fail-closed)
        let res_73h = resolve_customer_license_at(
            None,
            &pubkey,
            Some("rf_alpha"),
            Some(hwid),
            Some(&cache),
            Some(DEFAULT_SERVER_GRACE_HOURS),
            t0 + 72 * 3600 + 1,
        );
        let mut ffi_73h = SynaptixLicenseResult::zeroed();
        populate_result(&mut ffi_73h, &res_73h);
        assert_eq!(ffi_73h.outcome_code, SYNAPTIX_LICENSE_OUTCOME_EXPIRED);
        assert_eq!(ffi_73h.allowed, 0);
        assert_eq!(ffi_73h.guard_enabled, 0);
        assert_eq!(ffi_73h.from_cache, 0);

        // 4. Anti-rollback: serving older revision 4 against floor 5 -> RollbackDetected
        let doc_v4 = make_customer_license(
            "rf_alpha",
            4,
            LicenseStatus::Active,
            0,
            &[hwid],
            true,
            vec!["fps_unlock".to_string()],
        );
        let (raw_v4, sig_v4) = sign_doc(&doc_v4, &seed);
        let url_v4 = spawn_mock_license_server(raw_v4, sig_v4, 2);
        let c_url_v4 = CString::new(url_v4).unwrap();
        let req_rollback = SynaptixLicenseRequest {
            license_url: c_url_v4.as_ptr(),
            ..req
        };
        let mut out_rb = SynaptixLicenseResult::zeroed();
        let rc_rb = unsafe { synaptix_engine_verify_license(&req_rollback, &mut out_rb) };
        assert_eq!(rc_rb, 0);
        assert_eq!(out_rb.outcome_code, SYNAPTIX_LICENSE_OUTCOME_ROLLBACK_DETECTED);
        assert_eq!(out_rb.allowed, 0);
        assert_eq!(out_rb.guard_enabled, 0);
        assert_eq!(out_rb.allowed_mods_count, 0);
    }

    #[test]
    fn allowed_mods_truncation_and_utf8_message_boundary() {
        let (seed, pubkey) = generate_seed_hex().unwrap();
        let long_a = "a".repeat(600);
        let long_b = "b".repeat(600);
        let doc = make_customer_license(
            "rf_alpha",
            1,
            LicenseStatus::Active,
            0,
            &["HWID-X"],
            true,
            vec![long_a.clone(), long_b],
        );
        let (raw, sig) = sign_doc(&doc, &seed);

        let (rc, res) = base_bytes_verify(
            &raw,
            &sig,
            &pubkey,
            Some("rf_alpha"),
            Some("HWID-X"),
            1_800_000_000,
        );
        assert_eq!(rc, 0);
        assert_eq!(res.allowed, 1);
        assert_eq!(res.guard_enabled, 1);
        assert_eq!(res.allowed_mods_count, 2);
        assert_eq!(res.mods_truncated, 1);
        assert_eq!(cstr_from_buf(&res.allowed_mods), long_a);
        assert_eq!(res.allowed_mods[SYNAPTIX_LICENSE_MAX_MODS_BYTES - 1], 0);

        // Multi-byte UTF-8 boundary truncation test (each 'é' is 2 bytes, 3-byte '中', 4-byte '🚀')
        let mut small_buf = [0 as c_char; 8]; // max 7 bytes + NUL
        write_c_utf8_truncated(&mut small_buf, "ab🚀cd"); // "ab" (2) + "🚀" (4) = 6 bytes, 'c' = 7 bytes
        assert_eq!(cstr_from_buf(&small_buf), "ab🚀c");

        let mut tiny_buf = [0 as c_char; 6]; // max 5 bytes + NUL -> "🚀" does not fit after "ab"
        write_c_utf8_truncated(&mut tiny_buf, "ab🚀cd");
        assert_eq!(cstr_from_buf(&tiny_buf), "ab");
    }

    #[test]
    fn null_pointers_bad_abi_version_and_invalid_customer_id() {
        // Null out_result
        assert_eq!(
            unsafe { synaptix_engine_verify_license(core::ptr::null(), core::ptr::null_mut()) },
            -1
        );

        // Null req with valid out_result -> fail-closed zeroed + InvalidArgument
        let mut out = SynaptixLicenseResult::zeroed();
        out.allowed = 1;
        out.guard_enabled = 1;
        assert_eq!(
            unsafe { synaptix_engine_verify_license(core::ptr::null(), &mut out) },
            -1
        );
        assert_eq!(out.allowed, 0);
        assert_eq!(out.guard_enabled, 0);
        assert_eq!(out.outcome_code, SYNAPTIX_LICENSE_OUTCOME_INVALID_ARGUMENT);

        // Bad abi_version
        let c_cid = CString::new("rf_alpha").unwrap();
        let bad_abi_req = SynaptixLicenseRequest {
            abi_version: 99,
            grace_override_hours: 0,
            customer_id: c_cid.as_ptr(),
            license_url: core::ptr::null(),
            pubkey_hex: core::ptr::null(),
            cache_dir: core::ptr::null(),
            cache_stem: core::ptr::null(),
            server_hwid: core::ptr::null(),
        };
        assert_eq!(
            unsafe { synaptix_engine_verify_license(&bad_abi_req, &mut out) },
            -2
        );
        assert_eq!(out.allowed, 0);
        assert_eq!(out.outcome_code, SYNAPTIX_LICENSE_OUTCOME_INVALID_ARGUMENT);

        // Invalid customer_id (uppercase / slash)
        let bad_cid = CString::new("Bad/Customer!").unwrap();
        let bad_cid_req = SynaptixLicenseRequest {
            abi_version: SYNAPTIX_LICENSE_ABI_VERSION,
            customer_id: bad_cid.as_ptr(),
            ..bad_abi_req
        };
        assert_eq!(
            unsafe { synaptix_engine_verify_license(&bad_cid_req, &mut out) },
            -2
        );
        assert_eq!(out.allowed, 0);
        assert_eq!(out.outcome_code, SYNAPTIX_LICENSE_OUTCOME_INVALID_ARGUMENT);

        // Empty customer_id
        let empty_cid = CString::new("").unwrap();
        let empty_cid_req = SynaptixLicenseRequest {
            abi_version: SYNAPTIX_LICENSE_ABI_VERSION,
            customer_id: empty_cid.as_ptr(),
            ..bad_abi_req
        };
        assert_eq!(
            unsafe { synaptix_engine_verify_license(&empty_cid_req, &mut out) },
            -2
        );
        assert_eq!(out.outcome_code, SYNAPTIX_LICENSE_OUTCOME_INVALID_ARGUMENT);

        // Bytes FFI null & zero-len checks
        assert_eq!(
            unsafe {
                synaptix_engine_verify_license_bytes(
                    core::ptr::null(),
                    10,
                    core::ptr::null(),
                    core::ptr::null(),
                    core::ptr::null(),
                    core::ptr::null(),
                    0,
                    core::ptr::null_mut(),
                )
            },
            -1
        );
        assert_eq!(
            unsafe {
                synaptix_engine_verify_license_bytes(
                    core::ptr::null(),
                    10,
                    core::ptr::null(),
                    core::ptr::null(),
                    core::ptr::null(),
                    core::ptr::null(),
                    0,
                    &mut out,
                )
            },
            -1
        );
        let dummy = b"{}";
        let sig = CString::new("aa").unwrap();
        assert_eq!(
            unsafe {
                synaptix_engine_verify_license_bytes(
                    dummy.as_ptr(),
                    0,
                    sig.as_ptr(),
                    core::ptr::null(),
                    core::ptr::null(),
                    core::ptr::null(),
                    0,
                    &mut out,
                )
            },
            -2
        );
        assert_eq!(out.outcome_code, SYNAPTIX_LICENSE_OUTCOME_INVALID_ARGUMENT);
    }

    #[test]
    fn get_hwid_masking_and_buffer_bounds() {
        // Both null -> -1
        assert_eq!(
            unsafe { synaptix_engine_get_hwid(core::ptr::null_mut(), 0, core::ptr::null_mut(), 0) },
            -1
        );

        // Deterministic masking & primary-buffer return length
        let mut raw_buf = [0 as c_char; 64];
        let mut mask_buf = [0 as c_char; 64];
        let n = unsafe {
            write_hwid_to_buffers(
                "MB-998877665544",
                raw_buf.as_mut_ptr(),
                raw_buf.len() as u32,
                mask_buf.as_mut_ptr(),
                mask_buf.len() as u32,
            )
        };
        assert_eq!(n, "MB-998877665544".len() as i32);
        assert_eq!(cstr_from_buf(&raw_buf), "MB-998877665544");
        assert_eq!(cstr_from_buf(&mask_buf), "************665544");

        // Masked-only primary buffer
        let mut mask_only = [0 as c_char; 64];
        let n_masked = unsafe {
            write_hwid_to_buffers(
                "MB-998877665544",
                core::ptr::null_mut(),
                0,
                mask_only.as_mut_ptr(),
                mask_only.len() as u32,
            )
        };
        assert_eq!(n_masked, "************665544".len() as i32);
        assert_eq!(cstr_from_buf(&mask_only), "************665544");

        // Buffer too small (missing room for NUL terminator)
        let mut tiny_raw = [0 as c_char; 15]; // exact len without NUL
        assert_eq!(
            unsafe {
                write_hwid_to_buffers(
                    "MB-998877665544",
                    tiny_raw.as_mut_ptr(),
                    tiny_raw.len() as u32,
                    core::ptr::null_mut(),
                    0,
                )
            },
            -2
        );
        assert_eq!(tiny_raw[0], 0);

        let mut tiny_mask = [0 as c_char; 8];
        assert_eq!(
            unsafe {
                write_hwid_to_buffers(
                    "MB-998877665544",
                    raw_buf.as_mut_ptr(),
                    raw_buf.len() as u32,
                    tiny_mask.as_mut_ptr(),
                    tiny_mask.len() as u32,
                )
            },
            -2
        );
        assert_eq!(raw_buf[0], 0);
        assert_eq!(tiny_mask[0], 0);

        // Live OS HWID call
        let mut live_hwid = [0 as c_char; 128];
        let mut live_masked = [0 as c_char; 128];
        let live_n = unsafe {
            synaptix_engine_get_hwid(
                live_hwid.as_mut_ptr(),
                live_hwid.len() as u32,
                live_masked.as_mut_ptr(),
                live_masked.len() as u32,
            )
        };
        assert!(live_n > 0);
        assert_eq!(live_n as usize, cstr_from_buf(&live_hwid).len());
        assert!(!cstr_from_buf(&live_masked).is_empty());
    }
}
