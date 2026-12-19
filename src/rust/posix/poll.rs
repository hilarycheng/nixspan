//! Wait on console input and local pipe notifications. A foreign writer cannot
//! post our process-local event, so also check its pipe at bounded intervals.
#![allow(non_camel_case_types)]
use crate::{
    Error, Result,
    errno::from_io,
    fd::{self, AsRawFd, BorrowedFd, Kind},
    signal::SigSet,
};
use std::{
    io,
    os::windows::io::{AsRawHandle, FromRawHandle, OwnedHandle},
    ptr,
    sync::{
        Arc, Mutex, Weak,
        atomic::{AtomicUsize, Ordering},
    },
    time::{Duration, Instant},
};
use windows_sys::Win32::{
    Foundation::{WAIT_FAILED, WAIT_TIMEOUT},
    System::Threading::*,
};

pub const POLLIN: i16 = 1;
pub const POLLHUP: i16 = 16;
const POLLNVAL: i16 = 32;
pub type nfds_t = u32;
#[derive(Copy, Clone, Debug)]
pub struct pollfd {
    pub fd: i32,
    pub events: i16,
    pub revents: i16,
}
static WAITERS: Mutex<Vec<Weak<OwnedHandle>>> = Mutex::new(Vec::new());
static EXTERNAL: AtomicUsize = AtomicUsize::new(0);
fn subscribe() -> Result<Arc<OwnedHandle>> {
    let handle = unsafe { CreateEventW(ptr::null(), 0, 0, ptr::null()) };
    if handle.is_null() {
        return Err(from_io(io::Error::last_os_error()));
    }
    let event = Arc::new(unsafe { OwnedHandle::from_raw_handle(handle) });
    let mut table = WAITERS.lock().unwrap();
    table.retain(|weak| weak.strong_count() != 0);
    table.push(Arc::downgrade(&event));
    Ok(event)
}
thread_local! {static WAKE:Result<Arc<OwnedHandle>>=subscribe();}
pub(crate) fn notify() {
    let mut table = WAITERS.lock().unwrap();
    table.retain(|weak| {
        let Some(handle) = weak.upgrade() else {
            return false;
        };
        unsafe {
            SetEvent(handle.as_raw_handle());
        }
        true
    })
}
pub(crate) struct ForeignWriter;
impl ForeignWriter {
    pub fn new() -> Self {
        EXTERNAL.fetch_add(1, Ordering::Release);
        notify();
        Self
    }
}
impl Drop for ForeignWriter {
    fn drop(&mut self) {
        EXTERNAL.fetch_sub(1, Ordering::Release);
        notify();
    }
}
fn wait(fds: &mut [pollfd], timeout: Option<Duration>) -> Result<i32> {
    let start = Instant::now();
    let event = WAKE.with(Clone::clone)?;
    loop {
        let mut count = 0;
        let mut console = None;
        let mut host_pipe = false;
        for item in fds.iter_mut() {
            item.revents = 0;
            if item.fd < 0 {
                continue;
            }
            if item.events != POLLIN {
                return Err(Error::ENOTSUP);
            }
            if let Ok(open) = fd::get(item.fd) {
                if open.ready()? {
                    item.revents = POLLIN
                } else if open.host_pipe {
                    host_pipe = true;
                } else if open.kind == Kind::ConsoleIn {
                    console = Some(open);
                }
            } else {
                item.revents = POLLNVAL
            }
            if item.revents != 0 {
                count += 1;
            }
        }
        if count != 0 {
            return Ok(count);
        }
        let mut ms = INFINITE;
        if let Some(duration) = timeout {
            let left = duration.saturating_sub(start.elapsed());
            if left.is_zero() {
                return Ok(0);
            }
            ms = left.as_millis().clamp(1, u128::from(INFINITE - 1)) as u32;
        }
        if host_pipe || EXTERNAL.load(Ordering::Acquire) > 0 {
            ms = ms.min(10)
        }
        let handles = [
            event.as_raw_handle(),
            console.as_ref().map_or(ptr::null_mut(), |c| c.handle()),
        ];
        match unsafe {
            WaitForMultipleObjects(
                if console.is_some() { 2 } else { 1 },
                handles.as_ptr(),
                0,
                ms,
            )
        } {
            WAIT_FAILED => return Err(from_io(io::Error::last_os_error())),
            WAIT_TIMEOUT if timeout.is_some_and(|d| start.elapsed() >= d) => return Ok(0),
            _ => {}
        }
    }
}
pub unsafe fn poll(p: *mut pollfd, count: nfds_t, ms: i32) -> i32 {
    if count as usize > fd::LIMIT || p.is_null() {
        return Error::EINVAL.fail();
    }
    let fds = unsafe { std::slice::from_raw_parts_mut(p, count as usize) };
    wait(fds, (ms >= 0).then(|| Duration::from_millis(ms as u64))).unwrap_or_else(Error::fail)
}
#[derive(Default)]
pub struct FdSet<'a>(Vec<BorrowedFd<'a>>);
impl<'a> FdSet<'a> {
    pub fn new() -> Self {
        Self::default()
    }
    pub fn insert(&mut self, fd: BorrowedFd<'a>) {
        if !self.0.iter().any(|f| f.as_raw_fd() == fd.as_raw_fd()) {
            self.0.push(fd)
        }
    }
}
pub struct TimeSpec(Duration);
impl TimeSpec {
    pub fn from_duration(d: Duration) -> Self {
        Self(d)
    }
}
pub fn pselect(
    n: Option<i32>,
    read: &mut FdSet<'_>,
    write: Option<&mut FdSet<'_>>,
    except: Option<&mut FdSet<'_>>,
    timeout: &TimeSpec,
    mask: &SigSet,
) -> Result<i32> {
    if n.is_some() || write.is_some() || except.is_some() {
        return Err(Error::ENOTSUP);
    }
    let mut polls: Vec<_> = read
        .0
        .iter()
        .map(|f| pollfd {
            fd: f.as_raw_fd(),
            events: POLLIN,
            revents: 0,
        })
        .collect();
    let prev = mask.thread_swap_mask(crate::signal::SigmaskHow::SIG_SETMASK)?;
    let result = wait(&mut polls, Some(timeout.0));
    prev.thread_set_mask()?;
    if polls.iter().any(|p| p.revents == POLLNVAL) {
        return Err(Error::EBADF);
    }
    read.0.retain(|f| {
        polls
            .iter()
            .any(|p| p.fd == f.as_raw_fd() && p.revents == POLLIN)
    });
    result
}
