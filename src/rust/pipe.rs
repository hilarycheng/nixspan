// Private Windows std pipes. Only descriptors created here can enter the table.
// Native Nixspan images use their own descriptor table and inheritance protocol.
use super::{AsRawFd, Error, RawFd, Result};
use std::{
    io::{self, Read, Write},
    os::windows::io::{AsRawHandle, RawHandle},
    ptr,
    sync::{Arc, Condvar, Mutex},
    time::{Duration, Instant},
};

// Fish reserves 0 through 9 for user redirections.
const FIRST: usize = 10;
const LIMIT: usize = 32;
type Table = [Option<End>; LIMIT];
static TABLE: Mutex<Table> = Mutex::new([const { None }; LIMIT]);
static CHANGED: Condvar = Condvar::new();

#[derive(Clone)]
enum End {
    Reader(Arc<Mutex<io::PipeReader>>),
    Writer(Arc<io::PipeWriter>),
    ChildOutput(Arc<Mutex<io::PipeReader>>),
}

pub struct OwnedFd(RawFd);

impl AsRawFd for OwnedFd {
    fn as_raw_fd(&self) -> RawFd {
        self.0
    }
}

impl OwnedFd {
    // Detach before export. Never peek through a handle used by a remote reader.
    pub fn into_reader(self) -> Result<io::PipeReader> {
        let mut table = TABLE.lock().unwrap();
        let slot = &mut table[self.0 as usize];
        match slot {
            Some(End::Reader(r)) if Arc::strong_count(r) == 1 => {}
            Some(End::Reader(_)) => return Err(Error::WouldBlock),
            _ => return Err(Error::BadFd),
        }
        let Some(End::Reader(reader)) = slot.take() else {
            unreachable!()
        };
        // The slot has been released and may be reused immediately.
        std::mem::forget(self);
        CHANGED.notify_all();
        Arc::try_unwrap(reader)
            .map_err(|_| Error::WouldBlock)?
            .into_inner()
            .map_err(|_| Error::Io(5))
    }
}

impl Drop for OwnedFd {
    fn drop(&mut self) {
        TABLE.lock().unwrap()[self.0 as usize] = None;
        CHANGED.notify_all();
    }
}

pub fn pipe() -> Result<(OwnedFd, OwnedFd)> {
    let mut table = TABLE.lock().unwrap();
    let mut free = (FIRST..LIMIT).filter(|&i| table[i].is_none());
    let (Some(r), Some(w)) = (free.next(), free.next()) else {
        return Err(Error::TooManyFiles);
    };
    let (reader, writer) = io::pipe().map_err(super::backend::error)?;
    table[r] = Some(End::Reader(Arc::new(Mutex::new(reader))));
    table[w] = Some(End::Writer(Arc::new(writer)));
    Ok((OwnedFd(r as RawFd), OwnedFd(w as RawFd)))
}

// An external writer cannot notify CHANGED. Only blocking reads are supported.
pub fn child_output() -> Result<(OwnedFd, io::PipeWriter)> {
    let mut table = TABLE.lock().unwrap();
    let r = (FIRST..LIMIT)
        .find(|&i| table[i].is_none())
        .ok_or(Error::TooManyFiles)?;
    let (reader, writer) = io::pipe().map_err(super::backend::error)?;
    table[r] = Some(End::ChildOutput(Arc::new(Mutex::new(reader))));
    Ok((OwnedFd(r as RawFd), writer))
}

fn lookup(fd: RawFd, read: bool) -> Result<End> {
    TABLE
        .lock()
        .unwrap()
        .get(fd as usize)
        .and_then(Option::as_ref)
        .filter(|end| matches!(end, End::Reader(_) | End::ChildOutput(_)) == read)
        .cloned()
        .ok_or(Error::BadFd)
}

pub(super) fn read(fd: RawFd, buf: &mut [u8]) -> Result<usize> {
    let (End::Reader(reader) | End::ChildOutput(reader)) = lookup(fd, true)? else {
        return Err(Error::BadFd);
    };
    // Never block the whole descriptor table on a synchronous pipe read.
    reader
        .lock()
        .unwrap()
        .read(buf)
        .map_err(super::backend::error)
}

