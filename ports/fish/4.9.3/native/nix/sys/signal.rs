use crate::{Error, Result, cvt, unistd::Pid};
use std::ptr::{null, null_mut};

macro_rules! signals {
    ($($sig:ident),*) => {
        #[repr(i32)]
        #[derive(Clone,Copy,Debug,Eq,PartialEq,Hash)]
        pub enum Signal { $($sig=libc::$sig),* }
        impl Signal{
            pub const fn as_str(self)->&'static str{match self{$(Self::$sig=>stringify!($sig)),*}}
        }
        impl TryFrom<i32> for Signal{
            type Error=Error;
            fn try_from(n:i32)->Result<Self>{match n{$(libc::$sig=>Ok(Self::$sig),)* _=>Err(Error::EINVAL)}}
        }
    };
}
signals!(
    SIGHUP, SIGINT, SIGQUIT, SIGILL, SIGTRAP, SIGABRT, SIGBUS, SIGFPE, SIGKILL, SIGUSR1, SIGSEGV,
    SIGUSR2, SIGPIPE, SIGALRM, SIGTERM, SIGCHLD, SIGCONT, SIGSTOP, SIGTSTP, SIGTTIN, SIGTTOU,
    SIGURG, SIGXCPU, SIGXFSZ, SIGVTALRM, SIGPROF, SIGWINCH, SIGIO, SIGSYS
);
pub fn kill(pid: Pid, sig: impl Into<Option<Signal>>) -> Result<()> {
    cvt(unsafe { libc::kill(pid.as_raw(), sig.into().map_or(0, |s| s as i32)) }).map(drop)
}
pub fn killpg(group: Pid, sig: impl Into<Option<Signal>>) -> Result<()> {
    cvt(unsafe { libc::killpg(group.as_raw(), sig.into().map_or(0, |s| s as i32)) }).map(drop)
}
#[repr(i32)]
pub enum SigmaskHow {
    SIG_BLOCK = libc::SIG_BLOCK,
    SIG_UNBLOCK = libc::SIG_UNBLOCK,
    SIG_SETMASK = libc::SIG_SETMASK,
}
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
#[repr(transparent)]
pub struct SigSet(pub(crate) libc::sigset_t);
impl SigSet {
    pub const fn empty() -> Self {
        Self(0)
    }
    pub const fn all() -> Self {
        Self(!1)
    }
    pub fn add(&mut self, sig: Signal) {
        self.0 |= 1 << (sig as u32)
    }
    pub fn remove(&mut self, sig: Signal) {
        self.0 &= !(1 << (sig as u32))
    }
    pub fn contains(&self, sig: Signal) -> bool {
        self.0 & (1 << (sig as u32)) != 0
    }
    pub fn thread_get_mask() -> Result<Self> {
        let mut out = Self::empty();
        sigprocmask(SigmaskHow::SIG_SETMASK, None, Some(&mut out))?;
        Ok(out)
    }
    pub fn thread_set_mask(&self) -> Result<()> {
        sigprocmask(SigmaskHow::SIG_SETMASK, Some(self), None)
    }
    pub fn thread_swap_mask(&self, how: SigmaskHow) -> Result<Self> {
        let mut out = Self::empty();
        sigprocmask(how, Some(self), Some(&mut out))?;
        Ok(out)
    }
}
pub fn sigprocmask(how: SigmaskHow, mask: Option<&SigSet>, old: Option<&mut SigSet>) -> Result<()> {
    cvt(unsafe {
        libc::sigprocmask(
            how as i32,
            mask.map_or(null(), |s| &s.0),
            old.map_or(null_mut(), |s| &mut s.0),
        )
    })
    .map(drop)
}
bitflags::bitflags! {pub struct SaFlags:i32{const SA_RESTART=libc::SA_RESTART;}}
pub enum SigHandler {
    SigDfl,
}
pub struct SigAction(libc::sigaction);
impl SigAction {
    pub fn new(SigHandler::SigDfl: SigHandler, flags: SaFlags, set: SigSet) -> Self {
        Self(libc::sigaction {
            sa_sigaction: libc::SIG_DFL,
            sa_flags: flags.bits(),
            sa_mask: set.0,
        })
    }
}
impl From<SigAction> for libc::sigaction {
    fn from(a: SigAction) -> Self {
        a.0
    }
}
