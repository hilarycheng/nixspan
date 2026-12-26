//! Console modes used by a VT terminal. Keep the original input and output bits for restoration.
#![allow(non_camel_case_types)]
use crate::{
    Error, Result,
    errno::from_io,
    fd::{self, AsRawFd, Kind},
};
use std::{
    io,
    sync::{Mutex, OnceLock},
};
use windows_sys::Win32::{
    Foundation::{FALSE, HANDLE, TRUE},
    System::Console::*,
};

bitflags::bitflags! {
    #[derive(Debug,Copy,Clone,PartialEq,Eq)]
    pub struct InputFlags:u32{const ICRNL=1;const INLCR=2;const IXON=4;const IXOFF=8;}
    #[derive(Debug,Copy,Clone,PartialEq,Eq)]
    pub struct LocalFlags:u32{const ECHO=1;const ICANON=2;const IEXTEN=4;const FLUSHO=8;}
    #[derive(Debug,Copy,Clone,PartialEq,Eq)]
    pub struct OutputFlags:u32{const ONLCR=1;const OPOST=2;}
}
pub const VINTR: usize = 0;
pub const VQUIT: usize = 1;
pub const VEOF: usize = 4;
pub const VTIME: usize = 5;
pub const VMIN: usize = 6;
pub const VSUSP: usize = 10;
pub const _POSIX_VDISABLE: u8 = 0xff;
pub const TCSANOW: i32 = 0;
pub enum SpecialCharacterIndices {
    VERASE = 2,
}
pub enum SetArg {
    TCSANOW,
    TCSADRAIN,
}
#[derive(Copy, Clone, Debug, PartialEq, Eq)]
pub struct Termios {
    pub input_flags: InputFlags,
    pub local_flags: LocalFlags,
    pub output_flags: OutputFlags,
    pub control_chars: [u8; 32],
    input: u32,
    output: Option<u32>,
}
pub type termios = Termios;
static MODES: Mutex<()> = Mutex::new(());
static HANDLER: OnceLock<Result<()>> = OnceLock::new();
unsafe extern "system" fn control(kind: u32) -> i32 {
    if kind != CTRL_C_EVENT && kind != CTRL_BREAK_EVENT {
        return FALSE;
    }
    crate::process::interrupt();
    TRUE
}
fn get_mode(handle: HANDLE) -> Result<u32> {
    let mut mode = 0;
    if unsafe { GetConsoleMode(handle, &mut mode) } == 0 {
        return Err(Error::ENOTTY);
    }
    Ok(mode)
}
fn set_mode(handle: HANDLE, mode: u32) -> Result<()> {
    if unsafe { SetConsoleMode(handle, mode) } == 0 {
        return Err(from_io(io::Error::last_os_error()));
    }
    Ok(())
}
pub fn tcgetattr(f: impl AsRawFd) -> Result<Termios> {
    let input = fd::get(f.as_raw_fd())?;
    if input.kind != Kind::ConsoleIn {
        return Err(Error::ENOTTY);
    }
    (*HANDLER.get_or_init(|| {
        if unsafe { SetConsoleCtrlHandler(Some(control), TRUE) } == 0 {
            return Err(Error::EIO);
        }
        // Windows can inherit an ignore-Ctrl+C flag from the launching host.
        // Only an interactive console owner should opt back into delivery.
        if unsafe { SetConsoleCtrlHandler(None, FALSE) } == 0 {
            unsafe { SetConsoleCtrlHandler(Some(control), FALSE) };
            return Err(Error::EIO);
        }
        Ok(())
    }))?;
    let _guard = MODES.lock().unwrap();
    let mode = get_mode(input.handle())?;
    let out = fd::get(1).ok().and_then(|out| get_mode(out.handle()).ok());
    let mut flags = LocalFlags::empty();
    if mode & ENABLE_ECHO_INPUT != 0 {
        flags |= LocalFlags::ECHO
    }
    if mode & ENABLE_LINE_INPUT != 0 {
        flags |= LocalFlags::ICANON | LocalFlags::IEXTEN
    }
    let mut control_chars = [_POSIX_VDISABLE; 32];
    control_chars[VINTR] = 3;
    control_chars[SpecialCharacterIndices::VERASE as usize] = 127;
    control_chars[VEOF] = 4;
    control_chars[VMIN] = 1;
    control_chars[VTIME] = 0;
    Ok(Termios {
        input_flags: if mode & ENABLE_LINE_INPUT != 0 {
            InputFlags::ICRNL
        } else {
            InputFlags::empty()
        },
        local_flags: flags,
        output_flags: OutputFlags::OPOST | OutputFlags::ONLCR,
        control_chars,
        input: mode,
        output: out,
    })
}
fn change(f: i32, m: &Termios, restore: bool) -> Result<()> {
    let input = fd::get(f)?;
    if input.kind != Kind::ConsoleIn {
        return Err(Error::ENOTTY);
    }
    let _guard = MODES.lock().unwrap();
    let mut mode = m.input;
    if !restore {
        let raw = !m.local_flags.contains(LocalFlags::ICANON);
        if raw && (m.control_chars[VMIN] != 1 || m.control_chars[VTIME] != 0) {
            return Err(Error::ENOTSUP);
        }
        mode &= !(ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT | ENABLE_PROCESSED_INPUT);
        if raw {
            mode |= ENABLE_VIRTUAL_TERMINAL_INPUT | ENABLE_EXTENDED_FLAGS;
            mode &= !ENABLE_QUICK_EDIT_MODE;
        } else {
            mode |= ENABLE_LINE_INPUT | ENABLE_PROCESSED_INPUT;
            if m.local_flags.contains(LocalFlags::ECHO) {
                mode |= ENABLE_ECHO_INPUT
            }
        }
    }
    let before = get_mode(input.handle())?;
    set_mode(input.handle(), mode)?;
    if let (Some(output), Ok(out)) = (m.output, fd::get(1)) {
        let flags = if restore {
            output
        } else {
            (output | ENABLE_PROCESSED_OUTPUT | ENABLE_VIRTUAL_TERMINAL_PROCESSING)
                & !DISABLE_NEWLINE_AUTO_RETURN
        };
        if let Err(e) = set_mode(out.handle(), flags) {
            let _ = set_mode(input.handle(), before);
            return Err(e);
        }
    }
    Ok(())
}
pub fn tcsetattr(f: impl AsRawFd, _: SetArg, m: &Termios) -> Result<()> {
    change(f.as_raw_fd(), m, false)
}
pub unsafe fn restore(f: i32, how: i32, m: *const termios) -> i32 {
    if how != TCSANOW || m.is_null() {
        return Error::EINVAL.fail();
    }
    change(f, unsafe { &*m }, true)
        .map(|()| 0)
        .unwrap_or_else(Error::fail)
}
pub struct winsize {
    pub ws_col: u16,
    pub ws_row: u16,
}
pub const TIOCGWINSZ: u32 = 0x5413;
pub unsafe fn ioctl(f: i32, request: u32, size: *mut winsize) -> i32 {
    if request != TIOCGWINSZ || size.is_null() {
        return Error::EINVAL.fail();
    }
    if !fd::is_tty(f) {
        return Error::ENOTTY.fail();
    }
    let Ok(out) = fd::get(1) else {
        return Error::EBADF.fail();
    };
    let mut info = CONSOLE_SCREEN_BUFFER_INFO::default();
    if unsafe { GetConsoleScreenBufferInfo(out.handle(), &mut info) } == 0 {
        return Error::ENOTTY.fail();
    }
    let w = info.srWindow;
    let cols = i32::from(w.Right) - i32::from(w.Left) + 1;
    let rows = i32::from(w.Bottom) - i32::from(w.Top) + 1;
    let (Ok(ws_col), Ok(ws_row)) = (cols.try_into(), rows.try_into()) else {
        return Error::EOVERFLOW.fail();
    };
    unsafe { size.write(winsize { ws_col, ws_row }) };
    0
}
