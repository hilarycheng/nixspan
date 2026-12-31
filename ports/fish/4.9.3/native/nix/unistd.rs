use super::*;
use std::ffi::OsString;
use std::os::fd::{AsFd, AsRawFd, FromRawFd, OwnedFd};
use std::os::unix::ffi::OsStringExt;

pub fn read(fd: impl AsFd, buf: &mut [u8]) -> Result<usize> {
    let n = unsafe { libc::read(fd.as_fd().as_raw_fd(), buf.as_mut_ptr().cast(), buf.len()) };
    usize::try_from(n).map_err(|_| Error::last())
}
pub fn write(fd: impl AsFd, buf: &[u8]) -> Result<usize> {
    let n = unsafe { libc::write(fd.as_fd().as_raw_fd(), buf.as_ptr().cast(), buf.len()) };
    usize::try_from(n).map_err(|_| Error::last())
}
pub fn ttyname(fd: impl AsFd) -> Result<PathBuf> {
    let p = unsafe { libc::ttyname(fd.as_fd().as_raw_fd()) };
    if p.is_null() {
        return Err(Error::last());
    }
    Ok(PathBuf::from(OsStr::from_bytes(
        unsafe { CStr::from_ptr(p) }.to_bytes(),
    )))
}
pub fn mkdtemp(path: &Path) -> Result<PathBuf> {
    let mut p = CString::new(path.bytes())
        .map_err(|_| Error::EINVAL)?
        .into_bytes_with_nul();
    if unsafe { libc::mkdtemp(p.as_mut_ptr().cast()) }.is_null() {
        return Err(Error::last());
    }
    p.pop();
    Ok(OsString::from_vec(p).into())
}

macro_rules! id {
    ($name:ident,$t:ty) => {
        #[derive(Clone, Copy, Debug, Eq, PartialEq, Hash, PartialOrd, Ord)]
        pub struct $name($t);
        impl $name {
            pub const fn from_raw(v: $t) -> Self {
                Self(v)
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
        impl From<$name> for $t {
            fn from(id: $name) -> $t {
                id.0
            }
        }
    };
}
id!(Pid, libc::pid_t);
id!(Uid, libc::uid_t);
id!(Gid, libc::gid_t);
impl Uid {
    pub fn effective() -> Self {
        Self(unsafe { libc::geteuid() })
    }
}
impl Gid {
    pub fn effective() -> Self {
        Self(unsafe { libc::getegid() })
    }
}
pub fn getuid() -> Uid {
    Uid(unsafe { libc::getuid() })
}
pub fn getpid() -> Pid {
    Pid(unsafe { libc::getpid() })
}
pub fn getpgrp() -> Pid {
    Pid(unsafe { libc::getpgrp() })
}
pub fn setpgid(pid: Pid, pgid: Pid) -> Result<()> {
    cvt(unsafe { libc::setpgid(pid.0, pgid.0) }).map(drop)
}
pub fn tcgetpgrp(fd: impl AsFd) -> Result<Pid> {
    cvt(unsafe { libc::tcgetpgrp(fd.as_fd().as_raw_fd()) }).map(Pid)
}
pub fn tcsetpgrp(fd: impl AsFd, pgid: Pid) -> Result<()> {
    cvt(unsafe { libc::tcsetpgrp(fd.as_fd().as_raw_fd(), pgid.0) }).map(drop)
}
pub fn gethostname() -> Result<OsString> {
    let mut dst = [0u8; 256];
    cvt(unsafe { libc::gethostname(dst.as_mut_ptr().cast(), dst.len()) })?;
    let name = CStr::from_bytes_until_nul(&dst).map_err(|_| Error::ENAMETOOLONG)?;
    Ok(OsStr::from_bytes(name.to_bytes()).to_owned())
}
pub struct User {
    pub uid: Uid,
    pub name: String,
    pub dir: PathBuf,
}
impl User {
    fn lookup(f: impl FnOnce() -> *mut libc::passwd) -> Result<Option<Self>> {
        static LOCK: std::sync::Mutex<()> = std::sync::Mutex::new(());
        let _lock = LOCK.lock().unwrap();
        Error::set_raw(0);
        let Some(p) = (unsafe { f().as_ref() }) else {
            return match Error::last() {
                Error::UnknownErrno | Error::ENOENT => Ok(None),
                e => Err(e),
            };
        };
        Ok(Some(Self {
            uid: Uid(p.pw_uid),
            name: unsafe { CStr::from_ptr(p.pw_name) }
                .to_string_lossy()
                .into_owned(),
            dir: OsStr::from_bytes(unsafe { CStr::from_ptr(p.pw_dir) }.to_bytes()).into(),
        }))
    }
    pub fn from_name(name: &str) -> Result<Option<Self>> {
        name.with_cstr(|s| Self::lookup(|| unsafe { libc::getpwnam(s.as_ptr()) }))?
    }
    pub fn from_uid(uid: Uid) -> Result<Option<Self>> {
        Self::lookup(|| unsafe { libc::getpwuid(uid.0) })
    }
}
bitflags::bitflags! {
    #[derive(Copy,Clone,Debug,Eq,PartialEq)]
    pub struct AccessFlags:i32{
        const F_OK=libc::F_OK;
        const X_OK=libc::X_OK;
        const W_OK=libc::W_OK;
        const R_OK=libc::R_OK;
    }
}
pub fn access<P: NixPath + ?Sized>(path: &P, flags: AccessFlags) -> Result<()> {
    cvt(path.with_cstr(|p| unsafe { libc::access(p.as_ptr(), flags.bits()) })?).map(drop)
}
pub fn fchdir(fd: impl AsFd) -> Result<()> {
    cvt(unsafe { libc::fchdir(fd.as_fd().as_raw_fd()) }).map(drop)
}
pub fn mkdir<P: NixPath + ?Sized>(path: &P, mode: sys::stat::Mode) -> Result<()> {
    cvt(path.with_cstr(|p| unsafe { libc::mkdir(p.as_ptr(), mode.bits()) })?).map(drop)
}
pub fn mkfifo<P: NixPath + ?Sized>(path: &P, mode: sys::stat::Mode) -> Result<()> {
    cvt(path.with_cstr(|p| unsafe { libc::mkfifo(p.as_ptr(), mode.bits()) })?).map(drop)
}
pub enum Whence {
    SeekCur = libc::SEEK_CUR as isize,
}
pub fn lseek(fd: impl AsFd, offset: libc::off_t, whence: Whence) -> Result<libc::off_t> {
    let n = unsafe { libc::lseek(fd.as_fd().as_raw_fd(), offset, whence as i32) };
    if n < 0 { Err(Error::last()) } else { Ok(n) }
}
pub fn pipe() -> Result<(OwnedFd, OwnedFd)> {
    // Fish reserves 0..9 for user redirections. Allocate both ends above
    // that range instead of duplicating and then closing both handles.
    let mut ends = [-1; 2];
    cvt(unsafe { libc::nx_pipe_above(ends.as_mut_ptr(), 10) })?;
    Ok(unsafe { (OwnedFd::from_raw_fd(ends[0]), OwnedFd::from_raw_fd(ends[1])) })
}
pub fn pipe2(flags: fcntl::OFlag) -> Result<(OwnedFd, OwnedFd)> {
    let mut ends = [-1; 2];
    cvt(unsafe { libc::pipe2(ends.as_mut_ptr(), flags.bits()) })?;
    Ok(unsafe { (OwnedFd::from_raw_fd(ends[0]), OwnedFd::from_raw_fd(ends[1])) })
}
