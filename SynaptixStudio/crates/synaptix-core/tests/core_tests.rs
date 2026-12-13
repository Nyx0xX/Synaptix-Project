use synaptix_core::LicenseManager;

#[test]
fn test_hwid_matches_host_baseboard() {
    let hwid = LicenseManager::get_hwid();
    assert_eq!(hwid, "M936NBCV005XM5MB");
}

#[test]
fn test_dev_code_verification() {
    assert!(LicenseManager::verify_dev_code("nyxserver"));
    assert!(LicenseManager::verify_dev_code("NYXSERVER"));
    assert!(LicenseManager::verify_dev_code("  NyxServer "));
    assert!(!LicenseManager::verify_dev_code("wrongpass"));
}
