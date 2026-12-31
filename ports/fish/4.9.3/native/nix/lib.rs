//! Nixspan's Native Unix API for the Fish dependency graph.
#![allow(non_camel_case_types, non_snake_case)]
use std::ffi::{CStr, CString, OsStr};
use std::os::unix::ffi::OsStrExt;
use std::path::{Path, PathBuf};

pub mod errno;
pub mod fcntl;
pub mod sys;
pub mod unistd;
pub use errno::Errno as Error;
pub type Result<T> = std::result::Result<T, Error>;

fn cvt(n: i32) -> Result<i32> {
    if n < 0 { Err(Error::last()) } else { Ok(n) }
}

// getrandom 0.4's custom backend. The Native call returns at most 64 KiB.
#[unsafe(no_mangle)]
unsafe fn __getrandom_v03_custom(
    mut dest: *mut u8,
    mut len: usize,
) -> std::result::Result<(), getrandom::Error> {
    while len > 0 {
        let n = unsafe { libc::getrandom(dest.cast(), len, 0) };
        if n < 0 && Error::last() == Error::EINTR {
            continue;
        }
        if n <= 0 || n as usize > len {
            return Err(getrandom::Error::UNEXPECTED);
        }
        len -= n as usize;
        dest = unsafe { dest.add(n as usize) };
    }
    Ok(())
}

pub trait NixPath {
    fn bytes(&self) -> &[u8];
    fn is_empty(&self) -> bool {
        self.bytes().is_empty()
    }
    fn with_cstr<T>(&self, f: impl FnOnce(&CStr) -> T) -> Result<T> {
        let path = CString::new(self.bytes()).map_err(|_| Error::EINVAL)?;
        Ok(f(&path))
    }
}
impl NixPath for CStr {
    fn bytes(&self) -> &[u8] {
        self.to_bytes()
    }
    fn with_cstr<T>(&self, f: impl FnOnce(&CStr) -> T) -> Result<T> {
        Ok(f(self))
    }
}
impl NixPath for CString {
    fn bytes(&self) -> &[u8] {
        self.as_bytes()
    }
}
impl NixPath for OsStr {
    fn bytes(&self) -> &[u8] {
        self.as_bytes()
    }
}
impl NixPath for Path {
    fn bytes(&self) -> &[u8] {
        self.as_os_str().as_bytes()
    }
}
impl NixPath for PathBuf {
    fn bytes(&self) -> &[u8] {
        self.as_os_str().as_bytes()
    }
}
impl NixPath for str {
    fn bytes(&self) -> &[u8] {
        self.as_bytes()
    }
}
