//! Additional bindings to the Nixspan POSIX SDK (the core console ABI is smaller).
pub use core::ffi::{c_double, c_float, c_longlong, c_schar, c_ulonglong};
pub use nixspan_native_libc::*;

pub const NCCS: usize = 12;
pub const VMIN: usize = 0;
pub const VTIME: usize = 1;
pub const VQUIT: usize = 2;
pub const VSUSP: usize = 3;
pub const VEOF: usize = 4;
pub const VERASE: usize = 6;
pub const VINTR: usize = 8;
pub const _POSIX_VDISABLE: cc_t = 0xff;
pub const LOCK_SH: i32 = 1;
pub const LOCK_EX: i32 = 2;
pub const LC_CTYPE: i32 = 2;
pub const LC_MESSAGES: i32 = 3;
pub const LC_NUMERIC: i32 = 5;
pub const LC_TIME: i32 = 6;
pub const SIGIOT: i32 = SIGABRT;
pub const SA_SIGINFO: i32 = 16;
pub const _CS_PATH: i32 = 0;
pub const MNT_LOCAL: u64 = 0x1000;
pub type rlim_t = u64;
pub const RLIM_INFINITY: rlim_t = u64::MAX;
pub const RLIMIT_CPU: i32 = 0;
pub const RLIMIT_FSIZE: i32 = 1;
pub const RLIMIT_DATA: i32 = 2;
pub const RLIMIT_STACK: i32 = 3;
pub const RLIMIT_CORE: i32 = 4;
pub const RLIMIT_NPROC: i32 = 6;
pub const RLIMIT_NOFILE: i32 = 7;
pub const RLIMIT_MEMLOCK: i32 = 8;
#[repr(C)]
pub struct rusage {
    pub ru_utime: timeval,
    pub ru_stime: timeval,
    pub ru_maxrss: i64,
    pub ru_nsignals: i64,
}
#[repr(C)]
pub struct rlimit {
    pub rlim_cur: rlim_t,
    pub rlim_max: rlim_t,
}
#[repr(C)]
#[derive(Clone, Copy)]
pub struct sigaction {
    pub sa_sigaction: sighandler_t,
    pub sa_mask: sigset_t,
    pub sa_flags: c_int,
}
#[repr(C)]
pub struct siginfo_t {
    pub si_signo: c_int,
    pub si_errno: c_int,
    pub si_code: c_int,
}
#[repr(C)]
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct termios {
    pub c_iflag: tcflag_t,
    pub c_oflag: tcflag_t,
    pub c_cflag: tcflag_t,
    pub c_lflag: tcflag_t,
    pub c_cc: [cc_t; NCCS],
}
#[repr(C)]
pub struct lconv {
    pub decimal_point: *mut c_char,
    pub thousands_sep: *mut c_char,
    pub grouping: *mut c_char,
    monetary: [*mut c_char; 7],
    formatting: [c_char; 14],
}
#[repr(C)]
pub struct tm {
    pub tm_sec: c_int,
    pub tm_min: c_int,
    pub tm_hour: c_int,
    pub tm_mday: c_int,
    pub tm_mon: c_int,
    pub tm_year: c_int,
    pub tm_wday: c_int,
    pub tm_yday: c_int,
    pub tm_isdst: c_int,
    pub tm_gmtoff: c_long,
    pub tm_zone: *const c_char,
}
#[repr(C)]
pub struct statfs {
    sizes: [u64; 8],
    fsid: u32,
    namemax: u32,
    pub f_flags: u32,
    names: [c_char; 1136],
}

