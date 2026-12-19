//! Exercise upstream Fish components on the Native ABI. This is not a shell.
#![no_std]
#![no_main]
extern crate alloc;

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

fn run(words: &[WString]) -> i32 {
    let mut argv: Vec<&wstr> = words.iter().map(|s| s.as_ref()).collect();
    let options = [
        wopt(L!("cwd"), NoArgument, 'p'),
        wopt(L!("width"), NoArgument, 'w'),
        wopt(L!("exec"), NoArgument, 'e'),
        wopt(L!("check"), NoArgument, 'c'),
    ];
    let mut parser = WGetopter::new(L!("+pwec"), &options, &mut argv);
    parser.strict_long_opts = true;
    let action = parser.next_opt();
    if parser.next_opt().is_some() {
        return 2;
    }
    let args = &parser.argv[parser.wopt_index..];
    match (action, args) {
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
