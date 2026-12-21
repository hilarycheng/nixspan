//! Small CRT and Win32 services used at startup and by Fish's builtins.
#![allow(non_camel_case_types)]
use crate::{Error, path};
use std::{
    cell::RefCell,
    ffi::{CStr, CString, c_char},
    os::windows::ffi::OsStrExt,
    ptr,
};
use windows_sys::Win32::{Storage::FileSystem::GetDriveTypeW, System::WindowsProgramming::*};
pub const _CS_PATH: i32 = 0;
pub const _SC_ARG_MAX: i32 = 0;
pub const _SC_CLK_TCK: i32 = 2;
pub unsafe fn sysconf(name: i32) -> i32 {
    match name {
        _SC_ARG_MAX => 32766,
        _SC_CLK_TCK => 10_000_000, // FILETIME ticks per second
        _ => Error::EINVAL.fail(),
    }
}
pub unsafe fn confstr(key: i32, out: *mut c_char, len: usize) -> usize {
    if key != _CS_PATH {
        Error::EINVAL.set();
        return 0;
    }
    let path = b"/bin\0";
    if len > 0 {
        if out.is_null() {
            Error::EFAULT.set();
            return 0;
        }
        let n = (len - 1).min(path.len() - 1);
        unsafe {
            ptr::copy_nonoverlapping(path.as_ptr().cast(), out, n);
            out.add(n).write(0)
        }
    }
    path.len()
}
pub const MNT_LOCAL: u64 = 1;
pub struct statfs {
    pub f_flags: u64,
}
pub unsafe fn statfs(path: *const c_char, out: *mut statfs) -> i32 {
    let Ok(name) = unsafe { CStr::from_ptr(path) }.to_str() else {
        return Error::EILSEQ.fail();
    };
    let Ok(full) = path::host(name).and_then(|p| p.canonicalize().map_err(crate::errno::from_io))
    else {
        return Error::ENOENT.fail();
    };
    let Some(root) = full.ancestors().last() else {
        return Error::EINVAL.fail();
    };
    let root: Vec<_> = root.as_os_str().encode_wide().chain([0]).collect();
    let f_flags = match unsafe { GetDriveTypeW(root.as_ptr()) } {
        DRIVE_FIXED | DRIVE_REMOVABLE | DRIVE_RAMDISK | DRIVE_CDROM => MNT_LOCAL,
        DRIVE_REMOTE => 0,
        _ => return Error::ENOTSUP.fail(),
    };
    unsafe { out.write(statfs { f_flags }) };
    0
}
pub const LOCK_SH: i32 = 1;
pub const LOCK_EX: i32 = 2;
pub unsafe fn flock(_f: i32, _op: i32) -> i32 {
    Error::ENOTSUP.fail()
}
pub unsafe fn setenv(name: *const c_char, value: *const c_char, overwrite: i32) -> i32 {
    let Ok(key) = unsafe { CStr::from_ptr(name) }.to_str() else {
        return Error::EILSEQ.fail();
    };
    if key.is_empty() || key.contains('=') {
        return Error::EINVAL.fail();
    }
    let Ok(text) = unsafe { CStr::from_ptr(value) }.to_str() else {
        return Error::EILSEQ.fail();
    };
    if overwrite != 0 || std::env::var_os(key).is_none() {
        // On Windows this is safe with other threads.
        unsafe { std::env::set_var(key, text) }
    }
    0
}
pub unsafe fn unsetenv(name: *const c_char) -> i32 {
    let Ok(key) = unsafe { CStr::from_ptr(name) }.to_str() else {
        return Error::EILSEQ.fail();
    };
    if key.is_empty() || key.contains('=') {
        return Error::EINVAL.fail();
    }
    unsafe { std::env::remove_var(key) };
    0
}
// User-name completion contains only the process's current display identity.
#[derive(Clone, Copy)]
pub struct passwd {
    pub pw_name: *const c_char,
}
thread_local! {static USER:RefCell<Option<(CString,passwd,bool)>>=const{RefCell::new(None)};}
pub unsafe fn setpwent() {
    let text = std::env::var("USERNAME")
        .ok()
        .and_then(|s| CString::new(s).ok());
    USER.with(|cell| {
        *cell.borrow_mut() = text.map(|s| {
            let pw = passwd {
                pw_name: s.as_ptr(),
            };
            (s, pw, false)
        })
    })
}
pub unsafe fn getpwent() -> *const passwd {
    USER.with(|cell| {
        if let Some((_, pw, done)) = cell.borrow_mut().as_mut() {
            if !*done {
                *done = true;
                return pw as *const passwd;
            }
        }
        ptr::null()
    })
}
pub unsafe fn endpwent() {
    USER.with(|cell| *cell.borrow_mut() = None)
}
pub unsafe fn localtime_r(t: *const libc::time_t, out: *mut libc::tm) -> *mut libc::tm {
    unsafe extern "C" {
        fn ns_localtime(seconds: i64, tz: *const c_char, out: *mut libc::tm) -> i32;
    }
    if t.is_null() || out.is_null() {
        return ptr::null_mut();
    }
    let tz = std::env::var("TZ").ok().and_then(|s| CString::new(s).ok());
    if unsafe { ns_localtime(*t, tz.as_ref().map_or(ptr::null(), |s| s.as_ptr()), out) } == 0 {
        out
    } else {
        ptr::null_mut()
    }
}
#[repr(C)]
pub struct lconv {
    pub decimal_point: *mut c_char,
    pub thousands_sep: *mut c_char,
    pub grouping: *mut c_char,
}
unsafe extern "C" {
    pub fn localeconv() -> *const lconv;
    #[link_name = "strftime"]
    fn crt_strftime(dst: *mut c_char, n: usize, format: *const c_char, t: *const libc::tm)
    -> usize;
}
pub unsafe fn strftime(
    dst: *mut c_char,
    n: usize,
    format: *const c_char,
    t: *const libc::tm,
) -> usize {
    // UCRT invokes its invalid-parameter handler on unknown specifiers.
    let mut bytes = unsafe { CStr::from_ptr(format) }.to_bytes().iter().copied();
    while let Some(ch) = bytes.next() {
        if ch == b'%'
            && !bytes
                .next()
                .is_some_and(|f| b"aAbBcdHIjmMpSUwWxXyYZz%".contains(&f))
        {
            return 0;
        }
    }
    unsafe { crt_strftime(dst, n, format, t) }
}
pub const LC_MESSAGES: i32 = 100;
pub unsafe fn setlocale(cat: i32, text: *const c_char) -> *mut c_char {
    if cat == LC_MESSAGES {
        // UCRT has no message locale. Only the default C locale is provided.
        if !text.is_null()
            && !matches!(
                unsafe { CStr::from_ptr(text) }.to_bytes(),
                b"" | b"C" | b"POSIX"
            )
        {
            return ptr::null_mut();
        }
        return c"C".as_ptr().cast_mut();
    }
    if cat == libc::LC_CTYPE
        && !text.is_null()
        && unsafe { CStr::from_ptr(text) }.to_bytes() == b"C.UTF-8"
    {
        return unsafe { libc::setlocale(cat, c".UTF-8".as_ptr()) };
    }
    unsafe { libc::setlocale(cat, text) }
}
