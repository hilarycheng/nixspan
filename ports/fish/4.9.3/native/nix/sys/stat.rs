use crate::*;
use std::os::fd::{AsFd, AsRawFd};
bitflags::bitflags! {
    #[derive(Copy,Clone,Debug,Eq,PartialEq)]
    pub struct Mode:libc::mode_t{const S_IWGRP=0o020;const S_IWOTH=0o002;const _=0o7777;}
}
pub fn umask(mode: Mode) -> Mode {
    Mode::from_bits_truncate(unsafe { libc::umask(mode.bits()) })
}
pub fn fstatat<P: NixPath + ?Sized>(
    fd: impl AsFd,
    path: &P,
    flags: fcntl::AtFlags,
) -> Result<libc::stat> {
    let mut out = std::mem::MaybeUninit::uninit();
    cvt(path.with_cstr(|s| unsafe {
        libc::fstatat(
            fd.as_fd().as_raw_fd(),
            s.as_ptr(),
            out.as_mut_ptr(),
            flags.bits(),
        )
    })?)?;
    Ok(unsafe { out.assume_init() })
}
