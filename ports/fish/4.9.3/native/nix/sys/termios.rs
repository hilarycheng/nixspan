use crate::{Result, cvt};
use std::os::fd::{AsFd, AsRawFd};
bitflags::bitflags! {
    #[derive(Copy,Clone,Debug,Eq,PartialEq)]
    pub struct InputFlags:u32{
        const ICRNL=0x100;
        const INLCR=0x40;
        const IXON=0x400;
        const IXOFF=0x1000;
        const _=!0;
    }
    #[derive(Copy,Clone,Debug,Eq,PartialEq)]
    pub struct OutputFlags:u32{const OPOST=1;const ONLCR=4;const _=!0;}
    #[derive(Copy,Clone,Debug,Eq,PartialEq)]
    pub struct LocalFlags:u32{const ICANON=2;const ECHO=8;const IEXTEN=0x8000;const FLUSHO=0x1000;const _=!0;}
}
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct Termios {
    pub input_flags: InputFlags,
    pub output_flags: OutputFlags,
    pub local_flags: LocalFlags,
    pub control_chars: [libc::cc_t; libc::NCCS],
    control_flags: u32,
}
impl From<libc::termios> for Termios {
    fn from(t: libc::termios) -> Self {
        Self {
            input_flags: InputFlags::from_bits_retain(t.c_iflag),
            output_flags: OutputFlags::from_bits_retain(t.c_oflag),
            local_flags: LocalFlags::from_bits_retain(t.c_lflag),
            control_chars: t.c_cc,
            control_flags: t.c_cflag,
        }
    }
}
impl From<Termios> for libc::termios {
    fn from(t: Termios) -> Self {
        Self {
            c_iflag: t.input_flags.bits(),
            c_oflag: t.output_flags.bits(),
            c_lflag: t.local_flags.bits(),
            c_cc: t.control_chars,
            c_cflag: t.control_flags,
        }
    }
}
pub enum SpecialCharacterIndices {
    VERASE = libc::VERASE as isize,
}
pub enum SetArg {
    TCSANOW = libc::TCSANOW as isize,
    TCSADRAIN = libc::TCSADRAIN as isize,
}
pub fn tcgetattr(fd: impl AsFd) -> Result<Termios> {
    let mut out = std::mem::MaybeUninit::uninit();
    cvt(unsafe { libc::tcgetattr(fd.as_fd().as_raw_fd(), out.as_mut_ptr()) })?;
    Ok(unsafe { out.assume_init() }.into())
}
pub fn tcsetattr(fd: impl AsFd, when: SetArg, mode: &Termios) -> Result<()> {
    cvt(unsafe { libc::tcsetattr(fd.as_fd().as_raw_fd(), when as i32, &mode.clone().into()) })
        .map(drop)
}
