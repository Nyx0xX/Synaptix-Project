fn main() {
    println!("cargo:rerun-if-env-changed=SYNAPTIX_LAUNCHER_ENV");
    println!("cargo:rerun-if-changed=endpoints.json");
    println!("cargo:rerun-if-changed=endpoints.prod.json");
    let src_name = if std::env::var("SYNAPTIX_LAUNCHER_ENV").is_ok_and(|v| v.trim().eq_ignore_ascii_case("prod")) {
        "endpoints.prod.json"
    } else {
        "endpoints.json"
    };
    let out_dir = std::path::PathBuf::from(std::env::var("OUT_DIR").expect("OUT_DIR missing"));
    std::fs::copy(src_name, out_dir.join("endpoints.json")).expect("failed to stage endpoints.json");

    // The shipped launcher (release + `custom-protocol`, which `tauri build` also enables) runs
    // elevated because the game executable requires it. Debug builds and test binaries keep the
    // default manifest so `tauri dev` and `cargo test` work from a normal terminal.
    let shipped = std::env::var("PROFILE").as_deref() == Ok("release") && std::env::var_os("CARGO_FEATURE_CUSTOM_PROTOCOL").is_some();
    if shipped {
        let windows = tauri_build::WindowsAttributes::new().app_manifest(include_str!("launcher.manifest"));
        tauri_build::try_build(tauri_build::Attributes::new().windows_attributes(windows)).expect("tauri build failed");
    } else {
        tauri_build::build();
    }
}
