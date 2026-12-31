//! Raw bindings to the x64 Nixspan Native SDK and its POSIX support library.
//! Link with the Native CRT. Win32 CRT file descriptors are unrelated.
//! This is the four-character terminal ABI, not the extended POSIX shim.
#![no_std]
#![allow(non_camel_case_types)]

#[cfg(not(all(
    target_arch = "x86_64",
    target_pointer_width = "64",
    target_endian = "little"
)))]
compile_error!("The Nixspan Native SDK requires little-endian x86-64");

mod filesystem;
mod network;
#[path = "signal.rs"]
mod signals;
mod thread;
pub use filesystem::*;
pub use network::*;
pub use signals::*;
pub use thread::*;

pub use core::ffi::{c_char, c_int, c_short, c_uchar, c_uint, c_ushort, c_void};

// The C compiler uses LLP64 even when Rust selects the Unix target family.
// Never import core::ffi::c_long or c_ulong across this boundary.
pub type uintptr_t = usize;
pub type clockid_t = c_int;
pub type c_long = i32;
pub type c_ulong = u32;
pub type size_t = usize;
pub type ssize_t = isize;
pub type off_t = i64;
pub type time_t = i64;
pub type pid_t = c_int;
pub type mode_t = c_uint;
pub type dev_t = c_uint;
pub type blksize_t = c_uint;
pub type nlink_t = c_uint;
pub type uid_t = c_uint;
pub type gid_t = c_uint;
pub type ino_t = u64;
pub type nfds_t = c_uint;
pub type tcflag_t = c_uint;
pub type cc_t = c_uchar;

#[repr(C)]
#[derive(Default, Copy, Clone)]
pub struct timespec {
    pub tv_sec: time_t,
    pub tv_nsec: c_long,
}

#[repr(C)]
#[derive(Default, Copy, Clone)]
pub struct stat {
    pub st_size: off_t,
    pub st_blocks: off_t,
    pub st_ino: ino_t,
    pub st_mode: mode_t,
    pub st_dev: dev_t,
    pub st_nlink: nlink_t,
    pub st_blksize: blksize_t,
    pub st_uid: uid_t,
    pub st_gid: gid_t,
    pub st_rdev: dev_t,
    pub st_atim: timespec,
    pub st_mtim: timespec,
    pub st_ctim: timespec,
    pub st_birthtim: timespec,
}

// Rust std reads the flat Unix field names. Keep the public C timespec
// fields and expose a read-only view of the same four timestamp pairs.
#[repr(C)]
pub struct StatTimes {
    pub st_atime: time_t,
    pub st_atime_nsec: c_long,
    pub st_mtime: time_t,
    pub st_mtime_nsec: c_long,
    pub st_ctime: time_t,
    pub st_ctime_nsec: c_long,
    pub st_birthtime: time_t,
    pub st_birthtime_nsec: c_long,
}

const _: () = {
    use core::mem::{align_of, offset_of, size_of};
    assert!(align_of::<StatTimes>() == align_of::<timespec>());
    assert!(size_of::<StatTimes>() == 4 * size_of::<timespec>());
    assert!(offset_of!(StatTimes, st_atime_nsec) == offset_of!(timespec, tv_nsec));
    assert!(
        offset_of!(stat, st_mtim) == offset_of!(stat, st_atim) + offset_of!(StatTimes, st_mtime)
    );
    assert!(
        offset_of!(stat, st_ctim) == offset_of!(stat, st_atim) + offset_of!(StatTimes, st_ctime)
    );
    assert!(
        offset_of!(stat, st_birthtim)
            == offset_of!(stat, st_atim) + offset_of!(StatTimes, st_birthtime)
    );
};

impl core::ops::Deref for stat {
    type Target = StatTimes;
    fn deref(&self) -> &StatTimes {
        // SAFETY: repr(C) preserves the pair layout checked above. Derive
        // the pointer from the entire stat, without reading any padding.
        unsafe {
            &*core::ptr::from_ref(self)
                .byte_add(core::mem::offset_of!(stat, st_atim))
                .cast()
        }
    }
}

#[repr(C)]
#[derive(Default, Copy, Clone)]
pub struct winsize {
    pub ws_row: c_ushort,
    pub ws_col: c_ushort,
    pub ws_xpixel: c_ushort,
    pub ws_ypixel: c_ushort,
}

#[repr(C)]
#[derive(Default, Copy, Clone)]
pub struct pollfd {
    pub fd: c_int,
    pub events: c_short,
    pub revents: c_short,
}

