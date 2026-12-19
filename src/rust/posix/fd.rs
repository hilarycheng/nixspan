//! File descriptors are private indices, never Win32 handle values.
//! Keep the open file alive across concurrent close, without holding the table for I/O.
use crate::{Error, Result, c, errno::from_io};
use std::{
    collections::VecDeque,
    fs::File,
    io::{self, IsTerminal, Read, Write},
    marker::PhantomData,
    os::windows::io::{AsHandle, AsRawHandle, OwnedHandle},
    sync::{
        Arc, LazyLock, Mutex,
        atomic::{AtomicI32, Ordering},
    },
};
use windows_sys::Win32::{
    Foundation::{ERROR_BROKEN_PIPE, ERROR_PIPE_NOT_CONNECTED, HANDLE},
    System::{Console::*, Pipes::PeekNamedPipe},
};

pub type RawFd = i32;
pub trait AsRawFd {
    fn as_raw_fd(&self) -> RawFd;
}
pub trait AsFd {
    fn as_fd(&self) -> BorrowedFd<'_>;
}
pub trait IntoRawFd {
    fn into_raw_fd(self) -> RawFd;
}
pub trait FromRawFd {
    /// # Safety
    /// Transfer sole ownership of an open descriptor.
    unsafe fn from_raw_fd(fd: RawFd) -> Self;
}
#[derive(Debug, Copy, Clone)]
pub struct BorrowedFd<'a>(RawFd, PhantomData<&'a OwnedFd>);
#[derive(Debug)]
pub struct OwnedFd(RawFd);
impl<'a> BorrowedFd<'a> {
    /// # Safety
    /// The caller keeps the descriptor open for the borrow.
    pub const unsafe fn borrow_raw(raw: RawFd) -> Self {
        Self(raw, PhantomData)
    }
}
impl AsRawFd for BorrowedFd<'_> {
    fn as_raw_fd(&self) -> RawFd {
        self.0
    }
}
impl AsFd for BorrowedFd<'_> {
    fn as_fd(&self) -> BorrowedFd<'_> {
        *self
    }
}
impl AsRawFd for OwnedFd {
    fn as_raw_fd(&self) -> RawFd {
        self.0
    }
}
impl AsFd for OwnedFd {
    fn as_fd(&self) -> BorrowedFd<'_> {
        BorrowedFd(self.0, PhantomData)
    }
}
impl IntoRawFd for OwnedFd {
    fn into_raw_fd(self) -> RawFd {
        std::mem::ManuallyDrop::new(self).0
    }
}
impl FromRawFd for OwnedFd {
    unsafe fn from_raw_fd(raw: RawFd) -> Self {
        Self(raw)
    }
}
impl<T: AsRawFd + ?Sized> AsRawFd for &T {
    fn as_raw_fd(&self) -> RawFd {
        (**self).as_raw_fd()
    }
}
impl<T: AsFd + ?Sized> AsFd for &T {
    fn as_fd(&self) -> BorrowedFd<'_> {
        (**self).as_fd()
    }
}
impl Drop for OwnedFd {
    fn drop(&mut self) {
        let _ = close(self.0);
    }
}

