pub mod stat {
    use crate::{
        Error, Result,
        errno::from_io,
        fcntl::AtFlags,
        fd::{self, AsRawFd},
        fs::{self, ext::MetadataExt},
    };
    use std::{
        ffi::CStr,
        sync::atomic::{AtomicU32, Ordering},
    };
    bitflags::bitflags! {
        #[derive(Copy,Clone,Debug,PartialEq,Eq)]
        pub struct Mode:u32{
            const S_IWGRP=0o020;
            const S_IWOTH=0o002;
            const S_IRWXU=0o700;
            const S_IRWXG=0o070;
            const S_IRWXO=0o007;
        }
    }
    static MASK: AtomicU32 = AtomicU32::new(0o077);
    pub(crate) fn mask() -> u32 {
        MASK.load(Ordering::Relaxed)
    }
    pub fn umask(mode: Mode) -> Mode {
        Mode::from_bits_truncate(MASK.swap(mode.bits(), Ordering::Relaxed))
    }
    pub struct FileStat {
        pub st_dev: u64,
        pub st_ino: u64,
        pub st_mode: u32,
    }
    pub fn fstatat(f: impl AsRawFd, path: &CStr, _: AtFlags) -> Result<FileStat> {
        let dir = fs::resolve(&fd::get(f.as_raw_fd())?.file)?;
        let name = path.to_str().map_err(|_| Error::EILSEQ)?;
        if name.contains(['/', '\\', ':']) || matches!(name, "" | "." | "..") {
            return Err(Error::EINVAL);
        }
        let s = fs::metadata(dir.join(name)).map_err(from_io)?;
        Ok(FileStat {
            st_dev: s.dev(),
            st_ino: s.ino(),
            st_mode: s.mode(),
        })
    }
}
pub use crate::signal;
pub use crate::termios;
pub mod select {
    pub use crate::poll::{FdSet, pselect};
}
pub mod time {
    pub use crate::poll::TimeSpec;
    #[derive(Debug, Clone, Copy)]
    pub struct TimeVal(pub(crate) u64);
    impl TimeVal {
        pub const fn tv_sec(self) -> i64 {
            (self.0 / 10_000_000) as i64
        }
        pub const fn tv_usec(self) -> i64 {
            (self.0 % 10_000_000 / 10) as i64
        }
    }
}
pub use crate::wait;
pub use crate::{mman, resource};
