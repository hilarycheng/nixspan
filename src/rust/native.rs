//! Minimal Rust bindings for single-threaded Nixspan Native images on Windows x64.
use alloc::{ffi::CString, vec::Vec};
use core::{
    alloc::{GlobalAlloc, Layout},
    ffi::{CStr, c_char, c_int},
    panic::PanicInfo,
    ptr,
};

unsafe extern "C" {
    fn malloc(size: usize) -> *mut u8;
    fn free(p: *mut u8);
    fn getcwd(buf: *mut c_char, cap: usize) -> *mut c_char;
    fn write(fd: c_int, data: *const u8, len: usize) -> isize;
    fn execvp(file: *const c_char, argv: *const *const c_char) -> c_int;
    fn _exit(status: c_int) -> !;
}

struct Heap;
#[global_allocator]
static HEAP: Heap = Heap;

// SAFETY: Nixspan malloc guarantees 16-byte alignment on x64. Larger alignments
// reserve a pointer-sized header plus at most align-1 bytes of padding.
unsafe impl GlobalAlloc for Heap {
    unsafe fn alloc(&self, layout: Layout) -> *mut u8 {
        if layout.align() <= 16 {
            return unsafe { malloc(layout.size()) };
        }
        let header = size_of::<*mut u8>();
        let Some(total) = layout.size().checked_add(layout.align() - 1 + header) else {
            return ptr::null_mut();
        };
        if total > isize::MAX as usize {
            return ptr::null_mut();
        }
        let base = unsafe { malloc(total) };
        if base.is_null() {
            return base;
        }
        let start = unsafe { base.add(header) };
        let padding = start.addr().wrapping_neg() & (layout.align() - 1);
        // SAFETY: start + padding leaves room for layout.size() and the header.
        unsafe {
            let aligned = start.add(padding);
            aligned.cast::<*mut u8>().sub(1).write(base);
            aligned
        }
    }

    unsafe fn dealloc(&self, p: *mut u8, layout: Layout) {
        let base = if layout.align() <= 16 {
            p
        } else {
            // SAFETY: layout matches the allocation above. Only over-aligned
            // allocations contain the original pointer immediately before p.
            unsafe { p.cast::<*mut u8>().sub(1).read() }
        };
        unsafe { free(base) };
    }
}

#[panic_handler]
fn panic(_: &PanicInfo<'_>) -> ! {
    // Do not allocate or unwind into the C startup frame.
    unsafe { _exit(125) }
}

pub fn cwd() -> Option<Vec<u8>> {
    // Nixspan's 4096 UTF-16 unit path limit needs at most three bytes per unit.
    let mut bytes = alloc::vec![0u8; 12288];
    if unsafe { getcwd(bytes.as_mut_ptr().cast(), bytes.len()) }.is_null() {
        return None;
    }
    let len = CStr::from_bytes_until_nul(&bytes).ok()?.to_bytes().len();
    bytes.truncate(len);
    Some(bytes)
}

pub fn output(mut data: &[u8]) -> bool {
    while !data.is_empty() {
        // SAFETY: the slice stays alive for the synchronous write.
        let n = unsafe { write(1, data.as_ptr(), data.len()) };
        if n <= 0 || n as usize > data.len() {
            return false;
        }
        data = &data[n as usize..];
    }
    true
}

pub fn exec(args: &[CString]) -> i32 {
    if args.is_empty() || args.len() > 1024 {
        return 2;
    }
    let mut argv: Vec<_> = args.iter().map(|s| s.as_ptr()).collect();
    argv.push(ptr::null());
    // SAFETY: each CString and the null-terminated array outlive the call.
    // On success Nixspan exits with the child's status.
    unsafe { execvp(argv[0], argv.as_ptr()) };
    126
}

#[repr(C)]
#[derive(Default)]
struct Winsize {
    rows: u16,
    cols: u16,
    xpixel: u16,
    ypixel: u16,
}

unsafe extern "C" {
    fn _errno() -> *mut c_int;
    fn isatty(fd: c_int) -> c_int;
    fn ioctl(fd: c_int, request: core::ffi::c_ulong, ...) -> c_int;
    fn read(fd: c_int, buf: *mut u8, len: usize) -> isize;
}

pub fn terminal_size(fd: i32) -> Option<(u16, u16)> {
    const TIOCGWINSZ: core::ffi::c_ulong = 0x5413;
    let mut size = Winsize::default();
    // SAFETY: the C ABI writes a single winsize on successful TIOCGWINSZ.
    if unsafe { isatty(fd) } != 1 || unsafe { ioctl(fd, TIOCGWINSZ, &raw mut size) } != 0 {
        return None;
    }
    Some((size.cols, size.rows))
}

pub enum ReadError {
    Interrupted,
    Other,
}

pub fn input(buf: &mut [u8]) -> Result<usize, ReadError> {
    // SAFETY: the exclusive slice stays live until the synchronous read returns.
    let n = unsafe { read(0, buf.as_mut_ptr(), buf.len()) };
    const EINTR: c_int = 4;
    // SAFETY: Nixspan's _errno points to the current runtime error slot.
    if n < 0 && unsafe { *_errno() } == EINTR {
        return Err(ReadError::Interrupted);
    }
    usize::try_from(n)
        .ok()
        .filter(|&n| n <= buf.len())
        .ok_or(ReadError::Other)
}
