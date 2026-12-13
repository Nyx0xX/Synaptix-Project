use std::ffi::c_void;
use std::os::windows::ffi::OsStrExt;
use std::path::Path;
use std::ptr::{null, null_mut};

use windows_sys::Win32::Foundation::WAIT_OBJECT_0;
use windows_sys::Win32::System::Diagnostics::Debug::WriteProcessMemory;
use windows_sys::Win32::System::LibraryLoader::{GetModuleHandleW, GetProcAddress};
use windows_sys::Win32::System::Memory::{VirtualAllocEx, VirtualFreeEx, MEM_COMMIT, MEM_RELEASE, MEM_RESERVE, PAGE_READWRITE};
use windows_sys::Win32::System::Threading::{CreateRemoteThread, GetExitCodeThread, WaitForSingleObject};

use super::handle::OwnedHandle;
use super::spawn::Suspended;
use super::LaunchError;

const WAIT_MS: u32 = 10_000;

/// Remote buffer holding the DLL path; released on every exit path.
struct RemoteBuffer<'a> {
    process: &'a OwnedHandle,
    ptr: *mut c_void,
}

impl Drop for RemoteBuffer<'_> {
    fn drop(&mut self) {
        // SAFETY: `ptr` was returned by VirtualAllocEx for this process.
        unsafe { VirtualFreeEx(self.process.raw(), self.ptr, 0, MEM_RELEASE) };
    }
}

/// `LoadLibraryW` address in this process. Only meaningful for the target when both
/// processes have the same bitness, which `launch::start` guarantees before calling.
fn load_library_w() -> Result<unsafe extern "system" fn(*mut c_void) -> u32, LaunchError> {
    let name: Vec<u16> = "kernel32.dll".encode_utf16().chain(Some(0)).collect();
    // SAFETY: both strings are NUL-terminated and outlive the calls.
    let proc = unsafe {
        let module = GetModuleHandleW(name.as_ptr());
        if module.is_null() {
            return Err(LaunchError::win("GetModuleHandle"));
        }
        GetProcAddress(module, c"LoadLibraryW".as_ptr().cast())
    };
    match proc {
        // SAFETY: LoadLibraryW has the same shape as a thread start routine (one pointer in, a u32-sized value out).
        Some(f) => Ok(unsafe { std::mem::transmute::<unsafe extern "system" fn() -> isize, unsafe extern "system" fn(*mut c_void) -> u32>(f) }),
        None => Err(LaunchError::win("GetProcAddress")),
    }
}

/// Loads `dll` into the suspended game; every step is checked and a zero module handle is a failure.
pub fn inject(target: &Suspended, dll: &Path) -> Result<(), LaunchError> {
    let path: Vec<u16> = dll.as_os_str().encode_wide().chain(Some(0)).collect();
    let bytes = path.len() * 2;
    let start = load_library_w()?;
    // SAFETY: the allocation, write and thread all use the valid process handle held by `target`.
    unsafe {
        let ptr = VirtualAllocEx(target.process.raw(), null(), bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if ptr.is_null() {
            return Err(LaunchError::win("VirtualAllocEx"));
        }
        let remote = RemoteBuffer { process: &target.process, ptr };
        let mut written = 0usize;
        if WriteProcessMemory(target.process.raw(), remote.ptr, path.as_ptr().cast(), bytes, &mut written) == 0 || written != bytes {
            return Err(LaunchError::win("WriteProcessMemory"));
        }
        let thread = CreateRemoteThread(target.process.raw(), null(), 0, Some(start), remote.ptr, 0, null_mut());
        if thread.is_null() {
            return Err(LaunchError::win("CreateRemoteThread"));
        }
        let thread = OwnedHandle(thread);
        if WaitForSingleObject(thread.raw(), WAIT_MS) != WAIT_OBJECT_0 {
            // Leave the remote buffer allocated if the loader thread may still be reading it.
            std::mem::forget(remote);
            return Err(LaunchError::Message("the injected library did not finish loading in time"));
        }
        let mut code = 0u32;
        if GetExitCodeThread(thread.raw(), &mut code) == 0 {
            return Err(LaunchError::win("GetExitCodeThread"));
        }
        if code == 0 {
            return Err(LaunchError::Message("the game could not load Synaptix.dll"));
        }
    }
    Ok(())
}
