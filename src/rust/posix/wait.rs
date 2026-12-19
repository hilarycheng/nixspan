#![allow(non_snake_case)]
use crate::{Error, Result, process, signal::Signal, unistd::Pid};
pub const WNOHANG: i32 = 1;
pub const WUNTRACED: i32 = 2;
pub const WCONTINUED: i32 = 8;
pub const fn WEXITSTATUS(s: i32) -> i32 {
    (s >> 8) & 255
}
pub const fn WTERMSIG(s: i32) -> i32 {
    s & 0x7f
}
pub const fn WSTOPSIG(s: i32) -> i32 {
    WEXITSTATUS(s)
}
pub const fn WIFEXITED(s: i32) -> bool {
    WTERMSIG(s) == 0
}
pub const fn WIFSIGNALED(s: i32) -> bool {
    !matches!(WTERMSIG(s), 0 | 127)
}
pub const fn WIFSTOPPED(s: i32) -> bool {
    s & 255 == 127
}
pub const fn WIFCONTINUED(s: i32) -> bool {
    s == 0xffff
}
bitflags::bitflags! {pub struct WaitPidFlag:i32{const WNOHANG=WNOHANG;}}
pub enum WaitStatus {
    Exited(Pid, i32),
    Signaled(Pid, Signal, bool),
    StillAlive,
}
pub fn waitpid(pid: Pid, opts: Option<WaitPidFlag>) -> Result<WaitStatus> {
    let nohang = opts.is_some_and(|flags| flags.contains(WaitPidFlag::WNOHANG));
    let Some((id, status)) = process::wait(pid.as_raw(), nohang)? else {
        return Ok(WaitStatus::StillAlive);
    };
    let pid = Pid::from_raw(id);
    if WIFSIGNALED(status) {
        Ok(WaitStatus::Signaled(
            pid,
            Signal::try_from(WTERMSIG(status))?,
            false,
        ))
    } else {
        Ok(WaitStatus::Exited(pid, WEXITSTATUS(status)))
    }
}
pub unsafe fn raw(pid: i32, status: *mut i32, options: i32) -> i32 {
    if options & !(WNOHANG | WUNTRACED | WCONTINUED) != 0 {
        return Error::EINVAL.fail();
    }
    match process::wait(pid, options & WNOHANG != 0) {
        Ok(Some((pid, code))) => {
            if !status.is_null() {
                unsafe { status.write(code) }
            }
            pid
        }
        Ok(None) => 0,
        Err(e) => e.fail(),
    }
}
