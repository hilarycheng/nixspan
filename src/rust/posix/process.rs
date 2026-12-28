//! One suspended image per external stage. Only retained handles confer
//! authority. Never reopen a process by a PID received from the command line.
use crate::{
    Error, Result, c,
    fd::{self, Kind, Open},
    signal::{self, *},
};
use std::{
    collections::HashMap,
    ffi::c_void,
    ptr::{self, NonNull},
    sync::{Arc, Condvar, LazyLock, Mutex},
    thread,
};
use windows_sys::Win32::Foundation::HANDLE;

unsafe extern "C" {
    fn ns_prepare(
        name: *const u16,
        line: *const u16,
        env: *const u16,
        kind: *const u32,
        handles: *const HANDLE,
        pid: *mut i32,
    ) -> *mut c_void;
    fn ns_prepare_windows(
        image: *const u16,
        helpers: i32,
        line: *mut u16,
        env: *const u16,
        kind: *const u32,
        handles: *const HANDLE,
        pid: *mut i32,
    ) -> *mut c_void;
    fn ns_resume(launch: *mut c_void, group: i32) -> i32;
    fn ns_wait(launch: *mut c_void) -> u32;
    fn ns_process(launch: *mut c_void) -> HANDLE;
    fn ns_terminate(launch: *mut c_void, code: u32) -> i32;
    fn ns_release(launch: *mut c_void);
}
struct Launch(NonNull<c_void>);
// SAFETY: ns_prepare returns private process/job handles. Only the one monitor
// runs ns_wait. Cancellation uses immutable handles and the live terminal mailbox.
// Arc keeps the context live until all calls return.
unsafe impl Send for Launch {}
unsafe impl Sync for Launch {}
impl Drop for Launch {
    fn drop(&mut self) {
        unsafe { ns_release(self.0.as_ptr()) }
    }
}
struct Child {
    launch: Arc<Launch>,
    group: i32,
    mask: u64,
    status: Option<i32>,
}
struct Registry {
    children: HashMap<i32, Child>,
    foreground: i32,
}
fn shell() -> i32 {
    std::process::id() as i32
}
static REGISTRY: LazyLock<Mutex<Registry>> = LazyLock::new(|| {
    Mutex::new(Registry {
        children: HashMap::new(),
        foreground: shell(),
    })
});
static REAP: Condvar = Condvar::new();
const SIGNALED: u32 = 0x40000000;
const MAX_CHILDREN: usize = 64;

