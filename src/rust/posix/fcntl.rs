use crate::{
    Error, Result, c,
    errno::from_io,
    fd::{self, *},
    fs::{OpenOptions, ext::OpenOptionsExt},
    sys::stat::Mode,
};
use std::ffi::CStr;
bitflags::bitflags! {
    #[derive(Copy,Clone,Debug,Default,PartialEq,Eq)]
    pub struct OFlag:i32{
        const O_RDONLY=c::O_RDONLY;
        const O_WRONLY=c::O_WRONLY;
        const O_RDWR=c::O_RDWR;
        const O_TRUNC=c::O_TRUNC;
        const O_APPEND=c::O_APPEND;
        const O_CREAT=c::O_CREAT;
        const O_EXCL=c::O_EXCL;
        const O_NONBLOCK=c::O_NONBLOCK;
        const O_DIRECTORY=c::O_DIRECTORY;
        const O_CLOEXEC=0x100000;
        const O_NOCTTY=0x200000;
    }
    #[derive(Default)]
    pub struct AtFlags:i32{}
}
#[allow(non_camel_case_types)]
pub enum FcntlArg {
    F_DUPFD_CLOEXEC(i32),
}
pub fn fcntl(fd: impl AsRawFd, op: FcntlArg) -> Result<i32> {
    match op {
        FcntlArg::F_DUPFD_CLOEXEC(min) => fd::control(fd.as_raw_fd(), c::F_DUPFD_CLOEXEC, min),
    }
}
pub fn open(path: &CStr, flags: OFlag, mode: Mode) -> Result<OwnedFd> {
    let path = path.to_str().map_err(|_| Error::EILSEQ)?;
    let read = !flags.contains(OFlag::O_WRONLY);
    let write = flags.intersects(OFlag::O_RDWR | OFlag::O_WRONLY);
    if flags.contains(OFlag::O_RDWR | OFlag::O_WRONLY) {
        return Err(Error::EINVAL);
    }
    let fd = if path == "/dev/tty" {
        if write || !fd::is_tty(0) {
            return Err(Error::ENOTTY);
        }
        let file = fd::get(0)?.file.try_clone().map_err(from_io)?;
        fd::register(file, Kind::ConsoleIn, c::O_RDONLY, true)?
    } else {
        OpenOptions::new()
            .read(read)
            .write(write)
            .append(write && flags.contains(OFlag::O_APPEND))
            .create(flags.contains(OFlag::O_CREAT))
            .create_new(flags.contains(OFlag::O_EXCL | OFlag::O_CREAT))
            .truncate(flags.contains(OFlag::O_TRUNC))
            .directory(flags.contains(OFlag::O_DIRECTORY))
            .mode(mode.bits())
            .open(path)
            .map_err(from_io)?
            .into()
    };
    if flags.contains(OFlag::O_NONBLOCK) {
        let raw = fd.as_raw_fd();
        fd::control(raw, c::F_SETFL, fd::get(raw)?.flags() | c::O_NONBLOCK)?;
    }
    if !flags.contains(OFlag::O_CLOEXEC) {
        fd::control(fd.as_raw_fd(), c::F_SETFD, 0)?;
    }
    Ok(fd)
}
