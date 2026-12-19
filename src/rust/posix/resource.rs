#![allow(non_camel_case_types)]
use crate::{Error, Result, sys::time::TimeVal};
use std::sync::atomic::{AtomicU64, Ordering};
use windows_sys::Win32::{
    Foundation::{FILETIME, HANDLE},
    System::Threading::{GetCurrentProcess, GetProcessTimes},
};

pub type rlim_t = u64;
pub const RLIM_INFINITY: u64 = u64::MAX;
pub const RLIMIT_CPU: i32 = 0;
pub const RLIMIT_FSIZE: i32 = 1;
pub const RLIMIT_DATA: i32 = 2;
pub const RLIMIT_STACK: i32 = 3;
pub const RLIMIT_CORE: i32 = 4;
pub const RLIMIT_NPROC: i32 = 6;
pub const RLIMIT_NOFILE: i32 = 7;
pub const RLIMIT_MEMLOCK: i32 = 8;
// The caller converts resource IDs by transmute. Preserve every i32 bit pattern.
#[repr(transparent)]
#[derive(Copy, Clone)]
pub struct Resource(i32);
pub fn getrlimit(r: Resource) -> Result<(rlim_t, rlim_t)> {
    if r.0 == RLIMIT_NOFILE {
        return Ok((crate::fd::LIMIT as u64, crate::fd::LIMIT as u64));
    }
    Err(Error::ENOTSUP)
}
pub fn setrlimit(_: Resource, _: rlim_t, _: rlim_t) -> Result<()> {
    Err(Error::ENOTSUP)
}
pub enum UsageWho {
    RUSAGE_SELF,
    RUSAGE_CHILDREN,
}
#[derive(Copy, Clone, Debug)]
pub struct Usage {
    user: TimeVal,
    kernel: TimeVal,
    peak_kib: usize,
    signals: u64,
}
impl Usage {
    pub fn signals(&self) -> u64 {
        self.signals
    }
    pub fn max_rss(&self) -> usize {
        self.peak_kib
    }
    pub fn user_time(&self) -> TimeVal {
        self.user
    }
    pub fn system_time(&self) -> TimeVal {
        self.kernel
    }
}
static CHILD_PEAK: AtomicU64 = AtomicU64::new(0);
static CHILD_USER: AtomicU64 = AtomicU64::new(0);
static CHILD_SYSTEM: AtomicU64 = AtomicU64::new(0);
fn times(h: HANDLE) -> Result<Usage> {
    let mut start = FILETIME::default();
    let mut end = FILETIME::default();
    let mut system = FILETIME::default();
    let mut user = FILETIME::default();
    if unsafe { GetProcessTimes(h, &mut start, &mut end, &mut system, &mut user) } == 0 {
        return Err(Error::EIO);
    }
    let ticks =
        |t: FILETIME| TimeVal((u64::from(t.dwHighDateTime) << 32) | u64::from(t.dwLowDateTime));
    use windows_sys::Win32::System::ProcessStatus::{
        K32GetProcessMemoryInfo, PROCESS_MEMORY_COUNTERS,
    };
    let mut counters = PROCESS_MEMORY_COUNTERS::default();
    let n = size_of::<PROCESS_MEMORY_COUNTERS>() as u32;
    if unsafe { K32GetProcessMemoryInfo(h, &mut counters, n) } == 0 {
        return Err(Error::EIO);
    }
    Ok(Usage {
        user: ticks(user),
        kernel: ticks(system),
        peak_kib: counters.PeakWorkingSetSize / 1024,
        signals: crate::signal::count(),
    })
}
pub(crate) fn reaped(h: HANDLE) {
    if let Ok(usage) = times(h) {
        CHILD_PEAK.fetch_max(usage.peak_kib as u64, Ordering::Relaxed);
        CHILD_USER.fetch_add(usage.user.0, Ordering::Relaxed);
        CHILD_SYSTEM.fetch_add(usage.kernel.0, Ordering::Relaxed);
    }
}
pub fn getrusage(who: UsageWho) -> Result<Usage> {
    match who {
        UsageWho::RUSAGE_SELF => times(unsafe { GetCurrentProcess() }),
        UsageWho::RUSAGE_CHILDREN => Ok(Usage {
            peak_kib: CHILD_PEAK.load(Ordering::Relaxed) as usize,
            signals: 0,
            user: TimeVal(CHILD_USER.load(Ordering::Relaxed)),
            kernel: TimeVal(CHILD_SYSTEM.load(Ordering::Relaxed)),
        }),
    }
}
