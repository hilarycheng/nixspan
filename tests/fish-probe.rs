//! Exercise upstream Fish components on the Native ABI. This is not a shell.
#![no_std]
#![no_main]
extern crate alloc;

#[path = "../src/rust/fd.rs"]
mod fd;
#[path = "../src/rust/native.rs"]
mod native;

use alloc::{boxed::Box, ffi::CString, string::ToString, vec::Vec};
use core::ffi::{CStr, c_char};
use fish_fallback::fish_wcswidth;
use fish_wgetopt::{ArgType::NoArgument, WGetopter, wopt};
use fish_widestring::{bytes2wcstring, osstr2wcstring, prelude::*, wcs2osstring};
use unix_path::Path;
use unix_str::UnixStr;

fn line(bytes: &[u8]) -> i32 {
    i32::from(!native::output(bytes) || !native::output(b"\n"))
}

unsafe extern "C" {
    fn rt_heap_live() -> usize;
}

fn check() -> i32 {
    use core::alloc::Layout;
    #[repr(align(64))]
    struct Aligned([u8; 65]);
    let baseline = unsafe { rt_heap_live() };
    let a = core::hint::black_box(Box::new(Aligned([42; 65])));
    if core::hint::black_box(a.0.as_ptr()).addr() % 64 != 0
        || a.0[64] != 42
        || unsafe { rt_heap_live() } != baseline + 1
    {
        return 1;
    }
    drop(a);
    // The requested size fits, but the alignment header would exceed isize::MAX.
    let limit = Layout::from_size_align(isize::MAX as usize - 63, 64).unwrap();
    // SAFETY: the layout has a nonzero size. Never dereference the result.
    let p = unsafe { alloc::alloc::alloc(limit) };
    if !p.is_null() {
        unsafe { alloc::alloc::dealloc(p, limit) };
        return 1;
    }
    if unsafe { rt_heap_live() } != baseline {
        return 1;
    }
    // Include a literal private-use scalar and bytes that are invalid UTF-8.
    let raw = b"\xff\xef\x98\x80\xe2\x82";
    if wcs2osstring(&bytes2wcstring(raw)).into_vec() != raw {
        return 1;
    }
    if CString::new(wcs2osstring(&bytes2wcstring(b"a\0b")).into_vec()).is_ok() {
        return 1;
    }
    line(b"fish components OK")
}

// A single line exchange with the real console. No shell or command evaluation.
fn terminal() -> i32 {
    unsafe extern "C" {
        fn dup(fd: i32) -> i32;
        fn close(fd: i32) -> i32;
    }
    use fd::AsRawFd;
    let stdin = fd::Fd::new(0);
    let Ok(group) = fd::foreground(stdin.as_raw_fd()) else {
        return 1;
    };
    if group <= 0
        || fd::restore(0, group).is_err()
        || fd::read(-1, &mut [0]) != Err(fd::Error::BadFd)
    {
        return 9;
    }
    let Some((cols, rows)) = native::terminal_size(0) else {
        return 1;
    };
    let copy = unsafe { dup(0) };
    if copy < 0
        || native::terminal_size(copy).is_none()
        || unsafe { close(copy) } != 0
        || native::terminal_size(copy).is_some()
        || native::terminal_size(1).is_none()
        || native::terminal_size(2).is_none()
    {
        return 2;
    }
    if !native::output(alloc::format!("tty {cols}x{rows}\ninput> ").as_bytes()) {
        return 3;
    }
    let mut buf = [0u8; 4096];
    let mut used = 0;
    loop {
        // Split multibyte characters across reads to check byte-stream semantics.
        let end = (used + 2).min(buf.len());
        let n = match fd::read(0, &mut buf[used..end]) {
            Ok(n) => n,
            Err(fd::Error::Interrupted) => return 130,
            Err(_) => return 4,
        };
        if n == 0 {
            return 5;
        }
        used += n;
        if buf[used - 1] == b'\n' {
            break;
        }
        if used == buf.len() {
            return 6;
        }
    }
    let text = bytes2wcstring(&buf[..used - 1]);
    let Some(width) = fish_wcswidth(&text) else {
        return 7;
    };
    if !native::output(alloc::format!("width={width} ").as_bytes()) {
        return 8;
    }
    line(&wcs2osstring(&text).into_vec())
}

fn run(words: &[WString]) -> i32 {
    let mut argv: Vec<&wstr> = words.iter().map(|s| s.as_ref()).collect();
    let options = [
        wopt(L!("tty"), NoArgument, 't'),
        wopt(L!("cwd"), NoArgument, 'p'),
        wopt(L!("width"), NoArgument, 'w'),
        wopt(L!("exec"), NoArgument, 'e'),
        wopt(L!("check"), NoArgument, 'c'),
    ];
    let mut parser = WGetopter::new(L!("+pwect"), &options, &mut argv);
    parser.strict_long_opts = true;
    let action = parser.next_opt();
    if parser.next_opt().is_some() {
        return 2;
    }
    let args = &parser.argv[parser.wopt_index..];
    match (action, args) {
        (Some('t'), []) => terminal(),
        (Some('c'), []) => check(),
        (Some('p'), []) => {
            let Some(cwd) = native::cwd() else {
                return 1;
            };
            let path = Path::new(UnixStr::from_bytes(&cwd));
            let wide = path.to_wstring();
            let bytes = wcs2osstring(&wide).into_vec();
            if !path.is_absolute() || bytes != cwd {
                return 1;
            }
            line(&bytes)
        }
        (Some('w'), [text]) => match fish_wcswidth(text) {
            Some(n) => line(n.to_string().as_bytes()),
            None => 1,
        },
        (Some('e'), [_, ..]) => {
            let mut command = Vec::with_capacity(args.len());
            for &arg in args {
                let Ok(c) = CString::new(wcs2osstring(arg).into_vec()) else {
                    return 2;
                };
                command.push(c);
            }
            native::exec(&command)
        }
        _ => 2,
    }
}

/// # Safety
/// Called by Nixspan crt0 with argc live, NUL-terminated strings.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn main(argc: i32, argv: *const *const c_char) -> i32 {
    if !(1..=1024).contains(&argc) || argv.is_null() {
        return 2;
    }
    let mut words = Vec::with_capacity(argc as usize);
    for i in 0..argc as usize {
        let p = unsafe { *argv.add(i) };
        if p.is_null() {
            return 2;
        }
        let bytes = unsafe { CStr::from_ptr(p) }.to_bytes();
        words.push(osstr2wcstring(UnixStr::from_bytes(bytes)));
    }
    run(&words)
}
