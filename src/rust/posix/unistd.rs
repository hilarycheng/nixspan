use crate::{
    Error, Result,
    fd::{self, AsRawFd},
};
pub fn read(f: impl AsRawFd, buf: &mut [u8]) -> Result<usize> {
    fd::read(f.as_raw_fd(), buf)
}
pub fn write(f: impl AsRawFd, buf: &[u8]) -> Result<usize> {
    fd::write(f.as_raw_fd(), buf)
}
pub fn ttyname(f: impl AsRawFd) -> Result<std::path::PathBuf> {
    if !fd::is_tty(f.as_raw_fd()) {
        return Err(Error::ENOTTY);
    }
    Ok("/dev/tty".into())
}
use crate::{errno::from_io, fs, path};
pub use fd::pipe;
use std::{
    ffi::{CStr, OsString},
    io::{Seek, SeekFrom},
    path::PathBuf,
};
bitflags::bitflags! {
    #[derive(Copy,Clone,Debug,PartialEq,Eq)]
    pub struct AccessFlags:i32{const F_OK=0;const X_OK=1;const W_OK=2;const R_OK=4;}
}
pub trait NarrowPath {
    fn utf8(&self) -> Result<&str>;
}
impl NarrowPath for CStr {
    fn utf8(&self) -> Result<&str> {
        self.to_str().map_err(|_| Error::EILSEQ)
    }
}
impl NarrowPath for std::ffi::OsStr {
    fn utf8(&self) -> Result<&str> {
        self.to_str().ok_or(Error::EILSEQ)
    }
}
pub fn access<P: NarrowPath + ?Sized>(path: &P, mode: AccessFlags) -> Result<()> {
    use windows_sys::Win32::Storage::FileSystem::*;
    let s = path.utf8()?;
    let mut access = FILE_READ_ATTRIBUTES;
    if mode.contains(AccessFlags::R_OK) {
        access |= FILE_READ_DATA
    }
    if mode.contains(AccessFlags::W_OK) {
        access |= FILE_WRITE_DATA
    }
    if mode.contains(AccessFlags::X_OK) {
        if mode.bits() == 1 && path::command(s).is_err() && fs::windows_image(&path::host(s)?).is_some() {
            return Ok(());
        }
        access |= FILE_EXECUTE
    }
    let file = path::lookup(s.as_ref(), |p| fs::inspect(p, access, true)).map_err(from_io)?;
    if mode.contains(AccessFlags::X_OK) && path::command(s).is_err()
        && !file.metadata().map_err(from_io)?.is_dir() {
        let path = path::host(s)?;
        if fs::script_shell(&path).is_none() && fs::windows_image(&path).is_none() {
            return Err(Error::EACCES);
        }
    }
    Ok(())
}
pub fn fchdir(f: impl AsRawFd) -> Result<()> {
    let dir = fd::get(f.as_raw_fd())?;
    if !dir.file.metadata().map_err(from_io)?.is_dir() {
        return Err(Error::ENOTDIR);
    }
    path::env::set_current_dir(fs::resolve(&dir.file)?).map_err(from_io)
}
pub enum Whence {
    SeekCur,
}
pub fn lseek(f: impl AsRawFd, offset: i64, _: Whence) -> Result<i64> {
    let file = fd::get(f.as_raw_fd())?;
    if file.kind != fd::Kind::File {
        return Err(Error::ESPIPE);
    }
    let off = (&file.file)
        .seek(SeekFrom::Current(offset))
        .map_err(from_io)?;
    i64::try_from(off).map_err(|_| Error::EOVERFLOW)
}
macro_rules! ids {
    ($name:ident,$t:ty) => {
        #[derive(Copy, Clone, Debug, PartialEq, Eq, Hash)]
        pub struct $name($t);
        impl $name {
            pub const fn from_raw(id: $t) -> Self {
                Self(id)
            }
            pub const fn as_raw(self) -> $t {
                self.0
            }
        }
        impl std::fmt::Display for $name {
            fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
                self.0.fmt(f)
            }
        }
    };
}
ids!(Pid, i32);
ids!(Uid, u32);
ids!(Gid, u32);
pub fn getpid() -> Pid {
    Pid(std::process::id() as i32)
}
pub fn getpgrp() -> Pid {
    getpid()
}
// Single-user display IDs. File access always uses the original Windows token.
impl Uid {
    pub fn effective() -> Self {
        Self(65534)
    }
}
impl Gid {
    pub fn effective() -> Self {
        Self(65534)
    }
}
pub struct User {
    pub name: String,
    pub uid: Uid,
    pub dir: PathBuf,
}
impl User {
    pub fn from_uid(uid: Uid) -> Result<Option<Self>> {
        if uid != Uid::effective() {
            return Ok(None);
        }
        let name = std::env::var("USERNAME").map_err(|_| Error::ENOENT)?;
        let home = std::env::var_os("USERPROFILE").ok_or(Error::ENOENT)?;
        Ok(Some(Self {
            name,
            uid,
            dir: path::unix(home.as_ref())?,
        }))
    }
    pub fn from_name(name: &str) -> Result<Option<Self>> {
        Ok(Self::from_uid(Uid::effective())?.filter(|u| u.name == name))
    }
}
pub fn gethostname() -> Result<OsString> {
    std::env::var_os("COMPUTERNAME").ok_or(Error::ENOENT)
}
pub fn tcgetpgrp(f: impl AsRawFd) -> Result<Pid> {
    crate::process::foreground(f.as_raw_fd()).map(Pid)
}
pub fn tcsetpgrp(f: impl AsRawFd, p: Pid) -> Result<()> {
    crate::process::give(f.as_raw_fd(), p.0)
}
pub fn setpgid(pid: Pid, pg: Pid) -> Result<()> {
    crate::process::set_group(pid.0, pg.0)
}
