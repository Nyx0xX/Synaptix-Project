//! Client health diagnostics and safe log/temp clutter cleanup.
use std::fs;
use std::path::Path;

use serde::Serialize;

use crate::process::{bins, laa_patch, safe_fs};

#[derive(Debug, Clone, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct DoctorReport {
    pub rf_bin_present: bool,
    pub rf_bin_laa: bool,
    pub detected_bins: Vec<String>,
    pub laa_missing_bins: Vec<String>,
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
    let laa_missing_bins: Vec<String> = found_bins
        .iter()
        .filter(|b| !b.is_x64 && !laa_patch::has_laa(&game_dir.join(&b.name)).unwrap_or(false))
        .map(|b| b.name.clone())
        .collect();
    let rf_bin_laa = rf_bin_present && laa_missing_bins.is_empty();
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
        laa_missing_bins,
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

    fn fake_pe(machine: u16, chars: u16) -> Vec<u8> {
        let mut pe = vec![0u8; 0x200];
        pe[..2].copy_from_slice(b"MZ");
        pe[0x3C..0x40].copy_from_slice(&0x80u32.to_le_bytes());
        pe[0x80..0x84].copy_from_slice(b"PE\0\0");
        pe[0x84..0x86].copy_from_slice(&machine.to_le_bytes());
        pe[0x80 + 22..0x80 + 24].copy_from_slice(&chars.to_le_bytes());
        pe
    }

    #[test]
    fn diagnoses_missing_dll_and_cleans_only_clutter_logs() {
        let dir = tempfile::tempdir().unwrap();
        let syn = dir.path().join("Synaptix");
        fs::create_dir_all(&syn).unwrap();
        fs::write(dir.path().join("RF_Online.bin"), fake_pe(0x014C, 0)).unwrap();
        fs::write(syn.join("EngineReference-runtime-123.log"), b"hello").unwrap();
        fs::write(syn.join("Recreate-probe.log"), b"world!").unwrap();
        fs::write(dir.path().join("temp.part"), b"1234").unwrap();
        fs::write(syn.join("Synaptix.ini"), b"keep").unwrap();

        let rep = diagnose(dir.path(), || true);
        assert!(rep.rf_bin_present && !rep.rf_bin_laa);
        assert_eq!(rep.laa_missing_bins, vec!["RF_Online.bin"]);
        assert!(rep.av_quarantine_suspected && rep.server_reachable);
        assert_eq!((rep.cleanable_files, rep.cleanable_bytes), (3, 15));

        let cleaned = clean_clutter(dir.path());
        assert_eq!((cleaned.deleted_files, cleaned.freed_bytes), (3, 15));
        assert!(syn.join("Synaptix.ini").is_file());
    }

    #[test]
    fn diagnoses_laa_across_multiple_bins() {
        let dir = tempfile::tempdir().unwrap();
        fs::write(dir.path().join("RF_Online_415.bin"), fake_pe(0x014C, 0)).unwrap();
        fs::write(dir.path().join("Reforged Faith Online.bin"), fake_pe(0x8664, 0)).unwrap();
        let rep = diagnose(dir.path(), || false);
        assert!(rep.rf_bin_present && !rep.rf_bin_laa);
        assert_eq!(rep.laa_missing_bins, vec!["RF_Online_415.bin"]);

        fs::write(dir.path().join("RF_Online_415.bin"), fake_pe(0x014C, laa_patch::LAA_FLAG)).unwrap();
        let rep_ok = diagnose(dir.path(), || true);
        assert!(rep_ok.rf_bin_laa && rep_ok.laa_missing_bins.is_empty());
    }
}
