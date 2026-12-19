//! Process-local signal dispatch for Fish. Never pass Unix signal numbers to the CRT.
//! Delivery runs on a normal thread, with no descriptor or child-table lock held.
#![allow(non_camel_case_types)]
use crate::{
    Error, Result,
    unistd::{Pid, getpid},
};
use std::sync::atomic::{AtomicU64, Ordering};
static SIGNALS: AtomicU64 = AtomicU64::new(0);
pub(crate) fn count() -> u64 {
    SIGNALS.load(Ordering::Relaxed)
}
use std::{cell::Cell, ptr, sync::Mutex};
macro_rules! signals{
    ($($name:ident=$n:literal),+ $(,)?)=>{
        #[derive(Copy,Clone,Debug,PartialEq,Eq)]
        #[repr(i32)]
        pub enum Signal{$($name=$n),+}
        $(pub const $name:i32=$n;)+
        impl Signal{
            pub fn as_str(self)->&'static str{match self{$(Self::$name=>stringify!($name)),+}}
        }
        impl TryFrom<i32> for Signal{
            type Error=Error;
            fn try_from(sig:i32)->Result<Self>{match sig{$($n=>Ok(Self::$name),)+ _=>Err(Error::EINVAL)}}
        }
    }
}
signals! {
    SIGHUP=1,SIGINT=2,SIGQUIT=3,SIGILL=4,SIGTRAP=5,SIGABRT=6,SIGBUS=7,
    SIGFPE=8,SIGKILL=9,SIGUSR1=10,SIGSEGV=11,SIGUSR2=12,SIGPIPE=13,
    SIGALRM=14,SIGTERM=15,SIGCHLD=17,SIGCONT=18,SIGSTOP=19,SIGTSTP=20,
    SIGTTIN=21,SIGTTOU=22,SIGURG=23,SIGXCPU=24,SIGXFSZ=25,SIGVTALRM=26,
    SIGPROF=27,SIGWINCH=28,SIGIO=29,SIGSYS=31
}
pub const SIGIOT: i32 = SIGABRT;
pub type sighandler_t = usize;
pub const SIG_DFL: usize = 0;
pub const SIG_IGN: usize = 1;
pub const SA_SIGINFO: i32 = 4;
pub const SA_RESTART: i32 = 0x10000000;
pub const SIG_SETMASK: i32 = 2;
pub type sigset_t = u64;
pub type siginfo_t = std::ffi::c_void;
#[derive(Clone, Copy, Default)]
pub struct sigaction {
    pub sa_sigaction: sighandler_t,
    pub sa_mask: sigset_t,
    pub sa_flags: i32,
}
const EMPTY: sigaction = sigaction {
    sa_sigaction: SIG_DFL,
    sa_mask: 0,
    sa_flags: 0,
};
static ACTIONS: Mutex<[sigaction; 32]> = Mutex::new([EMPTY; 32]);
thread_local! {
    static MASK:Cell<u64>=const{Cell::new(0)};
    static PENDING:Cell<u64>=const{Cell::new(0)};
}
#[derive(Copy, Clone, Debug, PartialEq)]
pub struct SigSet(pub(crate) sigset_t);
pub enum SigmaskHow {
    SIG_SETMASK,
    SIG_BLOCK,
    SIG_UNBLOCK,
}
impl SigSet {
    pub const fn empty() -> Self {
        Self(0)
    }
    pub const fn all() -> Self {
        Self(0xfffffffe)
    }
    pub fn remove(&mut self, s: Signal) {
        self.0 &= !(1 << (s as i32))
    }
    pub fn add(&mut self, s: Signal) {
        self.0 |= 1 << (s as i32)
    }
    pub fn thread_get_mask() -> Result<Self> {
        Ok(Self(MASK.get()))
    }
    pub fn thread_swap_mask(&self, how: SigmaskHow) -> Result<Self> {
        let mut old = Self::empty();
        sigprocmask(how, Some(self), Some(&mut old))?;
        Ok(old)
    }
    pub fn thread_set_mask(&self) -> Result<()> {
        sigprocmask(SigmaskHow::SIG_SETMASK, Some(self), None)
    }
}
pub fn sigprocmask(how: SigmaskHow, set: Option<&SigSet>, prev: Option<&mut SigSet>) -> Result<()> {
    let old = MASK.get();
    if let Some(saved) = prev {
        saved.0 = old;
    }
    if let Some(set) = set {
        let new = match how {
            SigmaskHow::SIG_SETMASK => set.0,
            SigmaskHow::SIG_BLOCK => old | set.0,
            SigmaskHow::SIG_UNBLOCK => old & !set.0,
        } & !(1 << SIGKILL | 1 << SIGSTOP);
        MASK.set(new);
        let mut unblocked = PENDING.get() & !new;
        PENDING.set(PENDING.get() & new);
        while unblocked != 0 {
            let sig = unblocked.trailing_zeros() as i32;
            unblocked &= unblocked - 1;
            deliver(sig)?;
        }
    }
    Ok(())
}
pub enum SigHandler {
    SigDfl,
}
bitflags::bitflags! {pub struct SaFlags:i32{const SA_RESTART=SA_RESTART;}}
pub struct SigAction(sigaction);
impl SigAction {
    pub fn new(_: SigHandler, flags: SaFlags, set: SigSet) -> Self {
        Self(sigaction {
            sa_sigaction: SIG_DFL,
            sa_flags: flags.bits(),
            sa_mask: set.0,
        })
    }
}
impl From<SigAction> for sigaction {
    fn from(a: SigAction) -> Self {
        a.0
    }
}
pub unsafe fn sigemptyset(set: *mut sigset_t) -> i32 {
    unsafe { set.write(0) };
    0
}
pub unsafe fn sigaddset(set: *mut sigset_t, sig: i32) -> i32 {
    if Signal::try_from(sig).is_err() {
        return Error::EINVAL.fail();
    }
    unsafe { *set |= 1 << sig };
    0
}
pub unsafe fn sigaction(sig: i32, act: *const sigaction, old: *mut sigaction) -> i32 {
    if Signal::try_from(sig).is_err() {
        return Error::EINVAL.fail();
    }
    let mut table = ACTIONS.lock().unwrap();
    let slot = &mut table[sig as usize];
    let prior = *slot;
    if let Some(action) = unsafe { act.as_ref() } {
        if matches!(sig, SIGKILL | SIGSTOP) {
            return Error::EINVAL.fail();
        }
        if action.sa_flags & !(SA_SIGINFO | SA_RESTART) != 0
            || action.sa_sigaction > SIG_IGN && action.sa_flags & SA_SIGINFO == 0
        {
            return Error::ENOTSUP.fail();
        }
        *slot = *action;
    }
    if !old.is_null() {
        unsafe { old.write(prior) }
    }
    0
}
pub unsafe fn signal(sig: i32, value: sighandler_t) -> sighandler_t {
    let mut old = EMPTY;
    let act = sigaction {
        sa_sigaction: value,
        ..EMPTY
    };
    if unsafe { sigaction(sig, &act, &mut old) } != 0 {
        return usize::MAX;
    }
    old.sa_sigaction
}
pub(crate) fn deliver(sig: i32) -> Result<()> {
    Signal::try_from(sig)?;
    if MASK.get() & (1 << sig) != 0 {
        PENDING.set(PENDING.get() | (1 << sig));
        return Ok(());
    }
    let action = ACTIONS.lock().unwrap()[sig as usize];
    match action.sa_sigaction {
        SIG_IGN => Ok(()),
        SIG_DFL if matches!(sig, SIGCHLD | SIGWINCH | SIGURG | SIGCONT) => Ok(()),
        SIG_DFL if matches!(sig, SIGINT | SIGQUIT | SIGTERM | SIGHUP | SIGPIPE | SIGKILL) => {
            std::process::exit(128 + sig)
        }
        SIG_DFL => Err(Error::ENOTSUP),
        handler => {
            // SAFETY: the only accepted callbacks are SA_SIGINFO handlers installed
            // through unsafe sigaction(). Fish does not inspect the optional context.
            let f: extern "C" fn(i32, *mut siginfo_t, *mut std::ffi::c_void) =
                unsafe { std::mem::transmute(handler) };
            let old =
                SigSet(action.sa_mask | (1 << sig)).thread_swap_mask(SigmaskHow::SIG_BLOCK)?;
            SIGNALS.fetch_add(1, Ordering::Relaxed);
            f(sig, ptr::null_mut(), ptr::null_mut());
            old.thread_set_mask()
        }
    }
}
pub(crate) fn send(pid: i32, sig: i32) -> Result<()> {
    if pid == getpid().as_raw() {
        if sig == 0 {
            return Ok(());
        }
        return deliver(sig);
    }
    crate::process::signal(pid, sig)
}
pub fn kill(pid: Pid, s: impl Into<Option<Signal>>) -> Result<()> {
    send(pid.as_raw(), s.into().map_or(0, |s| s as i32))
}
pub fn killpg(group: Pid, s: impl Into<Option<Signal>>) -> Result<()> {
    if group.as_raw() <= 0 {
        return Err(Error::EINVAL);
    }
    send(-group.as_raw(), s.into().map_or(0, |s| s as i32))
}
