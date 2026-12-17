fn main() {
    println!("cargo:rerun-if-changed=icons/icon.ico");
    println!("cargo:rerun-if-changed=icons/icon.png");
    println!("cargo:rerun-if-changed=app.manifest");
    println!("cargo:rerun-if-env-changed=SYNAPTIX_EMBED_UAC_MANIFEST");

    // Embed the UAC requireAdministrator manifest on release / custom-protocol builds
    // (or when explicitly requested via SYNAPTIX_EMBED_UAC_MANIFEST=1).
    // Skipping it on default debug builds prevents Windows os error 740 ("requires elevation")
    // when Cargo executes the unit test harness binary without an elevated shell.
    let profile = std::env::var("PROFILE").unwrap_or_default();
    let custom_protocol = std::env::var_os("CARGO_FEATURE_CUSTOM_PROTOCOL").is_some();
    let force_uac = std::env::var("SYNAPTIX_EMBED_UAC_MANIFEST").as_deref() == Ok("1");

    let mut windows = tauri_build::WindowsAttributes::new();
    if profile == "release" || custom_protocol || force_uac {
        windows = windows.app_manifest(include_str!("app.manifest"));
    }

    tauri_build::try_build(tauri_build::Attributes::new().windows_attributes(windows))
        .expect("failed to run tauri-build");
}
