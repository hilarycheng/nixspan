use super::*;
use std::os::fd::{AsFd, AsRawFd, FromRawFd, OwnedFd};
bitflags::bitflags! {
    #[derive(Copy,Clone,Debug,Eq,PartialEq)]
    pub struct OFlag:i32{
        const O_RDONLY=libc::O_RDONLY;
        const O_WRONLY=libc::O_WRONLY;
        const O_RDWR=libc::O_RDWR;
        const O_APPEND=libc::O_APPEND;
        const O_CREAT=libc::O_CREAT;
        const O_TRUNC=libc::O_TRUNC;
        const O_EXCL=libc::O_EXCL;
        const O_DIRECTORY=libc::O_DIRECTORY;
        const O_NOCTTY=libc::O_NOCTTY;
        const O_NONBLOCK=libc::O_NONBLOCK;
        const O_CLOEXEC=libc::O_CLOEXEC;
    }
    pub struct AtFlags:i32{const AT_SYMLINK_NOFOLLOW=libc::AT_SYMLINK_NOFOLLOW;}
}
pub enum FcntlArg {
    F_DUPFD_CLOEXEC(i32),
    F_GETFD,
}
pub fn fcntl(fd: impl AsFd, arg: FcntlArg) -> Result<i32> {
    let n = fd.as_fd().as_raw_fd();
    cvt(unsafe {
        match arg {
            FcntlArg::F_DUPFD_CLOEXEC(min) => libc::fcntl(n, libc::F_DUPFD_CLOEXEC, min),
            FcntlArg::F_GETFD => libc::fcntl(n, libc::F_GETFD),
        }
    })
}
pub fn open<P: NixPath + ?Sized>(path: &P, flags: OFlag, mode: sys::stat::Mode) -> Result<OwnedFd> {
    let fd =
        cvt(path.with_cstr(|s| unsafe { libc::open(s.as_ptr(), flags.bits(), mode.bits()) })?)?;
    Ok(unsafe { OwnedFd::from_raw_fd(fd) })
}
