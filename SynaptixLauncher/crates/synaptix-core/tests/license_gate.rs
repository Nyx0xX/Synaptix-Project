mod license_helpers;

use license_helpers::{
    make_customer_license, new_keypair, serve_signed_doc, sign_license, BASE_NOW, TEST_CUSTOMER_ID,
};
use synaptix_core::config::endpoints::Endpoints;
use synaptix_core::license::{check_launcher_license, check_launcher_license_with};
use synaptix_license_core::schema::LicenseStatus;

#[test]
fn active_license_with_launcher_enabled_is_allowed_online() {
    let (seed, pubkey) = new_keypair();
    let doc = make_customer_license(1, LicenseStatus::Active, 0, true, "");
    let (raw, sig) = sign_license(&doc, &seed);
    let url = serve_signed_doc("/v1/customers/rf_alpha.json", raw, sig);
    let tmp = tempfile::tempdir().unwrap();

    let status = check_launcher_license_with(
        &url,
        &pubkey,
        TEST_CUSTOMER_ID,
        Some(tmp.path()),
        BASE_NOW,
    );
    assert!(status.allowed);
    assert_eq!(status.outcome, "valid_online");
    assert!(!status.cached);
    assert_eq!(status.customer_id.as_deref(), Some(TEST_CUSTOMER_ID));
    assert_eq!(status.display_name.as_deref(), Some("RF Alpha"));
    assert_eq!(status.revision, Some(1));
    assert_eq!(status.expires_at, Some(0));
}

#[test]
fn active_license_with_launcher_disabled_blocks_with_custom_message() {
    let (seed, pubkey) = new_keypair();
    let custom_msg = "Server maintenance in progress. Launcher opens at 18:00 UTC.";
    let doc = make_customer_license(2, LicenseStatus::Active, 0, false, custom_msg);
    let (raw, sig) = sign_license(&doc, &seed);
    let url = serve_signed_doc("/v1/customers/rf_alpha.json", raw, sig);
    let tmp = tempfile::tempdir().unwrap();

    let status = check_launcher_license_with(
        &url,
        &pubkey,
        TEST_CUSTOMER_ID,
        Some(tmp.path()),
        BASE_NOW,
    );
    assert!(!status.allowed);
    assert_eq!(status.outcome, "launcher_disabled");
    assert_eq!(status.message, custom_msg);
    assert!(!status.cached);
    assert_eq!(status.revision, Some(2));
}

#[test]
fn revoked_suspended_and_expired_licenses_fail_closed() {
    let (seed, pubkey) = new_keypair();

    // 1. Revoked
    let revoked = make_customer_license(3, LicenseStatus::Revoked, 0, true, "");
    let (raw, sig) = sign_license(&revoked, &seed);
    let url = serve_signed_doc("/v1/customers/rf_alpha.json", raw, sig);
    let tmp1 = tempfile::tempdir().unwrap();
    let res = check_launcher_license_with(&url, &pubkey, TEST_CUSTOMER_ID, Some(tmp1.path()), BASE_NOW);
    assert!(!res.allowed);
    assert_eq!(res.outcome, "revoked");

    // 2. Suspended (with custom launcher message)
    let suspended = make_customer_license(
        4,
        LicenseStatus::Suspended,
        0,
        true,
        "License suspended due to billing hold.",
    );
    let (raw, sig) = sign_license(&suspended, &seed);
    let url = serve_signed_doc("/v1/customers/rf_alpha.json", raw, sig);
    let tmp2 = tempfile::tempdir().unwrap();
    let res = check_launcher_license_with(&url, &pubkey, TEST_CUSTOMER_ID, Some(tmp2.path()), BASE_NOW);
    assert!(!res.allowed);
    assert_eq!(res.outcome, "suspended");
    assert_eq!(res.message, "License suspended due to billing hold.");

    // 3. Expired
    let expired = make_customer_license(5, LicenseStatus::Active, BASE_NOW - 10, true, "");
    let (raw, sig) = sign_license(&expired, &seed);
    let url = serve_signed_doc("/v1/customers/rf_alpha.json", raw, sig);
    let tmp3 = tempfile::tempdir().unwrap();
    let res = check_launcher_license_with(&url, &pubkey, TEST_CUSTOMER_ID, Some(tmp3.path()), BASE_NOW);
    assert!(!res.allowed);
    assert_eq!(res.outcome, "expired");
}

#[test]
fn invalid_customer_id_and_endpoints_config_parsing() {
    let status = check_launcher_license_with(
        "http://127.0.0.1:9/ignored.json",
        "00".repeat(32).as_str(),
        "../bad/slug",
        None,
        BASE_NOW,
    );
    assert!(!status.allowed);
    assert_eq!(status.outcome, "invalid_customer_id");

    let ep = Endpoints::parse(r#"{"login_ip":"10.0.0.5","license_customer_id":" rf_alpha "}"#);
    assert_eq!(ep.resolved_license_customer_id().as_deref(), Some("rf_alpha"));

    let unconfigured = check_launcher_license(None, None);
    if cfg!(debug_assertions) {
        assert!(unconfigured.allowed);
        assert_eq!(unconfigured.outcome, "unconfigured_dev");
    } else {
        assert!(!unconfigured.allowed);
        assert_eq!(unconfigured.outcome, "unconfigured");
    }
}
