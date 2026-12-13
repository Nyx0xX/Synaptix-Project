use std::os::windows::ffi::OsStrExt;
use std::path::Path;
use std::ptr::null;

use windows_sys::Win32::System::Threading::{
    CreateProcessW, ResumeThread, TerminateProcess, CREATE_SUSPENDED, PROCESS_INFORMATION, STARTUPINFOW,
};

use super::handle::OwnedHandle;
use super::LaunchError;

/// A game process created suspended: nothing in it has run yet.
pub struct Suspended {
    pub process: OwnedHandle,
    thread: OwnedHandle,
}

fn wide(s: &std::ffi::OsStr) -> Vec<u16> {
    s.encode_wide().chain(std::iter::once(0)).collect()
}

/// `"<exe>" start` in `cwd`, suspended (legacy command line).
pub fn spawn_suspended(exe: &Path, cwd: &Path) -> Result<Suspended, LaunchError> {
    let mut cmd = wide(format!("\"{}\" start", exe.display()).as_ref());
    let cwd = wide(cwd.as_os_str());
    // SAFETY: zeroed STARTUPINFOW/PROCESS_INFORMATION are valid initial values; the buffers outlive the call.
    let (ok, pi) = unsafe {
        let mut si: STARTUPINFOW = std::mem::zeroed();
        si.cb = std::mem::size_of::<STARTUPINFOW>() as u32;
        let mut pi: PROCESS_INFORMATION = std::mem::zeroed();
        let ok = CreateProcessW(null(), cmd.as_mut_ptr(), null(), null(), 0, CREATE_SUSPENDED, null(), cwd.as_ptr(), &si, &mut pi);
        (ok != 0, pi)
    };
    if !ok {
        return Err(LaunchError::win("CreateProcess"));
    }
    Ok(Suspended { process: OwnedHandle(pi.hProcess), thread: OwnedHandle(pi.hThread) })
}

impl Suspended {
    pub fn resume(&self) -> Result<(), LaunchError> {
        // SAFETY: the thread handle is valid for the lifetime of `self`.
        if unsafe { ResumeThread(self.thread.raw()) } == u32::MAX {
            return Err(LaunchError::win("ResumeThread"));
        }
        Ok(())
    }

    /// Used when injection failed: the half-started game must not be left running.
    pub fn kill(&self) {
        // SAFETY: the process handle is valid for the lifetime of `self`.
        unsafe { TerminateProcess(self.process.raw(), 1) };
    }
}
