use super::{
    signal::{SigSet, SigmaskHow},
    time::TimeSpec,
};
use crate::{Result, cvt};
use std::os::fd::{AsRawFd, BorrowedFd};
use std::ptr::null_mut;
#[derive(Default)]
pub struct FdSet(u32);
impl FdSet {
    pub fn new() -> Self {
        Self::default()
    }
    pub fn insert(&mut self, fd: BorrowedFd<'_>) {
        self.0 |= 1u32 << fd.as_raw_fd()
    }
    pub fn contains(&self, fd: BorrowedFd<'_>) -> bool {
        self.0 & (1u32 << fd.as_raw_fd()) != 0
    }
}
pub fn pselect(
    n: Option<i32>,
    read: &mut FdSet,
    write: Option<&mut FdSet>,
    except: Option<&mut FdSet>,
    ts: &TimeSpec,
    mask: &SigSet,
) -> Result<i32> {
    let bits = read.0 | write.as_ref().map_or(0, |s| s.0) | except.as_ref().map_or(0, |s| s.0);
    let n = n.unwrap_or((32 - bits.leading_zeros()) as i32);
    let mut tv = libc::timeval {
        tv_sec: ts.0.as_secs() as _,
        tv_usec: ts.0.subsec_micros() as _,
    };
    let old = mask.thread_swap_mask(SigmaskHow::SIG_SETMASK)?;
    let ret = cvt(unsafe {
        libc::select(
            n,
            &mut read.0,
            write.map_or(null_mut(), |w| &mut w.0),
            except.map_or(null_mut(), |e| &mut e.0),
            &mut tv,
        )
    });
    old.thread_set_mask()?;
    ret
}
