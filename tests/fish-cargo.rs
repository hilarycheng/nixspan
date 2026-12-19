// Windows std integration test. The separate Native image exercises PCRE2 on Nixspan.
use fish_widestring::{bytes2wcstring, osstr2wcstring, wcs2bytes, wcs2osstring};
use std::{fs, io};

pub mod fd_readable_set {
    include!(concat!(env!("NIXSPAN_FISH_SRC"), "/fd_readable_set.rs"));
}

fn check_pipes() {
    use fd_readable_set::{FdReadableSet, Timeout, is_fd_readable, poll_fd_readable};
    use fish_common::fd::{self, AsRawFd, Error, pipes::pipe};
    use fish_common::{read_blocked, write_loop};
    use std::time::{Duration, Instant};

    assert_eq!(fish_common::STDOUT_FD.as_raw_fd(), fd::STDOUT_FILENO);
    assert_eq!(fish_common::STDERR_FD.as_raw_fd(), fd::STDERR_FILENO);
    let (r, w) = pipe().unwrap();
    let (second, sender) = pipe().unwrap();
    let fd = r.as_raw_fd();
    assert!(fd >= 10 && w.as_raw_fd() >= 10);
    let mut tty = FdReadableSet::new();
    tty.add(0);
    assert_eq!(tty.check_readable(Timeout::ZERO), -1);
    let mut set = FdReadableSet::new();
    set.add(second.as_raw_fd());
    set.add(-1);
    set.add(fd);
    set.add(fd);
    assert!(!poll_fd_readable(fd));
    let start = Instant::now();
    assert_eq!(
        set.check_readable(Timeout::Duration(Duration::from_millis(10))),
        0
    );
    assert!(start.elapsed() >= Duration::from_millis(10));
    assert_eq!(read_blocked(w.as_raw_fd(), &mut [0]), Err(Error::BadFd));
    assert_eq!(write_loop(&r, b"x"), Err(Error::BadFd));
    let worker = std::thread::spawn(move || {
        std::thread::sleep(Duration::from_millis(25));
        write_loop(&w, b"abc").unwrap();
        w
    });
    let timeout = Timeout::Duration(Duration::from_secs(3));
    assert_eq!(set.check_readable(timeout), 1);
    assert!(set.test(fd) && !set.test(second.as_raw_fd()));
    let w = worker.join().unwrap();
    assert!(is_fd_readable(fd, Timeout::Forever));
    let mut buf = [0; 3];
    assert_eq!(read_blocked(fd, &mut buf), Ok(3));
    assert_eq!(&buf, b"abc");
    assert!(!poll_fd_readable(fd));
    let block = [0x5a; 1025];
    write_loop(&w, &block).unwrap();
    drop(w);
    let mut data = [0; 1025];
    let mut used = 0;
    while used < data.len() {
        assert!(poll_fd_readable(fd));
        let n = read_blocked(fd, &mut data[used..]).unwrap();
        assert!(n > 0);
        used += n;
    }
    assert_eq!(data, block);
    assert_eq!(set.check_readable(timeout), 1);
    assert!(set.test(fd));
    assert_eq!(read_blocked(fd, &mut buf), Ok(0));
    drop(sender);
    assert_eq!(set.check_readable(timeout), 2);
    drop(r);
    assert_eq!(read_blocked(fd, &mut buf), Err(Error::BadFd));
    assert!(!poll_fd_readable(fd));
    set.clear();
    assert_eq!(set.check_readable(Timeout::ZERO), 0);
    drop(second);
    let all: Vec<_> = (0..11).map(|_| pipe().unwrap()).collect();
    assert!(matches!(pipe(), Err(Error::TooManyFiles)));
    drop(all);
    assert!(pipe().is_ok());
    println!("Fish FdReadableSet OK");
}

