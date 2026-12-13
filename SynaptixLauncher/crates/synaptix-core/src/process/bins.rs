//! Discovers and validates PE `.bin` client executables in `game_dir` (32-bit x86 & 64-bit x64).
use std::fs;
use std::path::{Component, Path, PathBuf};

use serde::{Deserialize, Serialize};

use super::laa_patch::{pe_machine, MACHINE_X64, MACHINE_X86};

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct ClientBin {
    pub name: String,
    pub arch: &'static str,
    pub is_x64: bool,
}

pub fn discover_bins(game_dir: &Path) -> Vec<ClientBin> {
    let Ok(entries) = fs::read_dir(game_dir) else {
        return Vec::new();
    };
    let mut out = Vec::new();
    for entry in entries.flatten() {
        let path = entry.path();
        if !path.is_file() {
            continue;
        }
        let is_bin = path.extension().and_then(|s| s.to_str()).is_some_and(|e| e.eq_ignore_ascii_case("bin"));
        if !is_bin {
            continue;
        }
        let Some(name) = path.file_name().and_then(|s| s.to_str()).map(str::to_owned) else {
            continue;
        };
        match pe_machine(&path) {
            Ok(MACHINE_X86) => out.push(ClientBin { name, arch: "32-bit", is_x64: false }),
            Ok(MACHINE_X64) => out.push(ClientBin { name, arch: "64-bit", is_x64: true }),
            _ => {}
        }
    }
    out.sort_by(|a, b| a.name.to_ascii_lowercase().cmp(&b.name.to_ascii_lowercase()));
    out
}

pub fn resolve_bin(game_dir: &Path, name: &str) -> Result<(PathBuf, u16), &'static str> {
    let trimmed = name.trim();
    if trimmed.is_empty() || trimmed.contains(['/', '\\', ':', '\0']) {
        return Err("launch.badExe");
    }
    let mut comps = Path::new(trimmed).components();
    match (comps.next(), comps.next()) {
        (Some(Component::Normal(_)), None) => {}
        _ => return Err("launch.badExe"),
    }
    let is_bin = Path::new(trimmed)
        .extension()
        .and_then(|s| s.to_str())
        .is_some_and(|e| e.eq_ignore_ascii_case("bin"));
    if !is_bin {
        return Err("launch.badExe");
    }
    let path = game_dir.join(trimmed);
    if !path.is_file() {
        return Err("launch.missingFile");
    }
    match pe_machine(&path) {
        Ok(m @ (MACHINE_X86 | MACHINE_X64)) => Ok((path, m)),
        _ => Err("launch.badExe"),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn fake_pe(machine: u16) -> Vec<u8> {
        let mut b = vec![0u8; 0x200];
        b[..2].copy_from_slice(b"MZ");
        b[0x3C..0x40].copy_from_slice(&0x80u32.to_le_bytes());
        b[0x80..0x84].copy_from_slice(b"PE\0\0");
        b[0x84..0x86].copy_from_slice(&machine.to_le_bytes());
        b
    }

    #[test]
    fn discovers_pe_bins_with_spaces_and_ignores_non_pe() {
        let dir = tempfile::tempdir().unwrap();
        fs::write(dir.path().join("RF_Online.bin"), fake_pe(MACHINE_X86)).unwrap();
        fs::write(dir.path().join("Reforged Faith Online.bin"), fake_pe(MACHINE_X64)).unwrap();
        fs::write(dir.path().join("data.bin"), b"not a pe executable").unwrap();
        fs::write(dir.path().join("RF_Online.bin.bak"), fake_pe(MACHINE_X86)).unwrap();

        let bins = discover_bins(dir.path());
        assert_eq!(bins.len(), 2);
        assert_eq!(bins[0], ClientBin { name: "Reforged Faith Online.bin".into(), arch: "64-bit", is_x64: true });
        assert_eq!(bins[1], ClientBin { name: "RF_Online.bin".into(), arch: "32-bit", is_x64: false });

        let (p, m) = resolve_bin(dir.path(), "Reforged Faith Online.bin").unwrap();
        assert_eq!(m, MACHINE_X64);
        assert!(p.ends_with("Reforged Faith Online.bin"));
        assert_eq!(resolve_bin(dir.path(), "../RF_Online.bin"), Err("launch.badExe"));
        assert_eq!(resolve_bin(dir.path(), "SynaptixLauncher.exe"), Err("launch.badExe"));
    }
}
