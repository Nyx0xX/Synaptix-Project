//! Phase S1 — Release Binary Leak Auditor (`scan-binary`).
//!
//! Lives ONLY in the offline operator CLI (`synaptix-sec-cli`), never compiled into the game
//! client binary. Scans release `.exe` / `.dll` binaries for accidental disclosure of developer
//! paths, `.pdb` CodeView records, or private key markers (ASCII + UTF-16LE).

use std::path::Path;

use serde::{Deserialize, Serialize};
use synaptix_shield::ShieldError;

pub const DEFAULT_FORBIDDEN_NEEDLES: &[&str] = &[
    "C:\\Users\\",
    "c:\\users\\",
    "D:\\Coding Zone",
    "d:\\coding zone",
    "Synaptix_Project",
    ".cargo\\registry",
    ".rustup\\toolchains",
    "BEGIN PRIVATE KEY",
    "BEGIN OPENSSH PRIVATE KEY",
    "BEGIN RSA PRIVATE KEY",
    "SYNAPTIX_PRIVATE_KEY",
    "SCRIPT_AES256_ENCRYPTION_KEY",
];

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct LeakFinding {
    pub needle: String,
    pub encoding: String,
    pub offset: usize,
    pub preview: String,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct BinaryLeakReport {
    pub file_size: usize,
    pub findings: Vec<LeakFinding>,
}

impl BinaryLeakReport {
    pub fn is_clean(&self) -> bool {
        self.findings.is_empty()
    }
}

pub fn scan_bytes_for_leaks(
    data: &[u8],
    extra_needles: &[&str],
    check_pdb_paths: bool,
) -> BinaryLeakReport {
    let mut findings = Vec::new();
    let needles = DEFAULT_FORBIDDEN_NEEDLES
        .iter()
        .copied()
        .chain(extra_needles.iter().copied());

    for needle in needles {
        if needle.is_empty() {
            continue;
        }
        let ascii = needle.as_bytes();
        if let Some(pos) = find_subslice(data, ascii) {
            findings.push(LeakFinding {
                needle: needle.to_string(),
                encoding: "ascii".to_string(),
                offset: pos,
                preview: ascii_preview(data, pos, ascii.len()),
            });
        }
        let utf16: Vec<u8> = needle
            .encode_utf16()
            .flat_map(|u| u.to_le_bytes())
            .collect();
        if let Some(pos) = find_subslice(data, &utf16) {
            findings.push(LeakFinding {
                needle: needle.to_string(),
                encoding: "utf16le".to_string(),
                offset: pos,
                preview: needle.to_string(),
            });
        }
    }

    if check_pdb_paths {
        for pdb_needle in [b".pdb\0".as_slice(), b".PDB\0".as_slice()] {
            if let Some(pos) = find_subslice(data, pdb_needle) {
                findings.push(LeakFinding {
                    needle: ".pdb".to_string(),
                    encoding: "ascii".to_string(),
                    offset: pos,
                    preview: ascii_preview(data, pos.saturating_sub(48), 52),
                });
                break;
            }
        }
    }

    BinaryLeakReport {
        file_size: data.len(),
        findings,
    }
}

pub fn scan_file_for_leaks(
    path: &Path,
    extra_needles: &[&str],
    check_pdb_paths: bool,
) -> Result<BinaryLeakReport, ShieldError> {
    let data = std::fs::read(path)?;
    Ok(scan_bytes_for_leaks(&data, extra_needles, check_pdb_paths))
}

fn find_subslice(haystack: &[u8], needle: &[u8]) -> Option<usize> {
    if needle.is_empty() || needle.len() > haystack.len() {
        return None;
    }
    haystack
        .windows(needle.len())
        .position(|window| window == needle)
}

fn ascii_preview(data: &[u8], start: usize, len: usize) -> String {
    let from = start.saturating_sub(12);
    let to = (start.saturating_add(len).saturating_add(24)).min(data.len());
    data[from..to]
        .iter()
        .map(|&b| {
            if (0x20..=0x7E).contains(&b) {
                b as char
            } else {
                '.'
            }
        })
        .collect()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn clean_binary_passes_scan() {
        let clean = b"MZ\x90\x00\x03\x00ReforgedFaithOnline /src/crates/synaptix-shield/src/lib.rs";
        let report = scan_bytes_for_leaks(clean, &[], true);
        assert!(report.is_clean(), "expected clean report, got {:?}", report.findings);
    }

    #[test]
    fn detects_local_path_pdb_and_utf16_leaks() {
        let mut dirty = Vec::new();
        dirty.extend_from_slice(b"panic at C:\\Users\\ASUS\\secret.rs and target\\synaptix.pdb\0");
        let wide: Vec<u8> = "D:\\Coding Zone\\Synaptix_Project"
            .encode_utf16()
            .flat_map(|u| u.to_le_bytes())
            .collect();
        dirty.extend_from_slice(&wide);

        let report = scan_bytes_for_leaks(&dirty, &[], true);
        assert!(!report.is_clean());
        assert!(report.findings.iter().any(|f| f.needle == "C:\\Users\\"));
        assert!(report.findings.iter().any(|f| f.needle == ".pdb"));
        assert!(report
            .findings
            .iter()
            .any(|f| f.needle == "D:\\Coding Zone" && f.encoding == "utf16le"));
    }
}