pub(crate) const LIMIT: usize = 256;
#[derive(Debug, Clone, Copy, PartialEq)]
pub(crate) enum Kind {
    File,
    Reader,
    Writer,
    ConsoleIn,
    ConsoleOut,
    ConsoleErr,
}
pub(crate) struct Open {
    pub file: File,
    pub kind: Kind,
    // Standard streams supplied by a host such as OpenSSH may be overlapped.
    // Only the pipe endpoints created by this SDK go directly to Native code.
    pub host_pipe: bool,
    flags: AtomicI32,
    pending: Mutex<VecDeque<u8>>,
}
impl Open {
    pub fn handle(&self) -> HANDLE {
        self.file.as_raw_handle()
    }
    pub fn flags(&self) -> i32 {
        self.flags.load(Ordering::Relaxed)
    }
    fn can_read(&self) -> Result<bool> {
        let mut available = 0;
        // Peek is serialized with reads but not with writes or closure of other handles.
        let ok = unsafe {
            PeekNamedPipe(
                self.handle(),
                std::ptr::null_mut(),
                0,
                std::ptr::null_mut(),
                &mut available,
                std::ptr::null_mut(),
            )
        };
        if ok != 0 {
            return Ok(available > 0);
        }
        let err = io::Error::last_os_error();
        match err.raw_os_error().map(|e| e as u32) {
            Some(ERROR_BROKEN_PIPE | ERROR_PIPE_NOT_CONNECTED) => Ok(true),
            _ => Err(from_io(err)),
        }
    }
    pub fn ready(&self) -> Result<bool> {
        match self.kind {
            Kind::Reader | Kind::ConsoleIn => {
                let Ok(queue) = self.pending.try_lock() else {
                    return Ok(false);
                };
                if !queue.is_empty() {
                    return Ok(true);
                }
                if self.kind == Kind::Reader {
                    return self.can_read();
                }
                let mut events = 0;
                if unsafe { GetNumberOfConsoleInputEvents(self.handle(), &mut events) } == 0 {
                    return Err(Error::EIO);
                }
                Ok(events > 0)
            }
            Kind::Writer | Kind::ConsoleOut | Kind::ConsoleErr => Err(Error::EBADF),
            Kind::File => Ok(true),
        }
    }
}
#[derive(Clone)]
struct Slot {
    open: Arc<Open>,
    cloexec: bool,
}
impl Slot {
    fn new(file: File, kind: Kind, flags: i32, cloexec: bool, host_pipe: bool) -> Self {
        Self {
            open: Arc::new(Open {
                file,
                kind,
                host_pipe,
                flags: AtomicI32::new(flags),
                pending: Mutex::new(VecDeque::new()),
            }),
            cloexec,
        }
    }
}
static TABLE: LazyLock<Mutex<Vec<Option<Slot>>>> = LazyLock::new(|| {
    fn standard(f: impl AsHandle + IsTerminal, n: i32) -> Option<Slot> {
        let read = n == 0;
        let file = File::from(f.as_handle().try_clone_to_owned().ok()?);
        let kind = if f.is_terminal() {
            if read {
                Kind::ConsoleIn
            } else if n == 1 {
                Kind::ConsoleOut
            } else {
                Kind::ConsoleErr
            }
        } else if unsafe {
            windows_sys::Win32::Storage::FileSystem::GetFileType(file.as_raw_handle())
        } == windows_sys::Win32::Storage::FileSystem::FILE_TYPE_PIPE
        {
            if read { Kind::Reader } else { Kind::Writer }
        } else {
            Kind::File
        };
        Some(Slot::new(
            file,
            kind,
            if read { c::O_RDONLY } else { c::O_WRONLY },
            false,
            matches!(kind, Kind::Reader | Kind::Writer),
        ))
    }
    let mut table = vec![None; LIMIT];
    table[0] = standard(io::stdin(), 0);
    table[1] = standard(io::stdout(), 1);
    table[2] = standard(io::stderr(), 2);
    Mutex::new(table)
});
pub(crate) fn get(fd: i32) -> Result<Arc<Open>> {
    TABLE
        .lock()
        .unwrap()
        .get(fd as usize)
        .and_then(Option::as_ref)
        .map(|s| Arc::clone(&s.open))
        .ok_or(Error::EBADF)
}
fn allocate(table: &mut [Option<Slot>], min: usize, slot: Slot) -> Result<OwnedFd> {
    if min >= LIMIT {
        return Err(Error::EINVAL);
    }
    let fd = table[min..]
        .iter()
        .position(Option::is_none)
        .ok_or(Error::EMFILE)?
        + min;
    table[fd] = Some(slot);
    Ok(OwnedFd(fd as i32))
}
pub(crate) fn register(file: File, kind: Kind, flags: i32, cloexec: bool) -> Result<OwnedFd> {
    allocate(
        &mut TABLE.lock().unwrap(),
        0,
        Slot::new(file, kind, flags, cloexec, false),
    )
}
pub fn pipe() -> Result<(OwnedFd, OwnedFd)> {
    let (r, w) = io::pipe().map_err(from_io)?;
    let r = register(
        OwnedHandle::from(r).into(),
        Kind::Reader,
        c::O_RDONLY,
        false,
    )?;
    let w = register(
        OwnedHandle::from(w).into(),
        Kind::Writer,
        c::O_WRONLY,
        false,
    )?;
    Ok((r, w))
}
pub(crate) fn close(fd: RawFd) -> Result<()> {
    let slot = TABLE
        .lock()
        .unwrap()
        .get_mut(fd as usize)
        .and_then(Option::take);
    slot.map(drop).ok_or(Error::EBADF)?;
    crate::poll::notify();
    Ok(())
}
pub(crate) fn control(fd: i32, op: i32, value: i32) -> Result<i32> {
    let mut table = TABLE.lock().unwrap();
    let slot = table
        .get_mut(fd as usize)
        .and_then(Option::as_mut)
        .ok_or(Error::EBADF)?;
    match op {
        c::F_DUPFD_CLOEXEC => {
            let copy = Slot {
                open: slot.open.clone(),
                cloexec: true,
            };
            Ok(allocate(&mut table, value as usize, copy)?.into_raw_fd())
        }
        c::F_GETFD => Ok(i32::from(slot.cloexec)),
        c::F_SETFD if value & !c::FD_CLOEXEC == 0 => {
            slot.cloexec = value != 0;
            Ok(0)
        }
        c::F_GETFL => Ok(slot.open.flags()),
        c::F_SETFL if (slot.open.flags() ^ value) & !c::O_NONBLOCK == 0 => {
            if value & c::O_NONBLOCK != 0
                && matches!(slot.open.kind, Kind::ConsoleOut | Kind::ConsoleErr)
            {
                return Err(Error::ENOTSUP);
            }
            if slot.open.kind == Kind::Writer {
                use windows_sys::Win32::System::Pipes::*;
                let mode = if value & c::O_NONBLOCK != 0 {
                    PIPE_NOWAIT
                } else {
                    PIPE_WAIT
                };
                if unsafe {
                    SetNamedPipeHandleState(
                        slot.open.handle(),
                        &mode,
                        std::ptr::null(),
                        std::ptr::null(),
                    )
                } == 0
                {
                    return Err(from_io(io::Error::last_os_error()));
                }
            }
            slot.open.flags.store(value, Ordering::Relaxed);
            Ok(0)
        }
        _ => Err(Error::EINVAL),
    }
}
pub(crate) fn is_tty(fd: i32) -> bool {
    get(fd).is_ok_and(|f| {
        matches!(
            f.kind,
            Kind::ConsoleIn | Kind::ConsoleOut | Kind::ConsoleErr
        )
    })
}
unsafe extern "C" {
    // The Win32 side waits for completion before returning either buffer.
    fn ns_pipe_read(handle: HANDLE, buf: *mut u8, len: u32) -> i32;
    fn ns_pipe_write(handle: HANDLE, buf: *const u8, len: u32) -> i32;
}
fn transferred(n: i32) -> Result<usize> {
    usize::try_from(n).map_err(|_| from_io(io::Error::last_os_error()))
}
pub fn read(fd: i32, buf: &mut [u8]) -> Result<usize> {
    let open = get(fd)?;
    if matches!(
        open.kind,
        Kind::Writer | Kind::ConsoleOut | Kind::ConsoleErr
    ) {
        return Err(Error::EBADF);
    }
    if buf.is_empty() {
        return Ok(0);
    }
    let nonblock = open.flags() & c::O_NONBLOCK != 0;
    let mut pending = if nonblock {
        open.pending.try_lock().map_err(|_| Error::EAGAIN)?
    } else {
        open.pending.lock().unwrap()
    };
    if open.kind == Kind::Reader && nonblock && !open.can_read()? {
        return Err(Error::EAGAIN);
    }
    if open.kind == Kind::ConsoleIn {
        if pending.is_empty() {
            let mut input = [0u16; 128];
            let mut count = 0;
            if nonblock {
                let mut events = 0;
                if unsafe { GetNumberOfConsoleInputEvents(open.handle(), &mut events) } == 0 {
                    return Err(Error::EIO);
                }
                if events == 0 {
                    return Err(Error::EAGAIN);
                }
            }
            if unsafe {
                ReadConsoleW(
                    open.handle(),
                    input.as_mut_ptr().cast(),
                    input.len() as u32,
                    &mut count,
                    std::ptr::null_mut(),
                )
            } == 0
            {
                return Err(Error::EIO);
            }
            pending.extend(String::from_utf16_lossy(&input[..count as usize]).bytes());
        }
        let n = buf.len().min(pending.len());
        for (out, b) in buf.iter_mut().zip(pending.drain(..n)) {
            *out = b
        }
        return Ok(n);
    }
    if open.host_pipe {
        return transferred(unsafe {
            ns_pipe_read(open.handle(), buf.as_mut_ptr(), buf.len().min(65536) as u32)
        });
    }
    match (&open.file).read(buf).map_err(from_io) {
        Err(Error::EPIPE) if open.kind == Kind::Reader => Ok(0),
        result => result,
    }
}
pub fn write(fd: i32, buf: &[u8]) -> Result<usize> {
    let open = get(fd)?;
    match open.kind {
        Kind::Reader | Kind::ConsoleIn => Err(Error::EBADF),
        Kind::ConsoleOut | Kind::ConsoleErr => {
            // Windows std handles UTF-8 console output and split UTF-16 writes.
            if open.kind == Kind::ConsoleErr {
                io::stderr().write(buf)
            } else {
                io::stdout()
                    .lock()
                    .write_all(buf)
                    .and_then(|()| io::stdout().flush())
                    .map(|()| buf.len())
            }
            .map_err(from_io)
        }
        Kind::Writer if open.host_pipe => transferred(unsafe {
            ns_pipe_write(open.handle(), buf.as_ptr(), buf.len().min(65536) as u32)
        }),
        Kind::Writer => {
            let n = (&open.file)
                .write(&buf[..buf.len().min(1024)])
                .map_err(from_io)?;
            if n == 0 && !buf.is_empty() {
                return Err(Error::EAGAIN);
            }
            crate::poll::notify();
            Ok(n)
        }
        Kind::File => (&open.file).write(buf).map_err(from_io),
    }
}
pub(crate) fn dup2(fd: i32, target: i32) -> Result<i32> {
    let mut table = TABLE.lock().unwrap();
    let source = table
        .get(fd as usize)
        .and_then(Option::as_ref)
        .ok_or(Error::EBADF)?;
    if target == fd {
        return Ok(fd);
    }
    let copy = Slot {
        open: source.open.clone(),
        cloexec: false,
    };
    let old = table
        .get_mut(target as usize)
        .ok_or(Error::EBADF)?
        .replace(copy);
    drop(table);
    drop(old);
    Ok(target)
}
impl AsRawFd for i32 {
    fn as_raw_fd(&self) -> i32 {
        *self
    }
}
pub(crate) fn snapshot() -> Vec<Option<Arc<Open>>> {
    TABLE
        .lock()
        .unwrap()
        .iter()
        .map(|slot| slot.as_ref().map(|s| s.open.clone()))
        .collect()
}
