use super::*;

pub const SIG_BLOCK: c_int = 0;
pub const SIG_UNBLOCK: c_int = 1;
pub const SIG_SETMASK: c_int = 2;
pub const SIGHUP: c_int = 1;
pub const SIGINT: c_int = 2;
pub const SIGQUIT: c_int = 3;
pub const SIGILL: c_int = 4;
pub const SIGTRAP: c_int = 5;
pub const SIGABRT: c_int = 6;
pub const SIGBUS: c_int = 7;
pub const SIGFPE: c_int = 8;
pub const SIGKILL: c_int = 9;
pub const SIGUSR1: c_int = 10;
pub const SIGSEGV: c_int = 11;
pub const SIGUSR2: c_int = 12;
pub const SIGPIPE: c_int = 13;
pub const SIGALRM: c_int = 14;
pub const SIGTERM: c_int = 15;
pub const SIGCHLD: c_int = 17;
pub const SIGCONT: c_int = 18;
pub const SIGSTOP: c_int = 19;
pub const SIGTSTP: c_int = 20;
pub const SIGTTIN: c_int = 21;
pub const SIGTTOU: c_int = 22;
pub const SIGURG: c_int = 23;
pub const SIGXCPU: c_int = 24;
pub const SIGXFSZ: c_int = 25;
pub const SIGVTALRM: c_int = 26;
pub const SIGPROF: c_int = 27;
pub const SIGWINCH: c_int = 28;
pub const SIGIO: c_int = 29;
pub const SIGSYS: c_int = 31;
pub const NSIG: c_int = 32;
pub const SA_RESTART: c_int = 1;
pub const SA_RESETHAND: c_int = 2;
pub const SA_NOCLDSTOP: c_int = 4;
pub const SA_NODEFER: c_int = 8;
pub const WNOHANG: c_int = 1;
pub const WUNTRACED: c_int = 2;

pub type sig_atomic_t = c_int;
pub type sigset_t = c_uint;
// Include sentinel values such as SIG_IGN, which are not callable pointers.
pub type sighandler_t = usize;
pub const SIG_DFL: sighandler_t = 0;
pub const SIG_IGN: sighandler_t = 1;
pub const SIG_ERR: sighandler_t = usize::MAX;

#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct sigaction {
    pub sa_handler: sighandler_t,
    pub sa_mask: sigset_t,
    pub sa_flags: c_int,
}

unsafe extern "C" {
    pub fn signal(sig: c_int, handler: sighandler_t) -> sighandler_t;
    pub fn raise(sig: c_int) -> c_int;
    pub fn kill(pid: pid_t, sig: c_int) -> c_int;
    pub fn killpg(group: pid_t, sig: c_int) -> c_int;
    pub fn sigemptyset(set: *mut sigset_t) -> c_int;
    pub fn sigfillset(set: *mut sigset_t) -> c_int;
    pub fn sigaddset(set: *mut sigset_t, sig: c_int) -> c_int;
    pub fn sigdelset(set: *mut sigset_t, sig: c_int) -> c_int;
    pub fn sigismember(set: *const sigset_t, sig: c_int) -> c_int;
    pub fn sigaction(sig: c_int, action: *const sigaction, old: *mut sigaction) -> c_int;
    pub fn sigprocmask(how: c_int, set: *const sigset_t, old: *mut sigset_t) -> c_int;
    pub fn sigpending(set: *mut sigset_t) -> c_int;
    pub fn sigsuspend(set: *const sigset_t) -> c_int;
    pub fn wait(status: *mut c_int) -> pid_t;
}

// Match the SDK wait macros. A resumed process has no separate notification.
#[allow(non_snake_case)]
mod status {
    // Native exit statuses do not contain a core-dump flag.
    pub const fn WCOREDUMP(_: i32) -> bool {
        false
    }
    pub const fn WIFCONTINUED(_: i32) -> bool {
        false
    }
    pub const fn WIFSTOPPED(s: i32) -> bool {
        s & 255 == 127
    }
    pub const fn WSTOPSIG(s: i32) -> i32 {
        (s >> 8) & 255
    }
    pub const fn WIFEXITED(s: i32) -> bool {
        s & 127 == 0
    }
    pub const fn WEXITSTATUS(s: i32) -> i32 {
        (s >> 8) & 255
    }
    pub const fn WTERMSIG(s: i32) -> i32 {
        s & 127
    }
    pub const fn WIFSIGNALED(s: i32) -> bool {
        WTERMSIG(s) > 0 && WTERMSIG(s) < 127
    }
}
pub use status::*;