pub const NCCS: usize = 4;
#[repr(C)]
#[derive(Default, Copy, Clone)]
pub struct termios {
    pub c_iflag: tcflag_t,
    pub c_oflag: tcflag_t,
    pub c_cflag: tcflag_t,
    pub c_lflag: tcflag_t,
    pub c_cc: [cc_t; NCCS],
}

pub const TCSANOW: c_int = 0;
pub const TCSADRAIN: c_int = 1;
pub const FIONBIO: c_ulong = 0x5421;
pub const FIOCLEX: c_ulong = 0x5451;
pub const TIOCGWINSZ: c_ulong = 0x5413;
pub const FIONREAD: c_ulong = 0x541b;
pub const POLLIN: c_short = 1;
pub const POLLPRI: c_short = 2;
pub const POLLOUT: c_short = 4;
pub const POLLERR: c_short = 8;
pub const POLLHUP: c_short = 16;
pub const POLLNVAL: c_short = 32;
pub const CLOCK_REALTIME: c_int = 0;
pub const CLOCK_MONOTONIC: c_int = 1;
pub const STDIN_FILENO: c_int = 0;
pub const STDOUT_FILENO: c_int = 1;
pub const STDERR_FILENO: c_int = 2;
pub const _SC_ARG_MAX: c_int = 0;
pub const _SC_CLK_TCK: c_int = 2;
pub const _SC_OPEN_MAX: c_int = 4;
pub const _SC_NPROCESSORS_CONF: c_int = 83;
pub const _SC_NPROCESSORS_ONLN: c_int = 84;
pub const _SC_PAGESIZE: c_int = 30;
pub const _SC_GETPW_R_SIZE_MAX: c_int = 70;
pub const _SC_HOST_NAME_MAX: c_int = 180;
pub const _SC_LOGIN_NAME_MAX: c_int = 256;
pub const EXIT_SUCCESS: c_int = 0;
pub const EXIT_FAILURE: c_int = 1;

pub const EPERM: c_int = 1;
pub const ENOENT: c_int = 2;
pub const ESRCH: c_int = 3;
pub const EINTR: c_int = 4;
pub const EIO: c_int = 5;
pub const ENXIO: c_int = 6;
pub const E2BIG: c_int = 7;
pub const ENOEXEC: c_int = 8;
pub const EBADF: c_int = 9;
pub const ECHILD: c_int = 10;
pub const EAGAIN: c_int = 11;
pub const ENOMEM: c_int = 12;
pub const EACCES: c_int = 13;
pub const EFAULT: c_int = 14;
pub const EBUSY: c_int = 16;
pub const EEXIST: c_int = 17;
pub const EXDEV: c_int = 18;
pub const ENODEV: c_int = 19;
pub const ENOTDIR: c_int = 20;
pub const EISDIR: c_int = 21;
pub const EINVAL: c_int = 22;
pub const ENFILE: c_int = 23;
pub const EMFILE: c_int = 24;
pub const ENOTTY: c_int = 25;
pub const EFBIG: c_int = 27;
pub const ENOSPC: c_int = 28;
pub const ESPIPE: c_int = 29;
pub const EROFS: c_int = 30;
pub const EMLINK: c_int = 31;
pub const EPIPE: c_int = 32;
pub const EDOM: c_int = 33;
pub const ERANGE: c_int = 34;
pub const EDEADLK: c_int = 36;
pub const ENAMETOOLONG: c_int = 38;
pub const ENOLCK: c_int = 39;
pub const ENOSYS: c_int = 40;
pub const ENOTEMPTY: c_int = 41;
pub const EILSEQ: c_int = 42;
pub const EADDRINUSE: c_int = 100;
pub const EADDRNOTAVAIL: c_int = 101;
pub const EAFNOSUPPORT: c_int = 102;
pub const EALREADY: c_int = 103;
pub const EBADMSG: c_int = 104;
pub const ECONNABORTED: c_int = 106;
pub const EINPROGRESS: c_int = 112;
pub const ECONNREFUSED: c_int = 107;
pub const ECONNRESET: c_int = 108;
// Match the Microsoft errno numbering used by the Native runtime.
pub const EHOSTUNREACH: c_int = 110;
pub const ENETDOWN: c_int = 116;
pub const ENETUNREACH: c_int = 118;
pub const EISCONN: c_int = 113;
pub const ELOOP: c_int = 114;
pub const EMSGSIZE: c_int = 115;
pub const ENOBUFS: c_int = 119;
pub const ENOTCONN: c_int = 126;
pub const ENOTSOCK: c_int = 128;
pub const ETIMEDOUT: c_int = 138;
pub const ETXTBSY: c_int = 139;
pub const ENOTSUP: c_int = 129;
pub const EOPNOTSUPP: c_int = ENOTSUP;
pub const EOVERFLOW: c_int = 132;
pub const EDQUOT: c_int = 142;
pub const ESTALE: c_int = 143;
pub const EWOULDBLOCK: c_int = EAGAIN;

