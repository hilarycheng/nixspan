#![allow(non_camel_case_types, non_snake_case)]
use crate::{Error, fd};
// Only ABI-compatible CRT items are visible. Never mix CRT and SDK descriptor tables.
pub use libc::{
    _exit, ENOENT, EXIT_FAILURE, EXIT_SUCCESS, LC_CTYPE, LC_NUMERIC, LC_TIME, O_APPEND, O_CREAT,
    O_EXCL, O_RDONLY, O_RDWR, O_TRUNC, O_WRONLY, c_char, c_int, c_short, c_uint, c_void, sscanf,
    time_t, tm,
};
pub type pid_t = i32;
pub const STDIN_FILENO: i32 = 0;
pub const STDOUT_FILENO: i32 = 1;
pub const STDERR_FILENO: i32 = 2;
pub use crate::signal::{
    SA_RESTART, SA_SIGINFO, SIG_DFL, SIG_IGN, SIG_SETMASK, SIGABRT, SIGALRM, SIGBUS, SIGCHLD,
    SIGCONT, SIGFPE, SIGHUP, SIGILL, SIGINT, SIGIO, SIGIOT, SIGKILL, SIGPIPE, SIGPROF, SIGQUIT,
    SIGSEGV, SIGSTOP, SIGSYS, SIGTERM, SIGTRAP, SIGTSTP, SIGTTIN, SIGTTOU, SIGURG, SIGUSR1,
    SIGUSR2, SIGVTALRM, SIGWINCH, SIGXCPU, SIGXFSZ, sigaction, sigaddset, sigemptyset,
    sighandler_t, siginfo_t, signal, sigset_t,
};
pub unsafe fn sigprocmask(how: i32, set: *const sigset_t, prev: *mut sigset_t) -> i32 {
    use crate::signal::*;
    if how != SIG_SETMASK {
        return Error::EINVAL.fail();
    }
    let mut old = SigSet::empty();
    let set = unsafe { set.as_ref() }.copied().map(SigSet);
    let r = sigprocmask(SigmaskHow::SIG_SETMASK, set.as_ref(), Some(&mut old));
    if !prev.is_null() {
        unsafe { prev.write(old.0) }
    }
    r.map(|()| 0).unwrap_or_else(Error::fail)
}
pub unsafe fn kill(pid: i32, sig: i32) -> i32 {
    crate::signal::send(pid, sig)
        .map(|()| 0)
        .unwrap_or_else(Error::fail)
}
pub unsafe fn raise(sig: i32) -> i32 {
    crate::signal::deliver(sig)
        .map(|()| 0)
        .unwrap_or_else(Error::fail)
}
pub unsafe fn fork() -> pid_t {
    Error::ENOSYS.fail()
}
pub unsafe fn execve(_: *const c_char, _: *const *const c_char, _: *const *const c_char) -> i32 {
    Error::ENOSYS.fail()
}
pub unsafe fn getpid() -> i32 {
    std::process::id() as i32
}
pub unsafe fn getpgrp() -> i32 {
    unsafe { getpid() }
}
pub unsafe fn tcgetpgrp(f: i32) -> i32 {
    crate::process::foreground(f).unwrap_or_else(Error::fail)
}
pub unsafe fn tcsetpgrp(f: i32, p: i32) -> i32 {
    crate::process::give(f, p)
        .map(|()| 0)
        .unwrap_or_else(Error::fail)
}
pub const FD_CLOEXEC: i32 = 1;
pub const F_GETFD: i32 = 1;
pub const F_SETFD: i32 = 2;
pub const F_GETFL: i32 = 3;
pub const F_SETFL: i32 = 4;
pub const F_DUPFD_CLOEXEC: i32 = 1030;
pub const O_NONBLOCK: i32 = 0x400000;
pub unsafe fn fcntl(fd: i32, op: i32, value: i32) -> i32 {
    fd::control(fd, op, value).unwrap_or_else(Error::fail)
}
pub unsafe fn close(f: i32) -> i32 {
    fd::close(f).map(|()| 0).unwrap_or_else(Error::fail)
}
pub unsafe fn isatty(f: i32) -> i32 {
    if fd::is_tty(f) {
        1
    } else {
        Error::ENOTTY.set();
        0
    }
}
pub const O_DIRECTORY: i32 = 0x800000;
pub type ino_t = u64;
pub type mode_t = u32;
pub type off_t = i64;
pub const X_OK: i32 = 1;
pub const PATH_MAX: i32 = 32767;
pub const S_IFMT: u32 = 0o170000;
pub const S_IFLNK: u32 = 0o120000;
pub const S_IFREG: u32 = 0o100000;
pub const S_IFDIR: u32 = 0o040000;
pub const S_IFCHR: u32 = 0o020000;
pub const S_IFBLK: u32 = 0o060000;
pub const S_IFIFO: u32 = 0o010000;
pub const S_IFSOCK: u32 = 0o140000;
pub const S_ISUID: u32 = 0o4000;
pub const S_ISGID: u32 = 0o2000;
pub const S_ISVTX: u32 = 0o1000;
pub unsafe fn access(path: *const c_char, amode: i32) -> i32 {
    let Some(mode) = crate::unistd::AccessFlags::from_bits(amode) else {
        return Error::EINVAL.fail();
    };
    crate::unistd::access(unsafe { std::ffi::CStr::from_ptr(path) }, mode)
        .map(|_| 0)
        .unwrap_or_else(Error::fail)
}
pub unsafe fn open(name: *const c_char, flags: i32) -> i32 {
    use crate::{
        fcntl::{self, OFlag},
        fd::IntoRawFd,
    };
    let Some(flags) = OFlag::from_bits(flags) else {
        return Error::EINVAL.fail();
    };
    fcntl::open(
        unsafe { std::ffi::CStr::from_ptr(name) },
        flags,
        crate::sys::stat::Mode::empty(),
    )
    .map(IntoRawFd::into_raw_fd)
    .unwrap_or_else(Error::fail)
}
pub unsafe fn write(f: i32, buf: *const c_void, n: usize) -> isize {
    if n == 0 {
        return 0;
    }
    if buf.is_null() || n > isize::MAX as usize {
        return Error::EINVAL.fail() as isize;
    }
    match fd::write(f, unsafe { std::slice::from_raw_parts(buf.cast(), n) }) {
        Ok(n) => n as isize,
        Err(e) => e.fail() as isize,
    }
}
pub unsafe fn fsync(f: i32) -> i32 {
    fd::get(f)
        .and_then(|open| open.file.sync_all().map_err(crate::errno::from_io))
        .map(|()| 0)
        .unwrap_or_else(Error::fail)
}
pub unsafe fn dup2(f: i32, target: i32) -> i32 {
    fd::dup2(f, target).unwrap_or_else(Error::fail)
}
pub use crate::dir::*;
pub use crate::poll::{POLLHUP, POLLIN, nfds_t, poll, pollfd};
pub use crate::resource::{
    RLIM_INFINITY, RLIMIT_CORE, RLIMIT_CPU, RLIMIT_DATA, RLIMIT_FSIZE, RLIMIT_MEMLOCK,
    RLIMIT_NOFILE, RLIMIT_NPROC, RLIMIT_STACK, rlim_t,
};
pub use crate::spawn::*;
pub use crate::system::{
    _CS_PATH, _SC_ARG_MAX, _SC_CLK_TCK, LC_MESSAGES, LOCK_EX, LOCK_SH, MNT_LOCAL, confstr,
    endpwent, flock, getpwent, lconv, localeconv, localtime_r, setenv, setlocale, setpwent, statfs,
    strftime, sysconf, unsetenv,
};
pub use crate::termios::{
    _POSIX_VDISABLE, TCSANOW, TIOCGWINSZ, VEOF, VINTR, VMIN, VQUIT, VSUSP, VTIME, ioctl,
    restore as tcsetattr, termios, winsize,
};
pub use crate::wait::{
    WCONTINUED, WEXITSTATUS, WIFCONTINUED, WIFEXITED, WIFSIGNALED, WIFSTOPPED, WNOHANG, WSTOPSIG,
    WTERMSIG, WUNTRACED, raw as waitpid,
};
pub unsafe fn getpgid(pid: i32) -> i32 {
    crate::process::group(pid).unwrap_or_else(Error::fail)
}
pub unsafe fn setpgid(pid: i32, pg: i32) -> i32 {
    crate::process::set_group(pid, pg)
        .map(|()| 0)
        .unwrap_or_else(Error::fail)
}