pub(crate) enum Image<'a> {
    Native(&'a str),
    Port(&'a str),
    Console(&'a str),
    Client(&'a str),
}

pub(crate) fn start(
    image: Image<'_>,
    line: &mut [u16],
    env: &[u16],
    stdio: [Option<Arc<Open>>; 3],
    group: Option<i32>,
    mask: u64,
) -> Result<i32> {
    let path = match image {
        Image::Native(s) | Image::Port(s) | Image::Console(s) | Image::Client(s) => s,
    };
    let name: Vec<_> = path.encode_utf16().chain([0]).collect();
    let mut kinds = [0; 3];
    let mut handles = [ptr::null_mut(); 3];
    let mut foreign = false;
    for (i, open) in stdio.iter().enumerate() {
        let Some(f) = open else { continue };
        handles[i] = f.handle();
        kinds[i] = match f.kind {
            Kind::ConsoleIn => 1,
            Kind::ConsoleOut => 2,
            Kind::ConsoleErr => 3,
            Kind::Reader if f.host_pipe && i == 0 => 9,
            Kind::Writer if f.host_pipe && i != 0 => 9 + i as u32,
            Kind::Reader | Kind::Writer if f.host_pipe => return Err(Error::EBADF),
            Kind::Reader => 4,
            Kind::Writer => {
                foreign = true;
                5
            }
            Kind::File => {
                if i == 0 {
                    6
                } else if f.flags() & c::O_APPEND != 0 {
                    8
                } else {
                    7
                }
            }
        }
    }
    let mut pid = 0;
    let raw = unsafe {
        if !matches!(image, Image::Native(_)) {
            ns_prepare_windows(
                name.as_ptr(),
                if matches!(image, Image::Console(_)) { 2 } else { matches!(image, Image::Client(_)) as i32 },
                line.as_mut_ptr(),
                env.as_ptr(),
                kinds.as_ptr(),
                handles.as_ptr(),
                &mut pid,
            )
        } else {
            ns_prepare(
                name.as_ptr(),
                line.as_ptr(),
                env.as_ptr(),
                kinds.as_ptr(),
                handles.as_ptr(),
                &mut pid,
            )
        }
    };
    // The pool launcher returns -errno in the pid slot on failure.
    // Other backends leave it at zero when they reject an image.
    let launch = Arc::new(Launch(NonNull::new(raw).ok_or_else(|| {
        if pid < 0 { Error::from_raw(-pid) } else { Error::EACCES }
    })?));
    let pgid = match group {
        Some(0) => pid,
        Some(id) => id,
        None => shell(),
    };
    let mut registry = REGISTRY.lock().unwrap();
    if pid <= 0
        || pid == shell()
        || registry.children.len() >= MAX_CHILDREN
        || registry.children.contains_key(&pid)
    {
        return Err(Error::EAGAIN);
    }
    if pgid != pid && pgid != shell() && !registry.children.values().any(|p| p.group == pgid) {
        return Err(Error::EPERM);
    }
    registry.children.insert(
        pid,
        Child {
            launch: launch.clone(),
            group: pgid,
            mask,
            status: None,
        },
    );
    let io = foreign.then(crate::poll::ForeignWriter::new);
    let monitor = launch.clone();
    // Install the monitor before resume. Thread allocation failure must not
    // leave a briefly running child after reporting spawn failure.
    if thread::Builder::new()
        .stack_size(256 * 1024)
        .spawn(move || {
            // The caller holds this lock through resume. A failed resume
            // removes the child and the last Launch owner tears it down.
            if !REGISTRY.lock().unwrap().children.contains_key(&pid) {
                return;
            }
            let code = unsafe { ns_wait(monitor.0.as_ptr()) };
            let status = if code <= 255 {
                (code as i32) << 8
            } else if code & !31 == SIGNALED && code != SIGNALED {
                (code & 31) as i32
            } else {
                125 << 8
            };
            crate::resource::reaped(unsafe { ns_process(monitor.0.as_ptr()) });
            {
                let mut registry = REGISTRY.lock().unwrap();
                if let Some(child) = registry.children.get_mut(&pid) {
                    child.status = Some(status)
                }
            }
            drop(io);
            REAP.notify_all();
            let _ = signal::deliver(SIGCHLD);
        })
        .is_err()
    {
        registry.children.remove(&pid);
        return Err(Error::EAGAIN);
    }
    if unsafe { ns_resume(launch.0.as_ptr(), pgid) } == 0 {
        registry.children.remove(&pid);
        return Err(Error::ENOEXEC);
    }
    Ok(pid)
}

fn matches_pid(id: i32, group: i32, query: i32) -> bool {
    match query {
        -1 => true,
        0 => group == shell(),
        n if n < 0 => n.checked_neg() == Some(group),
        n => n == id,
    }
}
pub(crate) fn wait(query: i32, nohang: bool) -> Result<Option<(i32, i32)>> {
    let mut registry = REGISTRY.lock().unwrap();
    loop {
        let mut found = false;
        let mut ready = None;
        for (&pid, child) in &registry.children {
            if matches_pid(pid, child.group, query) {
                found = true;
                if let Some(code) = child.status {
                    ready = Some((pid, code));
                    break;
                }
            }
        }
        if let Some((pid, status)) = ready {
            let child = registry.children.remove(&pid);
            drop(registry);
            drop(child);
            return Ok(Some((pid, status)));
        }
        if !found {
            return Err(Error::ECHILD);
        }
        if nohang {
            return Ok(None);
        }
        registry = REAP.wait(registry).unwrap();
    }
}
pub(crate) fn group(pid: i32) -> Result<i32> {
    if pid == 0 || pid == shell() {
        return Ok(shell());
    }
    REGISTRY
        .lock()
        .unwrap()
        .children
        .get(&pid)
        .map(|c| c.group)
        .ok_or(Error::ESRCH)
}
pub(crate) fn set_group(pid: i32, pg: i32) -> Result<()> {
    if pid < 0 || pg < 0 {
        return Err(Error::EINVAL);
    }
    let pid = if pid == 0 { shell() } else { pid };
    let pg = if pg == 0 { pid } else { pg };
    // Spawn establishes membership atomically. A post-exec modification is forbidden.
    if group(pid)? == pg {
        Ok(())
    } else {
        Err(Error::EACCES)
    }
}
pub(crate) fn foreground(f: i32) -> Result<i32> {
    if !fd::is_tty(f) {
        return Err(Error::ENOTTY);
    }
    Ok(REGISTRY.lock().unwrap().foreground)
}
pub(crate) fn give(f: i32, pg: i32) -> Result<()> {
    if !fd::is_tty(f) {
        return Err(Error::ENOTTY);
    }
    let mut registry = REGISTRY.lock().unwrap();
    if pg != shell() && !registry.children.values().any(|p| p.group == pg) {
        return Err(Error::EINVAL);
    }
    registry.foreground = pg;
    Ok(())
}
pub(crate) fn signal(pid: i32, sig: i32) -> Result<()> {
    if !matches!(sig, 0 | SIGKILL | SIGINT | SIGTERM | SIGQUIT | SIGHUP) {
        return Err(Error::ENOTSUP);
    }
    let registry = REGISTRY.lock().unwrap();
    let mut matched = false;
    for (&id, child) in &registry.children {
        if !matches_pid(id, child.group, pid) || child.status.is_some() {
            continue;
        }
        matched = true;
        if sig == 0 || child.mask & (1 << sig) != 0 {
            continue;
        }
        if unsafe { ns_terminate(child.launch.0.as_ptr(), SIGNALED | sig as u32) } == 0 {
            return Err(Error::EIO);
        }
    }
    if !matched {
        return Err(Error::ESRCH);
    }
    Ok(())
}
pub(crate) fn interrupt() {
    let pg = REGISTRY.lock().unwrap().foreground;
    if pg != shell() {
        let _ = signal(-pg, SIGINT);
    } else {
        let _ = signal::deliver(SIGINT);
    }
}
#[unsafe(no_mangle)]
extern "C" fn ns_foreground(pid: i32) -> i32 {
    let r = REGISTRY.lock().unwrap();
    i32::from(
        r.children
            .get(&pid)
            .is_some_and(|child| child.group == r.foreground && child.mask & (1 << SIGINT) == 0),
    )
}