pub type ForkCallback = Option<extern "C" fn()>;
unsafe extern "C" {
    pub fn nx_pipe_above(ends: *mut c_int, minimum: c_int) -> c_int;
    #[link_name = "nx_fork_exec"]
    pub fn fork() -> pid_t;
    #[link_name = "nx_tcgetpgrp"]
    pub fn tcgetpgrp(fd: c_int) -> pid_t;
    #[link_name = "nx_tcsetpgrp"]
    pub fn tcsetpgrp(fd: c_int, group: pid_t) -> c_int;
    #[link_name = "nx_read"]
    pub fn read(fd: c_int, buf: *mut c_void, count: size_t) -> ssize_t;
    pub fn ttyname(fd: c_int) -> *mut c_char;
    pub fn mkdtemp(template: *mut c_char) -> *mut c_char;
    pub fn strerror(code: c_int) -> *mut c_char;
    #[link_name = "nx_tcgetattr"]
    pub fn tcgetattr(fd: c_int, mode: *mut termios) -> c_int;
    #[link_name = "nx_tcsetattr"]
    pub fn tcsetattr(fd: c_int, when: c_int, mode: *const termios) -> c_int;
    pub fn sigaction(sig: c_int, act: *const sigaction, old: *mut sigaction) -> c_int;
    pub fn getpwent() -> *mut passwd;
    pub fn setpwent();
    pub fn endpwent();
    pub fn flock(fd: c_int, operation: c_int) -> c_int;
    pub fn setlocale(category: c_int, name: *const c_char) -> *mut c_char;
    pub fn localeconv() -> *mut lconv;
    pub fn localtime_r(t: *const time_t, out: *mut tm) -> *mut tm;
    pub fn strftime(s: *mut c_char, cap: size_t, format: *const c_char, t: *const tm) -> size_t;
    pub fn execve(
        path: *const c_char,
        argv: *const *const c_char,
        envp: *const *const c_char,
    ) -> c_int;
    pub fn sscanf(s: *const c_char, fmt: *const c_char, ...) -> c_int;
    pub fn pthread_atfork(
        prepare: ForkCallback,
        parent: ForkCallback,
        child: ForkCallback,
    ) -> c_int;
    pub fn getrusage(who: i32, usage: *mut rusage) -> c_int;
    pub fn getrlimit(resource: c_int, out: *mut rlimit) -> c_int;
    pub fn setrlimit(resource: c_int, limit: *const rlimit) -> c_int;
    pub fn select(
        n: c_int,
        read: *mut u32,
        write: *mut u32,
        except: *mut u32,
        tv: *mut timeval,
    ) -> c_int;
    pub fn mmap(
        addr: *mut c_void,
        n: size_t,
        prot: c_int,
        flags: c_int,
        fd: c_int,
        offset: off_t,
    ) -> *mut c_void;
    pub fn munmap(addr: *mut c_void, n: size_t) -> c_int;
    #[link_name = "statvfs"]
    pub fn statfs(name: *const c_char, buf: *mut statfs) -> c_int;
}

pub unsafe fn confstr(key: i32, buf: *mut c_char, len: usize) -> usize {
    if key != _CS_PATH {
        unsafe { *_errno() = EINVAL };
        return 0;
    }
    let path = c"/bin:/usr/bin".to_bytes();
    if len > 0 {
        let n = path.len().min(len - 1);
        unsafe {
            core::ptr::copy_nonoverlapping(path.as_ptr(), buf.cast(), n);
            *buf.add(n) = 0;
        }
    }
    path.len() + 1
}

// The SDK exposes a fixed-size descriptor action list. No allocator crosses the ABI.
pub const POSIX_SPAWN_SETPGROUP: c_int = 2;
pub const POSIX_SPAWN_SETSIGDEF: c_int = 4;
pub const POSIX_SPAWN_SETSIGMASK: c_int = 8;

#[repr(C)]
pub struct posix_spawnattr_t {
    flags: i16,
    group: pid_t,
    defaults: sigset_t,
    mask: sigset_t,
}

#[repr(C)]
pub struct posix_spawn_file_actions_t {
    count: u32,
    actions: [[c_int; 2]; 64],
}

const _: () = {
    assert!(size_of::<posix_spawnattr_t>() == 16);
    assert!(size_of::<posix_spawn_file_actions_t>() == 516);
};

unsafe extern "C" {
    pub fn posix_spawnattr_init(attr: *mut posix_spawnattr_t) -> c_int;
    pub fn posix_spawnattr_destroy(attr: *mut posix_spawnattr_t) -> c_int;
    pub fn posix_spawnattr_setflags(attr: *mut posix_spawnattr_t, flags: i16) -> c_int;
    pub fn posix_spawnattr_setpgroup(attr: *mut posix_spawnattr_t, group: pid_t) -> c_int;
    pub fn posix_spawnattr_setsigdefault(attr: *mut posix_spawnattr_t, set: *const sigset_t) -> c_int;
    pub fn posix_spawnattr_setsigmask(attr: *mut posix_spawnattr_t, set: *const sigset_t) -> c_int;
    pub fn posix_spawn_file_actions_init(actions: *mut posix_spawn_file_actions_t) -> c_int;
    pub fn posix_spawn_file_actions_destroy(actions: *mut posix_spawn_file_actions_t) -> c_int;
    pub fn posix_spawn_file_actions_addclose(actions: *mut posix_spawn_file_actions_t, fd: c_int) -> c_int;
    pub fn posix_spawn_file_actions_adddup2(
        actions: *mut posix_spawn_file_actions_t,
        fd: c_int,
        target: c_int,
    ) -> c_int;
    pub fn posix_spawn(
        pid: *mut pid_t,
        path: *const c_char,
        actions: *const posix_spawn_file_actions_t,
        attr: *const posix_spawnattr_t,
        argv: *const *mut c_char,
        envp: *const *mut c_char,
    ) -> c_int;
}
