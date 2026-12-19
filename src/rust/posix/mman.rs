//! Private Windows section views used by history. No writable or executable file mappings.
use crate::{
    Error, Result,
    errno::from_io,
    fd::{self, AsRawFd},
};
use std::{
    ffi::c_void,
    io,
    num::NonZeroUsize,
    ptr::{self, NonNull},
};
use windows_sys::Win32::{
    Foundation::{CloseHandle, HANDLE, INVALID_HANDLE_VALUE},
    System::Memory::*,
};
bitflags::bitflags! {
    #[derive(PartialEq)]
    pub struct ProtFlags:u32{const PROT_READ=1;const PROT_WRITE=2;}
    #[derive(PartialEq)]
    pub struct MapFlags:u32{const MAP_PRIVATE=2;}
}
fn view(h: HANDLE, len: usize, write: bool) -> Result<NonNull<c_void>> {
    if len > isize::MAX as usize {
        return Err(Error::ENOMEM);
    }
    let mode = if write { PAGE_READWRITE } else { PAGE_READONLY };
    let mapping = unsafe {
        CreateFileMappingW(
            h,
            ptr::null(),
            mode,
            (len >> 32) as u32,
            len as u32,
            ptr::null(),
        )
    };
    if mapping.is_null() {
        return Err(from_io(io::Error::last_os_error()));
    }
    let access = if write { FILE_MAP_WRITE } else { FILE_MAP_READ };
    let addr = unsafe { MapViewOfFile(mapping, access, 0, 0, len) };
    let result = NonNull::new(addr.Value).ok_or_else(|| from_io(io::Error::last_os_error()));
    unsafe {
        CloseHandle(mapping);
    }
    result
}
pub unsafe fn mmap(
    addr: Option<NonZeroUsize>,
    len: NonZeroUsize,
    prot: ProtFlags,
    flags: MapFlags,
    file: impl AsRawFd,
    offset: i64,
) -> Result<NonNull<c_void>> {
    if addr.is_some()
        || offset != 0
        || prot != ProtFlags::PROT_READ
        || flags != MapFlags::MAP_PRIVATE
    {
        return Err(Error::ENOTSUP);
    }
    let open = fd::get(file.as_raw_fd())?;
    if len.get() as u64 > open.file.metadata().map_err(from_io)?.len() {
        return Err(Error::EINVAL);
    }
    view(open.handle(), len.get(), false)
}
pub unsafe fn mmap_anonymous(
    addr: Option<NonZeroUsize>,
    len: NonZeroUsize,
    prot: ProtFlags,
    flags: MapFlags,
) -> Result<NonNull<c_void>> {
    if addr.is_some()
        || prot != (ProtFlags::PROT_READ | ProtFlags::PROT_WRITE)
        || flags != MapFlags::MAP_PRIVATE
    {
        return Err(Error::ENOTSUP);
    }
    view(INVALID_HANDLE_VALUE, len.get(), true)
}
pub unsafe fn munmap(addr: NonNull<c_void>, _len: usize) -> Result<()> {
    if unsafe {
        UnmapViewOfFile(MEMORY_MAPPED_VIEW_ADDRESS {
            Value: addr.as_ptr(),
        })
    } == 0
    {
        return Err(Error::EINVAL);
    }
    Ok(())
}
