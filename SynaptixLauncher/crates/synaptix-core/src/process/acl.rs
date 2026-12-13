//! Restricts a file to SYSTEM, Administrators and its owner (R-S3). `DefaultSet.tmp` holds the
//! account serial and master keys, so ordinary other users on the machine must not read it.
//! The game and the launcher both run elevated as the same user, so they keep full access.
use std::io;
use std::path::Path;

/// Protected DACL (no inherited entries): SYSTEM, Administrators, owner rights - full access.
#[cfg(windows)]
const SDDL: &str = "D:PAI(A;;FA;;;SY)(A;;FA;;;BA)(A;;FA;;;OW)";

#[cfg(windows)]
pub fn restrict_to_owner_and_admins(path: &Path) -> io::Result<()> {
    use std::os::windows::ffi::OsStrExt;
    use std::ptr::{null_mut, null};

    use windows_sys::Win32::Foundation::{LocalFree, ERROR_SUCCESS};
    use windows_sys::Win32::Security::Authorization::{
        ConvertStringSecurityDescriptorToSecurityDescriptorW, SetNamedSecurityInfoW, SDDL_REVISION_1, SE_FILE_OBJECT,
    };
    use windows_sys::Win32::Security::{GetSecurityDescriptorDacl, DACL_SECURITY_INFORMATION, PROTECTED_DACL_SECURITY_INFORMATION};

    let sddl: Vec<u16> = SDDL.encode_utf16().chain(Some(0)).collect();
    let mut name: Vec<u16> = path.as_os_str().encode_wide().collect();
    name.push(0);
    // SAFETY: all buffers are NUL-terminated and outlive the calls; the descriptor is freed with LocalFree.
    unsafe {
        let mut descriptor = null_mut();
        if ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.as_ptr(), SDDL_REVISION_1, &mut descriptor, null_mut()) == 0 {
            return Err(io::Error::last_os_error());
        }
        let (mut present, mut defaulted) = (0, 0);
        let mut dacl = null();
        let ok = GetSecurityDescriptorDacl(descriptor, &mut present, &mut dacl as *mut _ as *mut _, &mut defaulted) != 0;
        let status = if ok && present != 0 {
            SetNamedSecurityInfoW(
                name.as_ptr().cast_mut(),
                SE_FILE_OBJECT,
                DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
                null_mut(),
                null_mut(),
                dacl,
                null(),
            )
        } else {
            1
        };
        LocalFree(descriptor.cast());
        if status != ERROR_SUCCESS {
            return Err(io::Error::from_raw_os_error(status as i32));
        }
    }
    Ok(())
}

#[cfg(not(windows))]
pub fn restrict_to_owner_and_admins(_path: &Path) -> io::Result<()> {
    Ok(())
}

#[cfg(all(test, windows))]
mod tests {
    use super::*;
    use std::process::Command;

    #[test]
    fn removes_ordinary_users_but_keeps_our_own_access() {
        let dir = tempfile::tempdir().unwrap();
        let file = dir.path().join("secret.tmp");
        std::fs::write(&file, b"keys").unwrap();
        restrict_to_owner_and_admins(&file).unwrap();
        let acl = Command::new("icacls").arg(&file).output().unwrap();
        let text = String::from_utf8_lossy(&acl.stdout).to_lowercase();
        assert!(text.contains("system") && text.contains("administrators"), "{text}");
        assert!(!text.contains("builtin\\users") && !text.contains("everyone"), "{text}");
        assert_eq!(std::fs::read(&file).unwrap(), b"keys");
    }
}
