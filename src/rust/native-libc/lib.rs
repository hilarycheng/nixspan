//! Raw bindings to the x64 Nixspan Native SDK (include/ and include/libc/).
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

pub use core::ffi::{c_char, c_int, c_short, c_uchar, c_uint, c_ushort, c_void};

// The C compiler uses LLP64 even when Rust selects the Unix target family.
// Never import core::ffi::c_long or c_ulong across this boundary.
pub type c_long = i32;
pub type c_ulong = u32;
pub type size_t = usize;
pub type ssize_t = isize;
pub type off_t = i64;
pub type time_t = i64;
pub type pid_t = c_int;
pub type mode_t = c_uint;
pub type dev_t = c_uint;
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
    pub st_blksize: c_uint,
    pub st_uid: uid_t,
    pub st_gid: gid_t,
    pub st_rdev: dev_t,
    pub st_atim: timespec,
    pub st_mtim: timespec,
    pub st_ctim: timespec,
    pub st_birthtim: timespec,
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
pub const TIOCGWINSZ: c_ulong = 0x5413;
pub const FIONREAD: c_ulong = 0x541b;
pub const POLLIN: c_short = 1;
pub const POLLHUP: c_short = 16;
pub const O_RDONLY: c_int = 0;
pub const O_WRONLY: c_int = 1;
pub const O_RDWR: c_int = 2;
pub const O_CREAT: c_int = 64;
pub const O_EXCL: c_int = 128;
pub const O_TRUNC: c_int = 512;
pub const SEEK_SET: c_int = 0;
pub const SEEK_CUR: c_int = 1;
pub const SEEK_END: c_int = 2;
pub const CLOCK_REALTIME: c_int = 0;
pub const CLOCK_MONOTONIC: c_int = 1;
pub const _SC_PAGESIZE: c_int = 30;
pub const _SC_OPEN_MAX: c_int = 4;
pub const ENOENT: c_int = 2;
pub const EINTR: c_int = 4;
pub const EIO: c_int = 5;
pub const EBADF: c_int = 9;
pub const EAGAIN: c_int = 11;
pub const EEXIST: c_int = 17;
pub const EINVAL: c_int = 22;
pub const ENOTTY: c_int = 25;

unsafe extern "C" {
    pub fn _errno() -> *mut c_int;
    pub fn malloc(size: size_t) -> *mut c_void;
    pub fn free(ptr: *mut c_void);
    pub fn sysconf(key: c_int) -> c_long;
    pub fn clock_gettime(clock: c_int, out: *mut timespec) -> c_int;
    pub fn getcwd(buf: *mut c_char, capacity: size_t) -> *mut c_char;
    pub fn open(path: *const c_char, flags: c_int, ...) -> c_int;
    pub fn close(fd: c_int) -> c_int;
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