unsafe extern "C" {
    pub fn _errno() -> *mut c_int;
    pub fn abort() -> !;
    pub fn exit(status: c_int) -> !;
    pub fn calloc(count: size_t, size: size_t) -> *mut c_void;
    pub fn realloc(ptr: *mut c_void, size: size_t) -> *mut c_void;
    pub fn strnlen(s: *const c_char, max: size_t) -> size_t;
    pub fn nanosleep(duration: *const timespec, remain: *mut timespec) -> c_int;
    pub fn getenv(key: *const c_char) -> *mut c_char;
    pub fn setenv(key: *const c_char, value: *const c_char, overwrite: c_int) -> c_int;
    pub fn unsetenv(key: *const c_char) -> c_int;
    pub fn gethostname(name: *mut c_char, len: size_t) -> c_int;
    pub fn getuid() -> uid_t;
    pub fn geteuid() -> uid_t;
    pub fn getgid() -> gid_t;
    pub fn getegid() -> gid_t;
    pub fn setuid(id: uid_t) -> c_int;
    pub fn setgid(id: gid_t) -> c_int;
    pub fn setgroups(count: size_t, groups: *const gid_t) -> c_int;
    pub fn getppid() -> pid_t;
    pub fn posix_memalign(ptr: *mut *mut c_void, alignment: size_t, size: size_t) -> c_int;
    pub fn mkfifo(path: *const c_char, mode: mode_t) -> c_int;
    pub fn setsid() -> pid_t;
    pub fn getsid(pid: pid_t) -> pid_t;
    pub fn getpgrp() -> pid_t;
    pub fn getpgid(pid: pid_t) -> pid_t;
    pub fn setpgid(pid: pid_t, group: pid_t) -> c_int;
    pub fn malloc(size: size_t) -> *mut c_void;
    pub fn free(ptr: *mut c_void);
    pub fn sysconf(key: c_int) -> c_long;
    pub fn getrandom(dst: *mut c_void, count: size_t, flags: c_uint) -> ssize_t;
    pub fn clock_gettime(clock: c_int, out: *mut timespec) -> c_int;
    pub fn getcwd(buf: *mut c_char, capacity: size_t) -> *mut c_char;
    pub fn open(path: *const c_char, flags: c_int, ...) -> c_int;
    pub fn close(fd: c_int) -> c_int;
    pub fn pread(fd: c_int, buf: *mut c_void, len: size_t, offset: off_t) -> ssize_t;
    pub fn pwrite(fd: c_int, buf: *const c_void, len: size_t, offset: off_t) -> ssize_t;
    pub fn read(fd: c_int, buf: *mut c_void, count: size_t) -> ssize_t;
    pub fn write(fd: c_int, buf: *const c_void, count: size_t) -> ssize_t;
    pub fn lseek(fd: c_int, offset: off_t, whence: c_int) -> off_t;
    pub fn unlink(path: *const c_char) -> c_int;
    pub fn stat(path: *const c_char, out: *mut stat) -> c_int;
    pub fn fstat(fd: c_int, out: *mut stat) -> c_int;
    pub fn pipe(ends: *mut c_int) -> c_int;
    pub fn poll(fds: *mut pollfd, count: nfds_t, timeout: c_int) -> c_int;
    pub fn isatty(fd: c_int) -> c_int;
    pub fn ioctl(fd: c_int, request: c_ulong, ...) -> c_int;
    pub fn tcgetattr(fd: c_int, out: *mut termios) -> c_int;
    pub fn tcsetattr(fd: c_int, action: c_int, mode: *const termios) -> c_int;
    pub fn tcgetpgrp(fd: c_int) -> pid_t;
    pub fn tcsetpgrp(fd: c_int, group: pid_t) -> c_int;
    pub fn getpid() -> pid_t;
    pub fn fork() -> pid_t;
    pub fn execvp(file: *const c_char, argv: *const *const c_char) -> c_int;
    pub fn waitpid(pid: pid_t, status: *mut c_int, options: c_int) -> pid_t;
    pub fn _exit(status: c_int) -> !;
}
