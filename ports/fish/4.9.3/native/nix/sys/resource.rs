use super::time::TimeVal;
use crate::{Result, cvt};
use std::time::Duration;

#[repr(transparent)]
pub struct Resource(i32);
pub fn getrlimit(r: Resource) -> Result<(u64, u64)> {
    let mut l = libc::rlimit {
        rlim_cur: 0,
        rlim_max: 0,
    };
    cvt(unsafe { libc::getrlimit(r.0, &mut l) })?;
    Ok((l.rlim_cur, l.rlim_max))
}
pub fn setrlimit(r: Resource, rlim_cur: u64, rlim_max: u64) -> Result<()> {
    cvt(unsafe { libc::setrlimit(r.0, &libc::rlimit { rlim_cur, rlim_max }) }).map(drop)
}
pub enum UsageWho {
    RUSAGE_SELF = 0,
    RUSAGE_CHILDREN = -1,
}
#[derive(Copy, Clone, Debug)]
pub struct Usage {
    user: TimeVal,
    system: TimeVal,
    peak: i64,
    signals: i64,
}
impl Usage {
    pub fn user_time(&self) -> TimeVal {
        self.user
    }
    pub fn system_time(&self) -> TimeVal {
        self.system
    }
    pub fn max_rss(&self) -> i64 {
        self.peak
    }
    pub fn signals(&self) -> i64 {
        self.signals
    }
}
pub fn getrusage(who: UsageWho) -> Result<Usage> {
    let mut out = std::mem::MaybeUninit::uninit();
    cvt(unsafe { libc::getrusage(who as i32, out.as_mut_ptr()) })?;
    let t = unsafe { out.assume_init() };
    let from_time =
        |v: libc::timeval| TimeVal(Duration::new(v.tv_sec as u64, v.tv_usec as u32 * 1000));
    Ok(Usage {
        user: from_time(t.ru_utime),
        system: from_time(t.ru_stime),
        peak: t.ru_maxrss,
        signals: t.ru_nsignals,
    })
}
