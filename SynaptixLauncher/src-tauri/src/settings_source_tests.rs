use std::fs;

use synaptix_core::config::r3_settings::{DisplayMode, R3Settings};

use super::*;

#[test]
fn the_shipped_endpoints_file_is_valid_json() {
    assert!(serde_json::from_str::<serde_json::Value>(super::ENDPOINTS).is_ok());
}

#[test]
fn supported_presets_cover_hd_qhd_uwqhd_and_4k_without_clamping() {
    assert_eq!(SUPPORTED_PRESETS.len(), 5);
    for &(w, h, label) in SUPPORTED_PRESETS {
        assert_eq!(preset_label(w, h), Some(label));
        let p = DisplayPreset { width: w, height: h, mode: WindowMode::Borderless, vsync: true };
        let sanitized = sanitize_preset(p);
        assert_eq!((sanitized.width, sanitized.height), (w, h));
    }

    let low = sanitize_preset(DisplayPreset { width: 640, height: 480, mode: WindowMode::Windowed, vsync: false });
    assert_eq!((low.width, low.height), (1024, 720));

    let high = sanitize_preset(DisplayPreset { width: 7680, height: 4320, mode: WindowMode::ExclusiveFullscreen, vsync: true });
    assert_eq!((high.width, high.height), (3840, 2160));
}

#[test]
fn writes_and_reads_4k_borderless_to_r3engine_and_synaptix_graphics_ini() {
    let dir = tempfile::tempdir().unwrap();
    let preset = DisplayPreset { width: 3840, height: 2160, mode: WindowMode::Borderless, vsync: true };
    write_r3engine_display_config(dir.path(), preset).unwrap();

    let r3 = fs::read_to_string(dir.path().join("R3Engine.ini")).unwrap();
    assert!(r3.contains("[RenderState]\r\n"));
    assert!(r3.contains("ScreenXSize=3840\r\n"));
    assert!(r3.contains("ScreenYSize=2160\r\n"));
    assert!(r3.contains("bFullScreen=FALSE\r\n"));

    let sg = fs::read_to_string(dir.path().join("SynaptixGraphics.ini")).unwrap();
    assert_eq!(sg, "[Display]\r\nWidth=3840\r\nHeight=2160\r\nBorderless=1\r\nVSync=1\r\n");

    assert!(!dir.path().join("R3Engine.ini.new").exists());
    assert!(!dir.path().join("R3Engine.ini.tmp").exists());
    assert!(!dir.path().join("SynaptixGraphics.ini.new").exists());

    assert_eq!(read_synaptix_graphics_ini(dir.path()).unwrap(), Some(preset));
    assert_eq!(read_display_config(dir.path()).unwrap(), Some(preset));
}

#[test]
fn writes_hd_and_qhd_preserving_existing_sections_and_comments() {
    let dir = tempfile::tempdir().unwrap();
    let initial = "[Setup]\r\nLanguage=Philippines\r\n[RenderState]\r\nScreenXSize = 1024\r\nScreenYSize = 768\r\nbFullScreen = FALSE\r\nGamma=1.2\r\n[Sound]\r\nMusicVol=0.5\r\n;keep me\r\n";
    fs::write(dir.path().join("R3Engine.ini"), initial).unwrap();

    let qhd = DisplayPreset { width: 2560, height: 1440, mode: WindowMode::ExclusiveFullscreen, vsync: false };
    write_r3engine_display_config(dir.path(), qhd).unwrap();

    let r3 = fs::read_to_string(dir.path().join("R3Engine.ini")).unwrap();
    assert!(r3.contains("Language=Philippines\r\n"));
    assert!(r3.contains("Gamma=1.2\r\n"));
    assert!(r3.contains("MusicVol=0.5\r\n"));
    assert!(r3.contains(";keep me\r\n"));
    assert!(r3.contains("ScreenXSize=2560\r\n"));
    assert!(r3.contains("ScreenYSize=1440\r\n"));
    assert!(r3.contains("bFullScreen=TRUE\r\n"));
    assert!(!r3.contains("1024"));

    assert_eq!(read_display_config(dir.path()).unwrap(), Some(qhd));

    let hd = DisplayPreset { width: 1280, height: 720, mode: WindowMode::Windowed, vsync: false };
    write_r3engine_display_config(dir.path(), hd).unwrap();
    assert_eq!(read_display_config(dir.path()).unwrap(), Some(hd));
}

#[test]
fn strips_bare_top_level_display_keys_when_creating_renderstate_section() {
    let dir = tempfile::tempdir().unwrap();
    fs::write(dir.path().join("R3Engine.ini"), "ScreenXSize=1024\r\nScreenYSize=768\r\nCustomFlag=1\r\n").unwrap();

    let preset = DisplayPreset { width: 1920, height: 1080, mode: WindowMode::Windowed, vsync: true };
    write_r3engine_display_config(dir.path(), preset).unwrap();

    let r3 = fs::read_to_string(dir.path().join("R3Engine.ini")).unwrap();
    assert!(r3.contains("CustomFlag=1\r\n"));
    assert!(r3.contains("[RenderState]\r\n"));
    assert!(r3.contains("ScreenXSize=1920\r\n"));
    assert!(!r3.contains("ScreenXSize=1024"));
    assert_eq!(read_display_config(dir.path()).unwrap(), Some(preset));
}

#[test]
fn sync_from_r3_settings_writes_both_inis_for_4k_and_borderless() {
    let dir = tempfile::tempdir().unwrap();
    let mut s = R3Settings::from_text("");
    s.width = 3840;
    s.height = 2160;
    s.display_mode = DisplayMode::Fullscreen;
    s.vsync = true;

    sync_from_r3_settings(dir.path(), &s).unwrap();
    let r3 = fs::read_to_string(dir.path().join("R3Engine.ini")).unwrap();
    assert!(r3.contains("ScreenXSize=3840\r\n") && r3.contains("ScreenYSize=2160\r\n") && r3.contains("bFullScreen=TRUE\r\n"));
    let sg = read_synaptix_graphics_ini(dir.path()).unwrap().unwrap();
    assert_eq!(sg, DisplayPreset { width: 3840, height: 2160, mode: WindowMode::Windowed, vsync: true });

    let bp = preset_from_r3_settings(&R3Settings { display_mode: DisplayMode::Borderless, vsync: false, ..s }, Some((2560, 1440)));
    assert_eq!(bp, DisplayPreset { width: 2560, height: 1440, mode: WindowMode::Borderless, vsync: false });
}

#[test]
fn read_returns_none_when_files_are_absent() {
    let dir = tempfile::tempdir().unwrap();
    assert_eq!(read_synaptix_graphics_ini(dir.path()).unwrap(), None);
    assert_eq!(read_display_config(dir.path()).unwrap(), None);
}

#[cfg(windows)]
#[test]
fn rejects_reparse_point_dir_on_display_config_read_and_write() {
    use std::os::windows::fs::symlink_dir;
    let dir = tempfile::tempdir().unwrap();
    let target = tempfile::tempdir().unwrap();
    let link = dir.path().join("game_link");
    if symlink_dir(target.path(), &link).is_ok() {
        let preset = DisplayPreset { width: 3840, height: 2160, mode: WindowMode::Borderless, vsync: true };
        assert!(write_r3engine_display_config(&link, preset).is_err());
        assert!(read_display_config(&link).is_err());
    }
}
