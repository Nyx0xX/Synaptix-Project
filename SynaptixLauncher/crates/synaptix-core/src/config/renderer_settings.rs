//! DPAPI-protected, versioned settings shared with the native client at startup.
use std::{fs, io, path::{Path, PathBuf}};
use super::r3_settings::{DisplayMode, R3Settings};
use crate::process::files::write_atomic;

const MAGIC: &[u8; 4] = b"SRC1";
const MAX_BYTES: usize = 64 * 1024;
pub fn path(game: &Path) -> PathBuf { game.join("Synaptix").join("Config").join("Renderer.dat") }
fn invalid(message: &str) -> io::Error { io::Error::new(io::ErrorKind::InvalidData, message) }

fn encode(settings: &R3Settings) -> io::Result<Vec<u8>> {
    settings.validate().map_err(|_| invalid("invalid renderer settings"))?;
    let mut bytes = MAGIC.to_vec();
    bytes.push(match settings.display_mode { DisplayMode::Windowed => 0, DisplayMode::Borderless => 1, DisplayMode::Fullscreen => 2 });
    bytes.extend_from_slice(&settings.width.to_le_bytes());
    bytes.extend_from_slice(&settings.height.to_le_bytes());
    bytes.extend(serde_json::to_vec(settings).map_err(io::Error::other)?);
    Ok(bytes)
}

fn decode(bytes: &[u8]) -> io::Result<R3Settings> {
    if bytes.len() < 14 || bytes.len() > MAX_BYTES || &bytes[..4] != MAGIC { return Err(invalid("invalid renderer configuration version")); }
    let settings: R3Settings = serde_json::from_slice(&bytes[13..]).map_err(io::Error::other)?;
    if encode(&settings)?[..13] != bytes[..13] { return Err(invalid("inconsistent renderer settings")); }
    Ok(settings)
}

#[cfg(windows)]
fn protect(bytes: &[u8], encrypt: bool) -> io::Result<Vec<u8>> {
    use windows_sys::Win32::{Foundation::LocalFree, Security::Cryptography::{CryptProtectData, CryptUnprotectData, CRYPT_INTEGER_BLOB, CRYPTPROTECT_UI_FORBIDDEN}};
    use std::ptr::{null, null_mut};
    if bytes.len() > MAX_BYTES { return Err(invalid("renderer configuration too large")); }
    let input = CRYPT_INTEGER_BLOB { cbData: bytes.len() as u32, pbData: bytes.as_ptr() as *mut u8 };
    let mut output = CRYPT_INTEGER_BLOB { cbData: 0, pbData: null_mut() };
    // The OS allocates the output; copy it before releasing through LocalFree.
    unsafe {
        let ok = if encrypt { CryptProtectData(&input, null(), null(), null(), null(), CRYPTPROTECT_UI_FORBIDDEN, &mut output) }
                 else { CryptUnprotectData(&input, null_mut(), null(), null(), null(), CRYPTPROTECT_UI_FORBIDDEN, &mut output) };
        if ok == 0 { return Err(io::Error::last_os_error()); }
        let result = if output.pbData.is_null() || output.cbData as usize > MAX_BYTES { Err(invalid("invalid protected payload")) }
            else { Ok(std::slice::from_raw_parts(output.pbData, output.cbData as usize).to_vec()) };
        LocalFree(output.pbData.cast());
        result
    }
}
#[cfg(not(windows))]
fn protect(_: &[u8], _: bool) -> io::Result<Vec<u8>> { Err(io::Error::new(io::ErrorKind::Unsupported, "DPAPI requires Windows")) }

pub fn save(game: &Path, settings: &R3Settings) -> io::Result<()> {
    write_atomic(&path(game), &protect(&encode(settings)?, true)?)
}

pub fn load_or_migrate(game: &Path) -> io::Result<R3Settings> {
    match fs::read(path(game)) {
        Ok(bytes) => decode(&protect(&bytes, false)?),
        Err(e) if e.kind() == io::ErrorKind::NotFound => {
            let legacy = fs::read_to_string(game.join("R3Engine.ini")).unwrap_or_default();
            let settings = R3Settings::from_text(&legacy);
            save(game, &settings)?;
            Ok(settings)
        }
        Err(e) => Err(e),
    }
}

/// Only the old engine reads this projection; the encrypted file remains authoritative.
pub fn project_legacy(game: &Path, settings: &R3Settings) -> io::Result<()> {
    let path = game.join("R3Engine.ini");
    let legacy = fs::read_to_string(&path).unwrap_or_default();
    let mut projected = settings.clone();
    if projected.display_mode == DisplayMode::Borderless {
        if let Some((w, h)) = super::hardware::desktop_resolution() { projected.width = w; projected.height = h; }
    }
    // R3's Win32 INI reader requires real section names, even if the legacy
    // file was deleted or is missing individual keys.
    use super::r3_ini::{join_lines, set_section_value, split_lines, values};
    let generated = projected.apply("").map_err(|_| invalid("invalid legacy settings projection"))?;
    let map = values(&split_lines(&generated));
    let mut lines = split_lines(&legacy);
    for (key, value) in map {
        let section = if key == "Sound" || key == "music" { "Sound" } else { "RenderState" };
        set_section_value(&mut lines, section, &key, &value);
    }
    write_atomic(&path, join_lines(&lines).as_bytes())
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn all_modes_round_trip_and_header_is_validated() {
        for mode in [DisplayMode::Windowed, DisplayMode::Borderless, DisplayMode::Fullscreen] {
            let mut s = R3Settings::from_text(""); s.display_mode = mode;
            let mut bytes = encode(&s).unwrap();
            assert_eq!(decode(&bytes).unwrap(), s);
            bytes[4] = 9;
            assert!(decode(&bytes).is_err());
        }
    }
    #[cfg(windows)]
    #[test]
    fn encrypted_file_round_trip_and_ini_does_not_override_it() {
        let dir = tempfile::tempdir().unwrap();
        let mut s = R3Settings::from_text(""); s.display_mode = DisplayMode::Borderless;
        save(dir.path(), &s).unwrap();
        fs::write(dir.path().join("R3Engine.ini"), "bFullScreen=TRUE").unwrap();
        assert_eq!(load_or_migrate(dir.path()).unwrap(), s);
        assert!(!fs::read(path(dir.path())).unwrap().starts_with(MAGIC));
    }
    #[test]
    fn projects_missing_ini_with_real_sections() {
        let dir = tempfile::tempdir().unwrap();
        let s = R3Settings::from_text("");
        project_legacy(dir.path(), &s).unwrap();
        let text = fs::read_to_string(dir.path().join("R3Engine.ini")).unwrap();
        assert!(text.contains("[RenderState]\r\n") && text.contains("[Sound]\r\n"));
        assert_eq!(R3Settings::from_text(&text), s);
    }
}
