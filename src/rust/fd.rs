// Shared descriptor vocabulary for Native images and the Windows std checks.
pub type RawFd = i32;

#[derive(Clone, Copy)]
pub struct Fd(RawFd);

impl Fd {
    pub const fn new(fd: RawFd) -> Self {
        Self(fd)
    }
}

pub trait AsRawFd {
    fn as_raw_fd(&self) -> RawFd;
}

impl AsRawFd for Fd {
    fn as_raw_fd(&self) -> RawFd {
        self.0
    }
}

impl AsRawFd for RawFd {
    fn as_raw_fd(&self) -> RawFd {
        *self
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Error {
    Interrupted,
    WouldBlock,
    #[cfg(not(nixspan_native))]
    Unsupported,
    #[cfg(not(nixspan_native))]
    TooManyFiles,
    BadFd,
    Io(i32),
}

pub type Result<T> = core::result::Result<T, Error>;

#[cfg(not(nixspan_native))]
pub mod pipes {
    include!(concat!(env!("NIXSPAN_RUST_SDK"), "/pipe.rs"));
}

#[cfg(not(nixspan_native))]
mod backend {
    use super::*;
    use std::io::{self, IsTerminal, Read, Write};

    pub const STDOUT_FILENO: RawFd = 1;
    pub const STDERR_FILENO: RawFd = 2;

    pub(super) fn error(e: io::Error) -> Error {
        match e.kind() {
            io::ErrorKind::Interrupted => Error::Interrupted,
            io::ErrorKind::WouldBlock => Error::WouldBlock,
            _ => Error::Io(e.raw_os_error().unwrap_or(-1)),
        }
    }

    // Never reinterpret a Unix descriptor number as a Windows handle.
    pub fn read(fd: RawFd, buf: &mut [u8]) -> Result<usize> {
        if fd != 0 {
            return pipes::read(fd, buf);
        }
        io::stdin().lock().read(buf).map_err(error)
    }

    pub fn write(fd: RawFd, buf: &[u8]) -> Result<usize> {
        match fd {
            STDOUT_FILENO => io::stdout().lock().write_all(buf).map_err(error)?,
            STDERR_FILENO => io::stderr().lock().write_all(buf).map_err(error)?,
            _ => return pipes::write(fd, buf),
        }
        Ok(buf.len())
    }

    pub fn ttyname(fd: Fd) -> Result<std::path::PathBuf> {
        if fd.0 == 0 && io::stdin().is_terminal() {
            Ok("CONIN$".into())
        } else {
            Err(Error::Unsupported)
        }
    }

    // No Nixspan controlling terminal is attached to a standalone Win32 binary.
    pub fn foreground(_: RawFd) -> Result<i32> {
        Err(Error::Unsupported)
    }
    pub fn restore(_: RawFd, _: i32) -> Result<()> {
        Err(Error::Unsupported)
    }
}

#[cfg(nixspan_native)]
mod backend {
    use super::*;
    mod abi {
        unsafe extern "C" {
            pub fn read(fd: i32, bytes: *mut u8, count: usize) -> isize;
            pub fn write(fd: i32, bytes: *const u8, count: usize) -> isize;
            pub fn _errno() -> *mut i32;
            pub fn tcgetpgrp(fd: i32) -> i32;
            pub fn tcsetpgrp(fd: i32, group: i32) -> i32;
        }
    }

    fn error() -> Error {
        // SAFETY: Nixspan's error slot is live for this single-threaded image.
        match unsafe { *abi::_errno() } {
            4 => Error::Interrupted,
            9 => Error::BadFd,
            11 => Error::WouldBlock,
            e => Error::Io(e),
        }
    }

    pub fn read(fd: RawFd, buf: &mut [u8]) -> Result<usize> {
        // SAFETY: the exclusive slice is live through this synchronous call.
        let n = unsafe { abi::read(fd, buf.as_mut_ptr(), buf.len()) };
        if n < 0 {
            return Err(error());
        }
        if n as usize > buf.len() {
            return Err(Error::Io(5));
        }
        Ok(n as usize)
    }

    pub fn write(fd: RawFd, buf: &[u8]) -> Result<usize> {
        // SAFETY: no pointer escapes the synchronous call.
        let n = unsafe { abi::write(fd, buf.as_ptr(), buf.len()) };
        if n < 0 {
            return Err(error());
        }
        if n as usize > buf.len() || (n == 0 && !buf.is_empty()) {
            return Err(Error::Io(5));
        }
        Ok(n as usize)
    }

    pub fn foreground(fd: RawFd) -> Result<i32> {
        let group = unsafe { abi::tcgetpgrp(fd) };
        if group < 0 { Err(error()) } else { Ok(group) }
    }

    pub fn restore(fd: RawFd, group: i32) -> Result<()> {
        if unsafe { abi::tcsetpgrp(fd, group) } < 0 {
            Err(error())
        } else {
            Ok(())
        }
    }
}
pub use backend::*;

#[cfg(nixspan_native)]
pub mod pipes {
    pub const POLLIN: i16 = 1;
    pub const POLLHUP: i16 = 16;

    #[repr(C)]
    #[allow(non_camel_case_types)]
    pub struct pollfd {
        pub fd: i32,
        pub events: i16,
        pub revents: i16,
    }

    pub fn poll_for_fish(fds: &mut [pollfd], timeout: i32) -> i32 {
        unsafe extern "C" {
            fn poll(fds: *mut pollfd, count: u32, timeout: i32) -> i32;
        }
        let Ok(count) = u32::try_from(fds.len()) else {
            return -1;
        };
        // SAFETY: the SDK checks the descriptor count and borrows the slice synchronously.
        unsafe { poll(fds.as_mut_ptr(), count, timeout) }
    }
}