fn check_transfer() {
    use fish_common::{
        fd::{AsRawFd, Error, pipes::pipe},
        read_blocked, write_loop,
    };
    use std::os::windows::io::{AsRawHandle, RawHandle};
    use std::sync::{Arc, Barrier};
    unsafe extern "C" {
        fn run_native_reader(handle: RawHandle, output: RawHandle) -> i32;
    }
    for (data, expected) in [("\u{9999}\u{6e2f} abc\n", 37), ("short", 38)] {
        let (reader, writer) = pipe().unwrap();
        let original = reader.as_raw_fd();
        let reader = reader.into_reader().unwrap();
        assert_eq!(read_blocked(original, &mut [0]), Err(Error::BadFd));
        // Keep a Rust thread alive across the entire Native fork/exec.
        let sync = Arc::new(Barrier::new(2));
        let worker = sync.clone();
        let thread = std::thread::spawn(move || {
            worker.wait();
            let result = write_loop(&writer, data.as_bytes());
            drop(writer);
            worker.wait();
            result
        });
        sync.wait();
        // SAFETY: the reader stays alive until the synchronous launch returns.
        let status = unsafe { run_native_reader(reader.as_raw_handle(), std::ptr::null_mut()) };
        sync.wait();
        thread.join().unwrap().unwrap();
        assert_eq!(status, expected);
    }
    let (_reader, writer) = io::pipe().unwrap();
    // SAFETY: the live write end must be rejected by the Native side.
    assert_eq!(
        unsafe { run_native_reader(writer.as_raw_handle(), std::ptr::null_mut()) },
        85
    );
    println!("Rust to Native pipe, fork, exec, EOF and status OK");
    if std::env::var_os("NIXSPAN_TEST_PIPELINE").is_none() {
        return;
    }
    use fish_common::fd::pipes::child_output;
    for (data, expected, code) in [
        (
            "skip\n\u{9999}\u{6e2f} abc\nmore\n\u{9999}\u{6e2f} xyz\n",
            "\u{9999}\u{6e2f} abc\n\u{9999}\u{6e2f} xyz\n",
            0,
        ),
        ("other\n", "", 1),
    ] {
        let (input, writer) = pipe().unwrap();
        let input = input.into_reader().unwrap();
        let (reader, output) = child_output().unwrap();
        let thread = std::thread::spawn(move || {
            let mut bytes = [0u8; 128];
            let mut used = 0;
            loop {
                assert!(used < bytes.len());
                let n = read_blocked(reader.as_raw_fd(), &mut bytes[used..]).unwrap();
                if n == 0 {
                    break;
                }
                used += n;
            }
            assert_eq!(&bytes[..used], expected.as_bytes());
        });
        // The fixed fixtures fit in one small write before starting the child.
        write_loop(&writer, data.as_bytes()).unwrap();
        drop(writer);
        // SAFETY: both non-inheritable handles remain live through the call.
        let status = unsafe { run_native_reader(input.as_raw_handle(), output.as_raw_handle()) };
        drop(output);
        thread.join().unwrap();
        assert_eq!(status, code);
    }
    let (reader, _writer) = io::pipe().unwrap();
    // SAFETY: exercise the Native rejection path for a read handle in the output slot.
    assert_eq!(
        unsafe { run_native_reader(reader.as_raw_handle(), reader.as_raw_handle()) },
        91
    );
    println!("Rust to Native cat | grep and back OK");
}

fn check() -> io::Result<()> {
    check_pipes();
    check_transfer();
    use fish_common::{STDOUT_FD, fd, read_blocked, write_loop};
    let mut buf = [0; 3];
    let mut used = 0;
    while used < buf.len() {
        let count = read_blocked(0, &mut buf[used..]).unwrap();
        assert!(count > 0);
        used += count;
    }
    assert_eq!(&buf, b"abc");
    assert_eq!(read_blocked(-1, &mut buf), Err(fd::Error::BadFd));
    assert_eq!(write_loop(&-1, b"x"), Err(fd::Error::BadFd));
    assert_eq!(fd::foreground(0), Err(fd::Error::Unsupported));
    assert_eq!(fd::restore(0, 1), Err(fd::Error::Unsupported));
    fish_common::save_term_foreground_process_group();
    fish_common::restore_term_foreground_process_group_for_exit();
    write_loop(&STDOUT_FD, b"fish-common fd OK\n").unwrap();
    assert!(fish_build_helper::env_var("SystemRoot").is_some());
    for bytes in ["\u{9999}\u{6e2f} 😀".as_bytes(), b"\xff\xef\x98\x80\xe2\x82", b"a\0b"] {
        let os = wcs2osstring(&bytes2wcstring(bytes));
        assert_eq!(wcs2bytes(&osstr2wcstring(&os)), bytes);
    }
    assert!(fish_util::wcsfilecmp(&bytes2wcstring(b"a2"), &bytes2wcstring(b"a10")).is_lt());
    let regex = pcre2::utf32::RegexBuilder::new()
        .ucp(true)
        .build(r"^\p{Han}+$".chars().collect::<Box<[_]>>())
        .unwrap();
    assert!(regex.is_match(&['\u{9999}', '\u{6e2f}']).unwrap());
    assert!(!regex.is_match(&['\u{9999}', 'a']).unwrap());
    let first = fish_tempfile::new_dir()?;
    let second = fish_tempfile::new_dir()?;
    assert_ne!(first.path(), second.path());
    let path = first.path().clone();
    let file = path.join("\u{9999}\u{6e2f} test.txt");
    fs::write(&file, b"fish")?;
    assert_eq!(fs::read(&file)?, b"fish");
    drop(first);
    assert!(!path.try_exists()? && second.path().is_dir());
    let path = second.path().clone();
    drop(second);
    assert!(!path.try_exists()?);
    Ok(())
}

#[unsafe(no_mangle)]
pub extern "C" fn main() -> i32 {
    match check() {
        Ok(()) => {
            println!("Windows std Fish crates OK");
            0
        }
        Err(e) => {
            eprintln!("Fish Cargo check failed {e:?}");
            1
        }
    }
}
