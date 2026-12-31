use crate::{Error, Result, cvt};
use std::{
    ffi::c_void,
    num::NonZeroUsize,
    os::fd::{AsFd, AsRawFd},
    ptr::NonNull,
};
bitflags::bitflags! {
    pub struct ProtFlags:i32{const PROT_READ=1;const PROT_WRITE=2;}
    pub struct MapFlags:i32{const MAP_PRIVATE=2;}
}
unsafe fn map(
    addr: Option<NonZeroUsize>,
    n: NonZeroUsize,
    prot: ProtFlags,
    flags: i32,
    fd: i32,
    offset: libc::off_t,
) -> Result<NonNull<c_void>> {
    let ptr = unsafe {
        libc::mmap(
            addr.map_or(0, NonZeroUsize::get) as *mut _,
            n.get(),
            prot.bits(),
            flags,
            fd,
            offset,
        )
    };
    if ptr as usize == usize::MAX {
        return Err(Error::last());
    }
    NonNull::new(ptr).ok_or(Error::ENOMEM)
}
pub unsafe fn mmap(
    addr: Option<NonZeroUsize>,
    n: NonZeroUsize,
    prot: ProtFlags,
    flags: MapFlags,
    fd: impl AsFd,
    offset: libc::off_t,
) -> Result<NonNull<c_void>> {
    unsafe { map(addr, n, prot, flags.bits(), fd.as_fd().as_raw_fd(), offset) }
}
pub unsafe fn mmap_anonymous(
    addr: Option<NonZeroUsize>,
    n: NonZeroUsize,
    prot: ProtFlags,
    flags: MapFlags,
) -> Result<NonNull<c_void>> {
    unsafe { map(addr, n, prot, flags.bits() | 32, -1, 0) }
}
pub unsafe fn munmap(ptr: NonNull<c_void>, n: usize) -> Result<()> {
    cvt(unsafe { libc::munmap(ptr.as_ptr(), n) }).map(drop)
}
