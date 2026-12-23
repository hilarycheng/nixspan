//! Process launch ABI consumed by the upstream Fish PosixSpawner.
#![allow(non_camel_case_types)]
use crate::{
    Error, Result,
    fd::{self, Kind, Open},
    process,
    signal::sigset_t,
};
use std::{
    ffi::{CStr, c_char},
    sync::Arc,
};
pub const POSIX_SPAWN_SETPGROUP: i32 = 2;
pub const POSIX_SPAWN_SETSIGDEF: i32 = 4;
pub const POSIX_SPAWN_SETSIGMASK: i32 = 8;
#[derive(Default)]
pub struct posix_spawnattr_t {
    flags: i32,
    group: i32,
    defaults: sigset_t,
    mask: sigset_t,
}
#[derive(Default)]
pub struct posix_spawn_file_actions_t {
    actions: Vec<(i32, i32)>,
}
pub unsafe fn posix_spawnattr_init(attr: *mut posix_spawnattr_t) -> i32 {
    unsafe { attr.write(posix_spawnattr_t::default()) };
    0
}
pub unsafe fn posix_spawnattr_destroy(attr: *mut posix_spawnattr_t) -> i32 {
    unsafe { *attr = posix_spawnattr_t::default() };
    0
}
pub unsafe fn posix_spawnattr_setflags(attr: *mut posix_spawnattr_t, flags: i16) -> i32 {
    let bits = i32::from(flags);
    if bits & !(POSIX_SPAWN_SETPGROUP | POSIX_SPAWN_SETSIGDEF | POSIX_SPAWN_SETSIGMASK) != 0 {
        return Error::ENOTSUP as i32;
    }
    unsafe { (*attr).flags = bits };
    0
}
pub unsafe fn posix_spawnattr_setpgroup(attr: *mut posix_spawnattr_t, group: i32) -> i32 {
    if group < 0 {
        return Error::EINVAL as i32;
    }
    unsafe { (*attr).group = group };
    0
}
pub unsafe fn posix_spawnattr_setsigdefault(
    attr: *mut posix_spawnattr_t,
    sigs: *const sigset_t,
) -> i32 {
    unsafe { (*attr).defaults = *sigs };
    0
}
pub unsafe fn posix_spawnattr_setsigmask(
    attr: *mut posix_spawnattr_t,
    sigs: *const sigset_t,
) -> i32 {
    unsafe { (*attr).mask = *sigs };
    0
}
pub unsafe fn posix_spawn_file_actions_init(a: *mut posix_spawn_file_actions_t) -> i32 {
    unsafe { a.write(posix_spawn_file_actions_t::default()) };
    0
}
pub unsafe fn posix_spawn_file_actions_destroy(a: *mut posix_spawn_file_actions_t) -> i32 {
    // Fish wraps this struct in a Rust type with Drop. Leave a valid, empty
    // value for Rust's automatic field destruction after the explicit cleanup.
    unsafe { *a = posix_spawn_file_actions_t::default() };
    0
}
impl posix_spawn_file_actions_t {
    fn add(&mut self, src: i32, dest: i32) -> i32 {
        if self.actions.len() >= 1024 {
            return Error::E2BIG as i32;
        }
        if src as usize >= fd::LIMIT || dest >= fd::LIMIT as i32 {
            return Error::EBADF as i32;
        }
        self.actions.push((src, dest));
        0
    }
    fn resolve(&self) -> Result<[Option<Arc<Open>>; 3]> {
        // Apply in order to a private snapshot, never to the shell's table.
        let mut slots = fd::snapshot();
        for &(src, dest) in &self.actions {
            if dest < 0 {
                slots[src as usize] = None;
                continue;
            }
            if dest >= 3 {
                return Err(Error::ENOTSUP);
            }
            let from = slots[src as usize].as_ref().ok_or(Error::EBADF)?.clone();
            slots[dest as usize] = Some(from);
        }
        let stdio: [Option<Arc<Open>>; 3] = std::array::from_fn(|i| slots[i].take());
        for (n, open) in stdio.iter().enumerate() {
            let Some(open) = open else { continue };
            if matches!(open.kind, Kind::ConsoleIn | Kind::Reader) && n != 0
                || matches!(
                    open.kind,
                    Kind::ConsoleOut | Kind::ConsoleErr | Kind::Writer
                ) && n == 0
            {
                return Err(Error::EBADF);
            }
        }
        Ok(stdio)
    }
}
pub unsafe fn posix_spawn_file_actions_addclose(
    a: *mut posix_spawn_file_actions_t,
    fd: i32,
) -> i32 {
    unsafe { &mut *a }.add(fd, -1)
}
pub unsafe fn posix_spawn_file_actions_adddup2(
    a: *mut posix_spawn_file_actions_t,
    src: i32,
    dest: i32,
) -> i32 {
    if dest < 0 {
        return Error::EBADF as i32;
    }
    unsafe { &mut *a }.add(src, dest)
}
const LIMIT: usize = 32766;
fn append(out: &mut Vec<u16>, unit: u16) -> Result<()> {
    if out.len() >= LIMIT {
        return Err(Error::E2BIG);
    }
    out.push(unit);
    Ok(())
}
fn quote(out: &mut Vec<u16>, text: &str) -> Result<()> {
    if !out.is_empty() {
        append(out, 32)?
    }
    append(out, 34)?;
    let mut slashes = 0;
    for ch in text.encode_utf16() {
        if ch == 92 {
            slashes += 1;
            continue;
        }
        let count = if ch == 34 { slashes * 2 + 1 } else { slashes };
        for _ in 0..count {
            append(out, 92)?
        }
        slashes = 0;
        append(out, ch)?;
    }
    for _ in 0..slashes * 2 {
        append(out, 92)?
    }
    append(out, 34)
}
// SAFETY: the caller supplies a null-terminated vector of live, terminated C strings.
unsafe fn pack(
    v: *const *mut c_char,
    env: bool,
    mut client: Option<&mut crate::interop::Client<'_>>,
    script: Option<(&str, &str)>,
) -> Result<Vec<u16>> {
    if v.is_null() {
        return Err(Error::EINVAL);
    }
    let mut units = Vec::new();
    // MinGit ships without less. PAGER=cat selects Git's built-in no-pager
    // path, below core.pager, without changing Fish or other processes.
    let mut pager = env && client.as_deref().is_some_and(|c| c.wants_pager_default());
    for i in 0..=1024 {
        let item = unsafe { *v.add(i) };
        if item.is_null() {
            if pager {
                if i == 1024 {
                    return Err(Error::E2BIG);
                }
                for unit in "PAGER=cat".encode_utf16().chain([0]) {
                    append(&mut units, unit)?;
                }
            } else if i == 0 {
                if !env {
                    return Err(Error::EINVAL);
                }
                units.push(0);
            }
            units.push(0);
            return Ok(units);
        }
        if i == 1024 {
            return Err(Error::E2BIG);
        }
        let s = unsafe { CStr::from_ptr(item) }
            .to_str()
            .map_err(|_| Error::EILSEQ)?;
        if s.len() > LIMIT {
            return Err(Error::E2BIG);
        }
        if env {
            let Some((key, _)) = s.split_once('=').filter(|(key, _)| !key.is_empty()) else {
                return Err(Error::EINVAL);
            };
            if key.eq_ignore_ascii_case("PAGER") || key.eq_ignore_ascii_case("GIT_PAGER") {
                pager = false;
            }
            let entry = match client.as_deref() {
                Some(c) => c.environment(s)?,
                None => s.into(),
            };
            for unit in entry.encode_utf16().chain([0]) {
                append(&mut units, unit)?
            }
        } else if let Some((shell, path)) = script {
            if i >= 1022 {
                return Err(Error::E2BIG);
            }
            if i == 0 {
                quote(&mut units, shell)?;
                quote(&mut units, "--")?;
                quote(&mut units, path)?;
            } else {
                quote(&mut units, s)?;
            }
        } else if let Some(c) = client.as_deref_mut() {
            if i == 0 {
                quote(&mut units, &c.image)?
            } else {
                quote(&mut units, &c.argument(s)?)?
            }
        } else {
            quote(&mut units, s)?
        }
    }
    Err(Error::E2BIG)
}
pub unsafe fn posix_spawn(
    pid: *mut i32,
    cmd: *const c_char,
    actions: *const posix_spawn_file_actions_t,
    attr: *const posix_spawnattr_t,
    argv: *const *mut c_char,
    envp: *const *mut c_char,
) -> i32 {
    if pid.is_null() || cmd.is_null() || actions.is_null() || attr.is_null() {
        return Error::EINVAL as i32;
    }
    let call = || -> Result<i32> {
        let path = unsafe { CStr::from_ptr(cmd) }.to_str().map_err(|_| Error::EILSEQ)?;
        let mut console = None;
        let (name, script) = match crate::path::command(path) {
            Ok(name) => (name, None),
            Err(_) => {
                let host = crate::path::host(path)?;
                if let Some(image) = crate::fs::windows_image(&host) {
                    console = Some(image);
                    ("", None)
                } else {
                    let shell = crate::fs::script_shell(&host).ok_or(Error::EACCES)?;
                    ("bash", Some((shell, path)))
                }
            }
        };
        let attr = unsafe { &*attr };
        let stdio = unsafe { &*actions }.resolve()?;
        let group = (attr.flags & POSIX_SPAWN_SETPGROUP != 0).then_some(attr.group);
        // Native programs start with default dispositions. The shell may mask
        // terminal interrupt and quit for background jobs without job control.
        let mask = if attr.flags & POSIX_SPAWN_SETSIGMASK != 0 {
            attr.mask
        } else {
            0
        };
        if mask & !(1 << crate::signal::SIGINT | 1 << crate::signal::SIGQUIT) != 0 {
            return Err(Error::ENOTSUP);
        }
        let mut client = crate::interop::Client::lookup(name)?;
        // Console ports speak the same Unix argv and environment as Native tools.
        let mut adapter = client.as_mut().filter(|c| !c.posix());
        let mut line = unsafe { pack(argv, false, adapter.as_deref_mut(), script) }?;
        let env = unsafe { pack(envp, true, adapter, None) }?;
        let image = match &client {
            None => match console.as_deref() {
                Some(image) => process::Image::Console(image),
                None => process::Image::Native(name),
            },
            Some(c) if c.posix() => process::Image::Port(&c.image),
            Some(c) => process::Image::Client(&c.image),
        };
        process::start(image, &mut line, &env, stdio, group, mask)
    };
    match call() {
        Ok(child) => {
            unsafe { pid.write(child) };
            0
        }
        Err(e) => e as i32,
    }
}
