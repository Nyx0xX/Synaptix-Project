//! Sets the Large-Address-Aware flag in the game executable's PE header (R-A5).
//! The legacy launcher did this blindly on every start; here the header is validated, the
//! original is backed up once, and nothing is written when the flag is already set.
use std::fs;
use std::io::{Read, Seek, SeekFrom, Write};
use std::path::{Path, PathBuf};

use super::safe_fs;

pub const LAA_FLAG: u16 = 0x0020;
/// COFF `Characteristics` sits 22 bytes after the `PE\0\0` signature starts.
const CHARACTERISTICS_FROM_PE: usize = 4 + 18;
const HEADER_WINDOW: usize = 4096;

#[derive(Debug, thiserror::Error)]
pub enum LaaError {
    #[error("not a PE executable: {0}")]
    NotPe(&'static str),
    #[error("cannot patch {path}: {source}")]
    Io { path: PathBuf, source: std::io::Error },
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum LaaState {
    AlreadySet,
    Patched,
}

fn io(path: &Path) -> impl FnOnce(std::io::Error) -> LaaError + '_ {
    move |source| LaaError::Io { path: path.to_path_buf(), source }
}

/// File offset of the characteristics word, validated against the DOS and PE signatures.
pub fn characteristics_offset(head: &[u8]) -> Result<usize, LaaError> {
    if head.len() < 0x40 || head.get(..2) != Some(b"MZ") {
        return Err(LaaError::NotPe("missing MZ header"));
    }
    let pe = u32::from_le_bytes([head[0x3C], head[0x3D], head[0x3E], head[0x3F]]) as usize;
    let at = pe.checked_add(CHARACTERISTICS_FROM_PE).ok_or(LaaError::NotPe("bad PE offset"))?;
    let end = at.checked_add(2).ok_or(LaaError::NotPe("bad PE offset"))?;
    if end > head.len() {
        return Err(LaaError::NotPe("PE header outside the first 4 KiB"));
    }
    let pe_end = pe.checked_add(4).ok_or(LaaError::NotPe("bad PE offset"))?;
    if head.get(pe..pe_end) != Some(b"PE\0\0") {
        return Err(LaaError::NotPe("missing PE signature"));
    }
    Ok(at)
}

pub const MACHINE_X86: u16 = 0x014C;
pub const MACHINE_X64: u16 = 0x8664;

fn read_pe_head(exe: &Path) -> Result<Vec<u8>, LaaError> {
    let mut head = vec![0u8; HEADER_WINDOW];
    let read = safe_fs::open_read_no_reparse(exe).and_then(|mut f| f.read(&mut head)).map_err(io(exe))?;
    head.truncate(read);
    Ok(head)
}

/// COFF `Machine` field of the executable (`0x14C` = x86, `0x8664` = x64).
pub fn pe_machine(exe: &Path) -> Result<u16, LaaError> {
    let head = read_pe_head(exe)?;
    let at = characteristics_offset(&head)? - (CHARACTERISTICS_FROM_PE - 4);
    Ok(u16::from_le_bytes([head[at], head[at + 1]]))
}

/// Returns true when the PE executable has `IMAGE_FILE_LARGE_ADDRESS_AWARE` (`0x0020`) set.
pub fn has_laa(exe: &Path) -> Result<bool, LaaError> {
    let head = read_pe_head(exe)?;
    let at = characteristics_offset(&head)?;
    Ok((u16::from_le_bytes([head[at], head[at + 1]]) & LAA_FLAG) != 0)
}

/// Makes sure `exe` carries the LAA flag; keeps `<exe>.bak` of the untouched original.
pub fn ensure_laa(exe: &Path) -> Result<LaaState, LaaError> {
    let head = read_pe_head(exe)?;
    let at = characteristics_offset(&head)?;
    let flags = u16::from_le_bytes([head[at], head[at + 1]]);
    if flags & LAA_FLAG != 0 {
        return Ok(LaaState::AlreadySet);
    }
    let mut backup = exe.as_os_str().to_owned();
    backup.push(".bak");
    let backup = PathBuf::from(backup);
    safe_fs::reject_reparse_point(&backup).map_err(io(&backup))?;
    if !backup.exists() {
        fs::copy(exe, &backup).map_err(io(&backup))?;
    }
    let mut f = safe_fs::open_write_no_reparse(exe, false, false, false).map_err(io(exe))?;
    f.seek(SeekFrom::Start(at as u64)).map_err(io(exe))?;
    f.write_all(&(flags | LAA_FLAG).to_le_bytes()).map_err(io(exe))?;
    Ok(LaaState::Patched)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn fake_pe(flags: u16) -> Vec<u8> {
        let mut b = vec![0u8; 0x200];
        b[..2].copy_from_slice(b"MZ");
        b[0x3C..0x40].copy_from_slice(&0x80u32.to_le_bytes());
        b[0x80..0x84].copy_from_slice(b"PE\0\0");
        b[0x80 + 22..0x80 + 24].copy_from_slice(&flags.to_le_bytes());
        b[0x100] = 0xAB; // payload that must stay untouched
        b
    }

    #[test]
    fn patches_once_and_keeps_a_backup() {
        let dir = tempfile::tempdir().unwrap();
        let exe = dir.path().join("RF_Online.bin");
        fs::write(&exe, fake_pe(0x0102)).unwrap();
        assert!(!has_laa(&exe).unwrap());
        assert_eq!(ensure_laa(&exe).unwrap(), LaaState::Patched);
        assert!(has_laa(&exe).unwrap());
        let after = fs::read(&exe).unwrap();
        assert_eq!(u16::from_le_bytes([after[0x96], after[0x97]]), 0x0122);
        assert_eq!(after[0x100], 0xAB);
        assert_eq!(fs::read(dir.path().join("RF_Online.bin.bak")).unwrap(), fake_pe(0x0102));
        assert_eq!(ensure_laa(&exe).unwrap(), LaaState::AlreadySet);
    }

    #[test]
    fn leaves_an_existing_backup_alone() {
        let dir = tempfile::tempdir().unwrap();
        let exe = dir.path().join("g.bin");
        fs::write(&exe, fake_pe(0)).unwrap();
        fs::write(dir.path().join("g.bin.bak"), b"older").unwrap();
        ensure_laa(&exe).unwrap();
        assert_eq!(fs::read(dir.path().join("g.bin.bak")).unwrap(), b"older");
    }

    #[test]
    fn already_set_does_not_touch_the_file() {
        let dir = tempfile::tempdir().unwrap();
        let exe = dir.path().join("g.bin");
        fs::write(&exe, fake_pe(LAA_FLAG)).unwrap();
        assert_eq!(ensure_laa(&exe).unwrap(), LaaState::AlreadySet);
        assert!(!dir.path().join("g.bin.bak").exists());
    }

    #[test]
    fn rejects_files_that_are_not_pe() {
        let mut no_mz = fake_pe(0);
        no_mz[0] = b'X';
        let mut no_pe = fake_pe(0);
        no_pe[0x80] = b'X';
        let mut far = fake_pe(0);
        far[0x3C..0x40].copy_from_slice(&0xFFFF_FFF0u32.to_le_bytes());
        for bad in [no_mz, no_pe, far, vec![0; 8]] {
            assert!(characteristics_offset(&bad).is_err());
        }
    }

    #[test]
    fn reads_the_machine_type() {
        let dir = tempfile::tempdir().unwrap();
        let exe = dir.path().join("g.bin");
        let mut b = fake_pe(0);
        b[0x84..0x86].copy_from_slice(&MACHINE_X86.to_le_bytes());
        fs::write(&exe, b).unwrap();
        assert_eq!(pe_machine(&exe).unwrap(), MACHINE_X86);
    }

    #[test]
    fn missing_file_is_an_io_error() {
        let dir = tempfile::tempdir().unwrap();
        assert!(matches!(ensure_laa(&dir.path().join("nope")), Err(LaaError::Io { .. })));
    }

    #[test]
    fn checked_offset_rejects_overflow_values() {
        let mut pe = fake_pe(0);
        pe[0x3C..0x40].copy_from_slice(&0xFFFF_FFFEu32.to_le_bytes());
        assert!(characteristics_offset(&pe).is_err());
    }
}
