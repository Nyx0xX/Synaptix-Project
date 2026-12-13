fn main() {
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
