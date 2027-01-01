//! Reads the launcher's message from standard input without ever waiting inside a call: the game
//! asks once per frame. Only an inherited pipe is read; anything else means "no pipe".
use std::time::{Duration, Instant};

use synaptix_protocol::launch_handoff::MAX_HANDOFF_BYTES;

const PATIENCE: Duration = Duration::from_secs(3);

pub enum PipePoll {
    Pending,
    /// No pipe, or a pipe that was closed without a single byte.
    NoMessage,
    /// The writer closed the pipe after sending something.
    Complete,
    Broken(&'static str),
}

pub struct LauncherPipe {
    handle: *mut core::ffi::c_void,
    /// One byte more than the limit, to notice a message that is too long.
    buffer: [u8; MAX_HANDOFF_BYTES + 1],
    received: usize,
    started: Instant,
    /// Clock time of the first bytes: the message's age is judged then, not after the scene has loaded.
    first_read_unix: Option<u64>,
}

fn unix_now() -> u64 {
    std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).map_or(0, |d| d.as_secs())
}

#[cfg(windows)]
mod win {
    use core::ffi::c_void;
    pub const STD_INPUT_HANDLE: u32 = -10i32 as u32;
    pub const FILE_TYPE_PIPE: u32 = 3;
    pub const HANDLE_FLAG_INHERIT: u32 = 1;
    pub const ERROR_BROKEN_PIPE: i32 = 109;

    #[link(name = "kernel32")]
    extern "system" {
        pub fn GetStdHandle(which: u32) -> *mut c_void;
        pub fn SetStdHandle(which: u32, handle: *mut c_void) -> i32;
        pub fn SetHandleInformation(handle: *mut c_void, mask: u32, flags: u32) -> i32;
        pub fn GetFileType(handle: *mut c_void) -> u32;
        pub fn PeekNamedPipe(pipe: *mut c_void, buffer: *mut c_void, size: u32, read: *mut u32, available: *mut u32, left: *mut u32) -> i32;
        pub fn ReadFile(file: *mut c_void, buffer: *mut u8, size: u32, read: *mut u32, overlapped: *mut c_void) -> i32;
        pub fn CloseHandle(handle: *mut c_void) -> i32;
    }
}

impl LauncherPipe {
    #[cfg(windows)]
    pub fn open() -> Option<Self> {
        // SAFETY: both calls only inspect this process's own standard input handle.
        let handle = unsafe { win::GetStdHandle(win::STD_INPUT_HANDLE) };
        if handle.is_null() || handle as isize == -1 || unsafe { win::GetFileType(handle) } != win::FILE_TYPE_PIPE {
            return None;
        }
        // SAFETY: the handle is valid; a program started by the game must not inherit it.
        unsafe { win::SetHandleInformation(handle, win::HANDLE_FLAG_INHERIT, 0) };
        Some(Self { handle, buffer: [0; MAX_HANDOFF_BYTES + 1], received: 0, started: Instant::now(), first_read_unix: None })
    }

    #[cfg(not(windows))]
    pub fn open() -> Option<Self> {
        None
    }

    /// When the message arrived (seconds since 1970).
    pub fn arrived_unix(&self) -> u64 {
        self.first_read_unix.unwrap_or_else(unix_now)
    }

    /// The bytes so far; the whole message after [`PipePoll::Complete`].
    pub fn message(&self) -> &[u8] {
        &self.buffer[..self.received]
    }

    #[cfg(windows)]
    pub fn poll(&mut self) -> PipePoll {
        let mut available = 0u32;
        // SAFETY: a null buffer of size 0 only asks how many bytes are waiting.
        let open = unsafe { win::PeekNamedPipe(self.handle, core::ptr::null_mut(), 0, core::ptr::null_mut(), &mut available, core::ptr::null_mut()) } != 0;
        if !open {
            let closed = std::io::Error::last_os_error().raw_os_error() == Some(win::ERROR_BROKEN_PIPE);
            return match (closed, self.received) {
                (true, 0) => PipePoll::NoMessage,
                (true, _) => PipePoll::Complete,
                (false, _) => PipePoll::Broken("the pipe could not be read"),
            };
        }
        let room = self.buffer.len() - self.received;
        let want = (available as usize).min(room);
        if want > 0 {
            let mut read = 0u32;
            // SAFETY: `want` bytes are waiting, so this returns at once, and they fit the buffer.
            let ok = unsafe { win::ReadFile(self.handle, self.buffer[self.received..].as_mut_ptr(), want as u32, &mut read, core::ptr::null_mut()) } != 0;
            if !ok {
                return PipePoll::Broken("the pipe could not be read");
            }
            self.received += read as usize;
            self.first_read_unix.get_or_insert_with(unix_now);
        }
        if self.received > MAX_HANDOFF_BYTES {
            return PipePoll::Broken("message too long");
        }
        if self.started.elapsed() >= PATIENCE {
            return PipePoll::Broken("the message did not arrive in time");
        }
        PipePoll::Pending
    }

    #[cfg(not(windows))]
    pub fn poll(&mut self) -> PipePoll {
        PipePoll::NoMessage
    }
}

impl Drop for LauncherPipe {
    fn drop(&mut self) {
        for byte in &mut self.buffer {
            // SAFETY: a valid reference; volatile so that the wipe is not optimised away.
            unsafe { core::ptr::write_volatile(byte, 0) };
        }
        #[cfg(windows)]
        // SAFETY: the handle belongs to this process and is not used after this.
        unsafe {
            win::SetStdHandle(win::STD_INPUT_HANDLE, core::ptr::null_mut());
            win::CloseHandle(self.handle);
        }
    }
}
