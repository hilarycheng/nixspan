use std::{fmt, io};
#[repr(i32)]
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum Errno {
    UnknownErrno = 0,
    EPERM = libc::EPERM,
    ENOENT = libc::ENOENT,
    ESRCH = libc::ESRCH,
    EINTR = libc::EINTR,
    EIO = libc::EIO,
    E2BIG = libc::E2BIG,
    ENOEXEC = libc::ENOEXEC,
    EBADF = libc::EBADF,
    ECHILD = libc::ECHILD,
    EAGAIN = libc::EAGAIN,
    ENOMEM = libc::ENOMEM,
    EACCES = libc::EACCES,
    EEXIST = libc::EEXIST,
    ENODEV = libc::ENODEV,
    ENOTDIR = libc::ENOTDIR,
    EISDIR = libc::EISDIR,
    EINVAL = libc::EINVAL,
    ENFILE = libc::ENFILE,
    EMFILE = libc::EMFILE,
    ENOTTY = libc::ENOTTY,
    ETXTBSY = libc::ETXTBSY,
    EPIPE = libc::EPIPE,
    ENAMETOOLONG = libc::ENAMETOOLONG,
    ELOOP = libc::ELOOP,
    ENOTSUP = libc::ENOTSUP,
    ENOSYS = libc::ENOSYS,
    ESPIPE = libc::ESPIPE,
}
impl Errno {
    pub const EWOULDBLOCK: Self = Self::EAGAIN;
    pub fn desc(self) -> &'static str {
        unsafe { std::ffi::CStr::from_ptr(libc::strerror(self as i32)) }
            .to_str()
            .unwrap_or("Unknown error")
    }
    pub fn from_raw(n: i32) -> Self {
        use Errno::*;
        [
            UnknownErrno,
            EPERM,
            ENOENT,
            ESRCH,
            EINTR,
            EIO,
            E2BIG,
            ENOEXEC,
            EBADF,
            ECHILD,
            EAGAIN,
            ENOMEM,
            EACCES,
            EEXIST,
            ENODEV,
            ENOTDIR,
            EISDIR,
            EINVAL,
            ENFILE,
            EMFILE,
            ENOTTY,
            ETXTBSY,
            EPIPE,
            ENAMETOOLONG,
            ELOOP,
            ENOTSUP,
            ENOSYS,
            ESPIPE,
        ]
        .into_iter()
        .find(|e| *e as i32 == n)
        .unwrap_or(EIO)
    }
    pub fn last_raw() -> i32 {
        unsafe { *libc::_errno() }
    }
    pub fn last() -> Self {
        Self::from_raw(Self::last_raw())
    }
    pub fn set_raw(n: i32) {
        unsafe { *libc::_errno() = n }
    }
    pub fn set(self) {
        Self::set_raw(self as i32)
    }
}
impl fmt::Display for Errno {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        io::Error::from(*self).fmt(f)
    }
}
impl std::error::Error for Errno {}
impl From<Errno> for io::Error {
    fn from(e: Errno) -> Self {
        Self::from_raw_os_error(e as i32)
    }
}
impl TryFrom<io::Error> for Errno {
    type Error = io::Error;
    fn try_from(e: io::Error) -> Result<Self, Self::Error> {
        e.raw_os_error().map(Self::from_raw).ok_or(e)
    }
}
