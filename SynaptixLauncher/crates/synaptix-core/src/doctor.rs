//! Client health diagnostics and safe log/temp clutter cleanup.
use std::fs;
use std::io::Read;
use std::path::Path;

use serde::Serialize;

use crate::process::{bins, safe_fs};

#[derive(Debug, Clone, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct DoctorReport {
    pub rf_bin_present: bool,
    pub rf_bin_laa: bool,
    pub detected_bins: Vec<String>,
    pub synaptix_dll_present: bool,
    pub av_quarantine_suspected: bool,
    pub nextgen_x64_present: bool,
    pub server_reachable: bool,
    pub cleanable_files: usize,
    pub cleanable_bytes: u64,
}

#[derive(Debug, Clone, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct CleanReport {
    pub deleted_files: usize,
    pub freed_bytes: u64,
}

fn check_pe_laa(path: &Path) -> bool {
    let Ok(mut f) = safe_fs::open_read_no_reparse(path) else { return false };
    let mut buf = [0u8; 1024];
    let Ok(n) = f.read(&mut buf) else { return false };
    let head = &buf[..n];
    if head.len() < 0x40 || head.get(0..2) != Some(b"MZ") {
        return false;
    }
    let pe = u32::from_le_bytes([head[0x3C], head[0x3D], head[0x3E], head[0x3F]]) as usize;
    let Some(pe_end) = pe.checked_add(24) else { return false };
    if pe_end > head.len() || head.get(pe..pe + 4) != Some(b"PE\0\0") {
        return false;
    }
    let chars = u16::from_le_bytes([head[pe + 22], head[pe + 23]]);
    (chars & 0x0020) != 0
}

fn is_cleanable_synaptix_log(name: &str) -> bool {
    (name.starts_with("EngineReference-runtime-") && name.ends_with(".log"))
        || (name.ends_with("-probe.log"))
}

fn collect_clutter(game_dir: &Path) -> Vec<(std::path::PathBuf, u64)> {
    let mut out = Vec::new();
    if safe_fs::reject_reparse_point(game_dir).is_err() {
        return out;
    }
    let syn_dir = game_dir.join("Synaptix");
    if safe_fs::reject_reparse_point(&syn_dir).is_ok() {
        if let Ok(entries) = fs::read_dir(&syn_dir) {
            for e in entries.flatten() {
                let p = e.path();
                if p.is_file() && safe_fs::reject_reparse_point(&p).is_ok() {
                    if let Some(name) = p.file_name().and_then(|s| s.to_str()) {
                        if is_cleanable_synaptix_log(name) || name.ends_with(".part") || crate::patcher::replace::is_old_backup(name) {
                            out.push((p, e.metadata().map(|m| m.len()).unwrap_or(0)));
                        }
                    }
                }
            }
        }
    }
    if let Ok(entries) = fs::read_dir(game_dir) {
        for e in entries.flatten() {
            let p = e.path();
            if p.is_file() && safe_fs::reject_reparse_point(&p).is_ok() {
                if let Some(name) = p.file_name().and_then(|s| s.to_str()) {
                    if name.ends_with(".part") || crate::patcher::replace::is_old_backup(name) {
                        out.push((p, e.metadata().map(|m| m.len()).unwrap_or(0)));
                    }
                }
            }
        }
    }
    out
}

pub fn diagnose(game_dir: &Path, server_check: impl FnOnce() -> bool) -> DoctorReport {
    let found_bins = bins::discover_bins(game_dir);
    let detected_bins: Vec<String> = found_bins.iter().map(|b| b.name.clone()).collect();
    let rf_bin_present = !found_bins.is_empty();
    let rf_bin_laa = found_bins.iter().any(|b| b.is_x64 || check_pe_laa(&game_dir.join(&b.name)));
    let needs_x86_hook = found_bins.iter().any(|b| !b.is_x64);
    let synaptix_dll_present = game_dir.join("Synaptix").join("Synaptix.dll").is_file();
    let nextgen_x64_present = game_dir.join("SynaptixClient.exe").is_file();
    let clutter = collect_clutter(game_dir);
    let cleanable_files = clutter.len();
    let cleanable_bytes = clutter.iter().map(|(_, b)| *b).sum();
    let server_reachable = server_check();

    DoctorReport {
        rf_bin_present,
        rf_bin_laa,
        detected_bins,
        synaptix_dll_present,
        av_quarantine_suspected: needs_x86_hook && !synaptix_dll_present,
        nextgen_x64_present,
        server_reachable,
        cleanable_files,
        cleanable_bytes,
    }
}

pub fn clean_clutter(game_dir: &Path) -> CleanReport {
    let mut deleted_files = 0usize;
    let mut freed_bytes = 0u64;
    for (path, size) in collect_clutter(game_dir) {
        if safe_fs::reject_reparse_point(&path).is_ok() && fs::remove_file(&path).is_ok() {
            deleted_files += 1;
            freed_bytes += size;
        }
    }
    CleanReport { deleted_files, freed_bytes }
}

pub fn clean_part_files(game_dir: &Path) {
    for (path, _) in collect_clutter(game_dir) {
        if path.extension().and_then(|s| s.to_str()) == Some("part") {
            let _ = fs::remove_file(&path);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn diagnoses_missing_dll_and_cleans_only_clutter_logs() {
        let dir = tempfile::tempdir().unwrap();
        let syn = dir.path().join("Synaptix");
        fs::create_dir_all(&syn).unwrap();
        let mut pe = vec![0u8; 0x200];
        pe[..2].copy_from_slice(b"MZ");
        pe[0x3C..0x40].copy_from_slice(&0x80u32.to_le_bytes());
        pe[0x80..0x84].copy_from_slice(b"PE\0\0");
        pe[0x84..0x86].copy_from_slice(&0x014Cu16.to_le_bytes());
        fs::write(dir.path().join("RF_Online.bin"), pe).unwrap();
        fs::write(syn.join("EngineReference-runtime-123.log"), b"hello").unwrap();
        fs::write(syn.join("Recreate-probe.log"), b"world!").unwrap();
        fs::write(dir.path().join("temp.part"), b"1234").unwrap();
        fs::write(syn.join("Synaptix.ini"), b"keep").unwrap();

        let rep = diagnose(dir.path(), || true);
        assert!(rep.rf_bin_present);
        assert!(rep.av_quarantine_suspected);
        assert!(rep.server_reachable);
        assert_eq!(rep.cleanable_files, 3);
        assert_eq!(rep.cleanable_bytes, 15);

        let cleaned = clean_clutter(dir.path());
        assert_eq!(cleaned.deleted_files, 3);
        assert_eq!(cleaned.freed_bytes, 15);
        assert!(syn.join("Synaptix.ini").is_file());
    }

    #[test]
    fn check_pe_laa_handles_overflow_pe_offset_without_panic() {
        let dir = tempfile::tempdir().unwrap();
        let bin = dir.path().join("RF_Online.bin");
        let mut pe = vec![0u8; 0x80];
        pe[..2].copy_from_slice(b"MZ");
        pe[0x3C..0x40].copy_from_slice(&0xFFFF_FFFCu32.to_le_bytes());
        fs::write(&bin, pe).unwrap();
        assert!(!check_pe_laa(&bin));
    }
}
