//! Run through the Native launcher with no Win32 Rust standard library.
#![no_std]
#![no_main]
extern crate alloc;

#[allow(dead_code, unused_imports)]
#[path = "../../src/rust/fd.rs"]
mod fd;
#[allow(dead_code)]
#[path = "../../src/rust/native.rs"]
mod native;

use alloc::ffi::CString;
use core::mem::{align_of, offset_of, size_of};
use nixspan_native_libc::*;

unsafe extern "C" {
    fn check_layout(fields: *const usize, count: usize) -> c_int;
    fn roundtrip_signed(value: c_long) -> c_long;
    fn roundtrip_unsigned(value: c_ulong) -> c_ulong;
}

macro_rules! check {
    ($expr:expr) => {
        if !$expr {
            native::output(
                concat!("FAIL line ", line!(), ": ", stringify!($expr), "\n").as_bytes(),
            );
            return 1;
        }
    };
}

mod platform;
mod posix;
mod session;

// Force real code generation for stack probing and compiler arithmetic
// intrinsics. Constant folding would otherwise hide missing linker inputs.
#[inline(never)]
fn intrinsics() -> bool {
    let mut buffer = [0u8; 32768];
    for page in buffer.chunks_mut(4096) {
        page[0] = 17;
    }
    let n = (1u128 << 116) + core::hint::black_box(buffer)[0] as u128;
    let d = core::hint::black_box((1u128 << 65) + 19);
    n / d == 2_251_799_813_685_247 && n % d == 36_850_703_950_959_083_556
}

#[unsafe(no_mangle)]
pub extern "C" fn main(argc: c_int, argv: *const *const c_char) -> c_int {
    if argc == 3 {
        let port = unsafe { core::ffi::CStr::from_ptr(*argv.add(2)) };
        return session::run(port.to_str().unwrap().parse().unwrap());
    }
    if argc == 2 {
        if unsafe { core::ffi::CStr::from_ptr(*argv.add(1)) } == c"fifo-child" {
            return platform::fifo_child();
        }
        check!(native::output(b"PASS child\n"));
        return 37;
    }
    check!(intrinsics());
    check!(native::output(
        b"PASS stack and u128 division and remainder\n"
    ));
    let fields = [
        size_of::<c_long>(),
        size_of::<c_ulong>(),
        size_of::<size_t>(),
        size_of::<ssize_t>(),
        size_of::<time_t>(),
        size_of::<off_t>(),
        size_of::<pid_t>(),
        size_of::<nfds_t>(),
        size_of::<timespec>(),
        align_of::<timespec>(),
        offset_of!(timespec, tv_nsec),
        size_of::<stat>(),
        align_of::<stat>(),
        offset_of!(stat, st_size),
        offset_of!(stat, st_blocks),
        offset_of!(stat, st_ino),
        offset_of!(stat, st_mode),
        offset_of!(stat, st_dev),
        offset_of!(stat, st_nlink),
        offset_of!(stat, st_blksize),
        offset_of!(stat, st_uid),
        offset_of!(stat, st_gid),
        offset_of!(stat, st_rdev),
        offset_of!(stat, st_atim),
        offset_of!(stat, st_mtim),
        offset_of!(stat, st_ctim),
        offset_of!(stat, st_birthtim),
        size_of::<winsize>(),
        align_of::<winsize>(),
        offset_of!(winsize, ws_col),
        size_of::<pollfd>(),
        align_of::<pollfd>(),
        offset_of!(pollfd, events),
        offset_of!(pollfd, revents),
        size_of::<termios>(),
        align_of::<termios>(),
        offset_of!(termios, c_cc),
        TIOCGWINSZ as usize,
        FIONREAD as usize,
        POLLIN as usize,
        POLLHUP as usize,
        O_RDWR as usize,
        O_CREAT as usize,
        O_EXCL as usize,
        _SC_PAGESIZE as usize,
    ];
    // SAFETY: the C verifier checks the array length before reading it.
    unsafe {
        check!(check_layout(fields.as_ptr(), fields.len()) == 0);
        check!(roundtrip_signed(i32::MIN) as i64 == -2147483648);
        check!(roundtrip_unsigned(u32::MAX) as u64 == 4294967295);
        check!(sysconf(_SC_PAGESIZE) == 4096);
        check!(sysconf(-1) as i64 == -1 && *_errno() == EINVAL);
        let mut ts = timespec::default();
        check!(clock_gettime(CLOCK_MONOTONIC, &raw mut ts) == 0);
        check!(ts.tv_sec >= 0 && (0..1_000_000_000).contains(&ts.tv_nsec));
    }
    check!(native::output(
        b"PASS C layout, long, sysconf, errno and clock\n"
    ));
    check!(native::cwd().is_some());
    check!(posix::test() == 0);
    check!(platform::test() == 0);

    // SAFETY: the launcher creates an isolated working directory. All buffers
    // remain live for their synchronous SDK calls. No borrowed descriptor escapes.
    unsafe {
        let path = c"abi.tmp".as_ptr();
        let file = open(path, O_RDWR | O_CREAT | O_EXCL, 0o600u32);
        check!(file >= 0);
        check!(fd::write(file, b"Nixspan") == Ok(7));
        let mut info = stat::default();
        check!(fstat(file, &raw mut info) == 0 && info.st_size == 7);
        check!(lseek(file, 0x1_0000_0007, SEEK_SET) == 0x1_0000_0007);
        check!(lseek(file, -7, SEEK_END) == 0);
        let mut bytes = [0u8; 7];
        check!(fd::read(file, &mut bytes) == Ok(7) && &bytes == b"Nixspan");
        check!(close(file) == 0 && unlink(path) == 0);
        check!(stat(path, &raw mut info) == -1 && *_errno() == ENOENT);
        check!(fd::read(-1, &mut bytes) == Err(fd::Error::BadFd));
        let mut ends = [-1; 2];
        check!(pipe(ends.as_mut_ptr()) == 0);
        let mut size = winsize::default();
        check!(ioctl(ends[0], TIOCGWINSZ, &raw mut size) == -1 && *_errno() == ENOTTY);
        check!(fd::write(ends[1], b"x") == Ok(1));
        let mut fds = [pollfd {
            fd: ends[0],
            events: POLLIN,
            revents: 0,
        }];
        check!(fd::pipes::poll_for_fish(&mut fds, 1000) == 1 && fds[0].revents & POLLIN != 0);
        check!(fd::read(ends[0], &mut bytes) == Ok(1) && bytes[0] == b'x');
        check!(close(ends[0]) == 0 && close(ends[1]) == 0);
    }
    check!(native::output(
        b"PASS file I/O, 64-bit seek, stat, ioctl, pipe and poll\n"
    ));

    let args = [
        CString::new("./probe.exe").unwrap(),
        CString::new("child").unwrap(),
    ];
    // SAFETY: this single-threaded test waits for its own child only.
    unsafe {
        let pid = fork();
        check!(pid >= 0);
        if pid == 0 {
            _exit(native::exec(&args));
        }
        let mut status = 0;
        check!(
            waitpid(pid, &raw mut status, 0) == pid
                && WIFEXITED(status)
                && WEXITSTATUS(status) == 37
        );
    }
    check!(native::output(b"PASS fork, execvp and waitpid\n"));
    0
}