pub(super) fn write(fd: RawFd, buf: &[u8]) -> Result<usize> {
    let End::Writer(writer) = lookup(fd, false)? else {
        return Err(Error::BadFd);
    };
    // Keep each notification below the pipe buffer size. A larger blocking
    // write could fill the pipe before we published the first notification.
    let result = (&*writer)
        .write(&buf[..buf.len().min(512)])
        .map_err(super::backend::error);
    // Serialize publication with the last readiness check before sleep.
    // Closing the descriptor during a write may leave us holding the last writer.
    let _table = TABLE.lock().unwrap();
    drop(writer);
    CHANGED.notify_all();
    result
}

pub const POLLIN: i16 = 1;
pub const POLLHUP: i16 = 16;
pub const POLLNVAL: i16 = 32;

#[allow(non_camel_case_types)]
pub struct pollfd {
    pub fd: RawFd,
    pub events: i16,
    pub revents: i16,
}

unsafe extern "system" {
    fn PeekNamedPipe(
        pipe: RawHandle,
        buf: *mut u8,
        size: u32,
        read: *mut u32,
        available: *mut u32,
        left: *mut u32,
    ) -> i32;
}

fn ready(table: &Table, fd: RawFd) -> Result<i16> {
    if fd < 0 {
        return Ok(0);
    }
    if fd < FIRST as RawFd {
        return Err(Error::Unsupported);
    }
    let Some(end) = table.get(fd as usize).and_then(Option::as_ref) else {
        return Ok(POLLNVAL);
    };
    let End::Reader(reader) = end else {
        return Err(Error::Unsupported);
    };
    // A concurrent blocking read can stall PeekNamedPipe on a synchronous handle.
    let guard = reader.try_lock().map_err(|_| Error::WouldBlock)?;
    let mut bytes = 0;
    // SAFETY: the guard pins this handle and nobody can read through it here.
    // Only the available-byte count is requested, with no output buffer.
    let ok = unsafe {
        PeekNamedPipe(
            guard.as_raw_handle(),
            ptr::null_mut(),
            0,
            ptr::null_mut(),
            &mut bytes,
            ptr::null_mut(),
        )
    };
    if ok != 0 {
        return Ok(if bytes > 0 { POLLIN } else { 0 });
    }
    let err = io::Error::last_os_error();
    if err.kind() == io::ErrorKind::BrokenPipe {
        return Ok(POLLHUP);
    }
    Err(super::backend::error(err))
}

// Fish requests POLLIN only. Sleep on notifications from this table's writers.
// No inherited or externally writable pipes may use this wait strategy.
pub fn poll(fds: &mut [pollfd], timeout_ms: i32) -> Result<i32> {
    if fds.len() > LIMIT || fds.iter().any(|p| p.events != POLLIN) {
        return Err(Error::Unsupported);
    }
    let start = Instant::now();
    let mut table = TABLE.lock().unwrap();
    loop {
        let mut count = 0;
        for p in &mut *fds {
            p.revents = ready(&table, p.fd)?;
            count += i32::from(p.revents != 0);
        }
        if count > 0 || timeout_ms == 0 {
            return Ok(count);
        }
        if timeout_ms < 0 {
            table = CHANGED.wait(table).unwrap();
        } else {
            let left = Duration::from_millis(timeout_ms as u64).saturating_sub(start.elapsed());
            if left.is_zero() {
                return Ok(0);
            }
            table = CHANGED.wait_timeout(table, left).unwrap().0;
        }
    }
}

pub fn poll_for_fish(fds: &mut [pollfd], timeout_ms: i32) -> i32 {
    unsafe extern "C" {
        fn _errno() -> *mut i32;
    }
    match poll(fds, timeout_ms) {
        Ok(n) => n,
        Err(e) => {
            // SAFETY: the Microsoft CRT owns this thread's errno slot.
            unsafe {
                *_errno() = match e {
                    Error::WouldBlock => 11,  // EAGAIN
                    Error::Unsupported => 40, // ENOSYS
                    _ => 5,                   // EIO
                };
            }
            -1
        }
    }
}
