use super::signal::Signal;
use crate::{Result, cvt, unistd::Pid};
bitflags::bitflags! {pub struct WaitPidFlag:i32{const WNOHANG=libc::WNOHANG;}}
#[derive(Debug)]
pub enum WaitStatus {
    StillAlive,
    Exited(Pid, i32),
    Signaled(Pid, Signal, bool),
    Stopped(Pid, Signal),
}
pub fn waitpid(pid: Pid, flags: Option<WaitPidFlag>) -> Result<WaitStatus> {
    let mut s = 0;
    let n = cvt(unsafe { libc::waitpid(pid.as_raw(), &mut s, flags.map_or(0, |f| f.bits())) })?;
    let child = Pid::from_raw(n);
    Ok(if n == 0 {
        WaitStatus::StillAlive
    } else if s & 255 == 127 {
        WaitStatus::Stopped(child, Signal::try_from((s >> 8) & 255)?)
    } else if s & 127 == 0 {
        WaitStatus::Exited(child, (s >> 8) & 255)
    } else {
        WaitStatus::Signaled(child, Signal::try_from(s & 127)?, s & 128 != 0)
    })
}
