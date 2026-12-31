//! Minimal Rust bindings for single-threaded Nixspan Native images on Windows x64.
use alloc::{ffi::CString, vec::Vec};
use core::{
    alloc::{GlobalAlloc, Layout},
    ffi::CStr,
    panic::PanicInfo,
    ptr,
};

use nixspan_native_libc::{
    _exit, TCSADRAIN, TCSANOW, TIOCGWINSZ, execvp, free, getcwd, ioctl, isatty, malloc, tcgetattr,
    tcsetattr, termios, winsize,
};

struct Heap;
#[global_allocator]
static HEAP: Heap = Heap;

// SAFETY: Nixspan malloc guarantees 16-byte alignment on x64. Larger alignments
// reserve a pointer-sized header plus at most align-1 bytes of padding.
unsafe impl GlobalAlloc for Heap {
    unsafe fn alloc(&self, layout: Layout) -> *mut u8 {
        if layout.align() <= 16 {
            return unsafe { malloc(layout.size()).cast() };
        }
        let header = size_of::<*mut u8>();
        let Some(total) = layout.size().checked_add(layout.align() - 1 + header) else {
            return ptr::null_mut();
        };
        if total > isize::MAX as usize {
            return ptr::null_mut();
        }
        let base = unsafe { malloc(total).cast::<u8>() };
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
        unsafe { free(base.cast()) };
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
        let Ok(n) = crate::fd::write(1, data) else {
            return false;
        };
        data = &data[n..];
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

pub fn terminal_size(fd: i32) -> Option<(u16, u16)> {
    let mut size = winsize::default();
    // SAFETY: the C ABI writes a single winsize on successful TIOCGWINSZ.
    if unsafe { isatty(fd) } != 1 || unsafe { ioctl(fd, TIOCGWINSZ, &raw mut size) } != 0 {
        return None;
    }
    Some((size.ws_col, size.ws_row))
}

pub fn with_raw_input<T>(read: impl FnOnce() -> T) -> Option<T> {
    let mut saved = termios::default();
    let raw = termios {
        c_cc: [1, 0, 0, 0],
        ..Default::default()
    };
    // SAFETY: these synchronous SDK calls borrow only initialized local storage.
    if unsafe { tcgetattr(0, &raw mut saved) } != 0 || unsafe { tcsetattr(0, TCSANOW, &raw) } != 0 {
        return None;
    }
    let value = read();
    // Restore before propagating any error from the reader. The broker also
    // restores the console after an abort or forced process exit.
    (unsafe { tcsetattr(0, TCSADRAIN, &saved) } == 0).then_some(value)
}
