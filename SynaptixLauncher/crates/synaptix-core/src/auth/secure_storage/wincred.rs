//! Windows Credential Manager backend (generic credential, per-user, local machine only).
use std::ptr::null_mut;

use windows_sys::Win32::Foundation::{GetLastError, ERROR_NOT_FOUND};
use windows_sys::Win32::Security::Credentials::{
    CredDeleteW, CredFree, CredReadW, CredWriteW, CREDENTIALW, CRED_PERSIST_LOCAL_MACHINE, CRED_TYPE_GENERIC,
};
use zeroize::Zeroize;

use super::{CredentialStore, StoreError};
use crate::auth::credentials::{Credentials, Secret};

const TARGET: &str = "SynaptixLauncher/Login";

fn slot_target(account: &str) -> String {
    format!("SynaptixLauncher/Account/{}", account.trim().to_ascii_lowercase())
}

fn wide(s: &str) -> Vec<u16> {
    s.encode_utf16().chain(std::iter::once(0)).collect()
}

fn from_wide(p: *const u16) -> String {
    if p.is_null() {
        return String::new();
    }
    let mut len = 0;
    while unsafe { *p.add(len) } != 0 {
        len += 1;
    }
    String::from_utf16_lossy(unsafe { std::slice::from_raw_parts(p, len) })
}

fn read_target(target_name: &str) -> Result<Option<Credentials>, StoreError> {
    let target = wide(target_name);
    let mut found: *mut CREDENTIALW = null_mut();
    if unsafe { CredReadW(target.as_ptr(), CRED_TYPE_GENERIC, 0, &mut found) } == 0 {
        let code = unsafe { GetLastError() };
        return if code == ERROR_NOT_FOUND { Ok(None) } else { Err(StoreError(format!("CredReadW {code}"))) };
    }
    let cred = unsafe { &*found };
    let blob = if cred.CredentialBlob.is_null() {
        &[][..]
    } else {
        unsafe { std::slice::from_raw_parts(cred.CredentialBlob, cred.CredentialBlobSize as usize) }
    };
    let mut raw_vec = blob.to_vec();
    let res = String::from_utf8(raw_vec.clone())
        .map(|pw| Credentials { account: from_wide(cred.UserName), password: Secret::new(pw) })
        .map_err(|_| StoreError("stored password is not UTF-8".into()));
    raw_vec.zeroize();
    unsafe { CredFree(found.cast()) };
    res.map(Some)
}

fn write_target(target_name: &str, account: &str, password: &Secret) -> Result<(), StoreError> {
    let mut target = wide(target_name);
    let mut user = wide(account);
    let mut blob = password.expose().as_bytes().to_vec();
    let cred = CREDENTIALW {
        Flags: 0,
        Type: CRED_TYPE_GENERIC,
        TargetName: target.as_mut_ptr(),
        Comment: null_mut(),
        LastWritten: unsafe { std::mem::zeroed() },
        CredentialBlobSize: blob.len() as u32,
        CredentialBlob: blob.as_mut_ptr(),
        Persist: CRED_PERSIST_LOCAL_MACHINE,
        AttributeCount: 0,
        Attributes: null_mut(),
        TargetAlias: null_mut(),
        UserName: user.as_mut_ptr(),
    };
    let ok = unsafe { CredWriteW(&cred, 0) } != 0;
    let code = unsafe { GetLastError() };
    blob.zeroize();
    if ok { Ok(()) } else { Err(StoreError(format!("CredWriteW {code}"))) }
}

fn delete_target(target_name: &str) -> Result<(), StoreError> {
    let target = wide(target_name);
    if unsafe { CredDeleteW(target.as_ptr(), CRED_TYPE_GENERIC, 0) } == 0 {
        let code = unsafe { GetLastError() };
        if code != ERROR_NOT_FOUND {
            return Err(StoreError(format!("CredDeleteW {code}")));
        }
    }
    Ok(())
}

#[derive(Default)]
pub struct WindowsStore;

impl WindowsStore {
    pub fn new() -> Self {
        Self
    }
}

impl CredentialStore for WindowsStore {
    fn load(&self) -> Result<Option<Credentials>, StoreError> {
        read_target(TARGET)
    }

    fn save(&self, account: &str, password: &Secret) -> Result<(), StoreError> {
        write_target(TARGET, account, password)
    }

    fn clear(&self) -> Result<(), StoreError> {
        delete_target(TARGET)
    }

    fn load_for(&self, account: &str) -> Result<Option<Secret>, StoreError> {
        Ok(read_target(&slot_target(account))?.map(|c| c.password))
    }

    fn save_for(&self, account: &str, password: &Secret) -> Result<(), StoreError> {
        write_target(&slot_target(account), account, password)
    }

    fn delete_for(&self, account: &str) -> Result<(), StoreError> {
        delete_target(&slot_target(account))
    }
}
