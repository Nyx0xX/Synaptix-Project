mod license_helpers;

use std::fs;

use license_helpers::{
    make_customer_license, new_keypair, serve_signed_doc, sign_license, unreachable_url, BASE_NOW,
    TEST_CUSTOMER_ID,
};
use synaptix_core::license::{check_launcher_license_with, LICENSE_CACHE_STEM};
use synaptix_license_core::schema::LicenseStatus;
use synaptix_license_core::DEFAULT_LAUNCHER_GRACE_HOURS;

#[test]
fn offline_within_24h_grace_is_allowed_as_valid_cached() {
    let (seed, pubkey) = new_keypair();
    let doc = make_customer_license(10, LicenseStatus::Active, 0, true, "");
    let (raw, sig) = sign_license(&doc, &seed);
    let url = serve_signed_doc("/v1/customers/rf_alpha.json", raw, sig);
    let tmp = tempfile::tempdir().unwrap();

    let online = check_launcher_license_with(
        &url,
        &pubkey,
        TEST_CUSTOMER_ID,
        Some(tmp.path()),
        BASE_NOW,
    );
    assert!(online.allowed);
    assert_eq!(online.outcome, "valid_online");

    let offline_url = unreachable_url();
    let within_grace = BASE_NOW + u64::from(DEFAULT_LAUNCHER_GRACE_HOURS) * 3600 - 60;
    let cached = check_launcher_license_with(
        &offline_url,
        &pubkey,
        TEST_CUSTOMER_ID,
        Some(tmp.path()),
        within_grace,
    );
    assert!(cached.allowed);
    assert_eq!(cached.outcome, "valid_cached");
    assert!(cached.cached);
    assert_eq!(cached.revision, Some(10));
}

#[test]
fn offline_beyond_24h_grace_fails_closed() {
    let (seed, pubkey) = new_keypair();
    let doc = make_customer_license(11, LicenseStatus::Active, 0, true, "");
    let (raw, sig) = sign_license(&doc, &seed);
    let url = serve_signed_doc("/v1/customers/rf_alpha.json", raw, sig);
    let tmp = tempfile::tempdir().unwrap();

    let online = check_launcher_license_with(
        &url,
        &pubkey,
        TEST_CUSTOMER_ID,
        Some(tmp.path()),
        BASE_NOW,
    );
    assert!(online.allowed);

    let offline_url = unreachable_url();
    let past_grace = BASE_NOW + u64::from(DEFAULT_LAUNCHER_GRACE_HOURS) * 3600 + 1;
    let expired = check_launcher_license_with(
        &offline_url,
        &pubkey,
        TEST_CUSTOMER_ID,
        Some(tmp.path()),
        past_grace,
    );
    assert!(!expired.allowed);
    assert_eq!(expired.outcome, "expired");
    assert!(!expired.cached);
}

#[test]
fn tampered_cache_file_fails_closed() {
    let (seed, pubkey) = new_keypair();
    let doc = make_customer_license(12, LicenseStatus::Active, 0, true, "");
    let (raw, sig) = sign_license(&doc, &seed);
    let url = serve_signed_doc("/v1/customers/rf_alpha.json", raw, sig);
    let tmp = tempfile::tempdir().unwrap();

    let online = check_launcher_license_with(
        &url,
        &pubkey,
        TEST_CUSTOMER_ID,
        Some(tmp.path()),
        BASE_NOW,
    );
    assert!(online.allowed);

    let cache_json = tmp.path().join(format!("{LICENSE_CACHE_STEM}.json"));
    let mut tampered = fs::read_to_string(&cache_json).unwrap();
    tampered = tampered.replace("RF Alpha", "RF Tampered");
    fs::write(&cache_json, tampered).unwrap();

    let offline_url = unreachable_url();
    let res = check_launcher_license_with(
        &offline_url,
        &pubkey,
        TEST_CUSTOMER_ID,
        Some(tmp.path()),
        BASE_NOW + 300,
    );
    assert!(!res.allowed);
    assert_eq!(res.outcome, "signature_invalid");
}

#[test]
fn revision_rollback_fails_closed() {
    let (seed, pubkey) = new_keypair();
    let rev_high = make_customer_license(20, LicenseStatus::Active, 0, true, "");
    let (raw_high, sig_high) = sign_license(&rev_high, &seed);
    let url_high = serve_signed_doc("/v1/customers/rf_alpha.json", raw_high, sig_high);
    let tmp = tempfile::tempdir().unwrap();

    let first = check_launcher_license_with(
        &url_high,
        &pubkey,
        TEST_CUSTOMER_ID,
        Some(tmp.path()),
        BASE_NOW,
    );
    assert!(first.allowed);
    assert_eq!(first.revision, Some(20));

    let rev_low = make_customer_license(19, LicenseStatus::Active, 0, true, "");
    let (raw_low, sig_low) = sign_license(&rev_low, &seed);
    let url_low = serve_signed_doc("/v1/customers/rf_alpha.json", raw_low, sig_low);

    let rollback = check_launcher_license_with(
        &url_low,
        &pubkey,
        TEST_CUSTOMER_ID,
        Some(tmp.path()),
        BASE_NOW + 60,
    );
    assert!(!rollback.allowed);
    assert_eq!(rollback.outcome, "rollback_detected");
    assert_eq!(rollback.revision, Some(19));
}
