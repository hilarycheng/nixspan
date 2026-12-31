//! Exercise the actual Rust Unix APIs through the Native launcher.
#![feature(restricted_std, random)]
use std::backtrace::{Backtrace, BacktraceStatus};
use std::os::unix::fs::{DirEntryExt, MetadataExt};
use std::random::{DefaultRandomSource, RandomSource};
use std::{env, fs, io, process::Command, thread};

pub fn smoke() -> io::Result<()> {
    if env::args().nth(1).as_deref() == Some("child") {
        return Ok(());
    }
    assert_eq!(env::args().nth(1).as_deref(), Some("argument"));
    println!("PASS std args");
    let exe = env::current_exe()?;
    assert!(exe.is_absolute() && exe.ends_with("stdprobe.exe"));
    println!("PASS std current_exe");
    assert_eq!(unsafe { libc::sysconf(libc::_SC_PAGESIZE) }, 4096);
    fs::write("probe.tmp", b"Nixspan")?;
    assert_eq!(fs::read("probe.tmp")?, b"Nixspan");
    let meta = fs::metadata("probe.tmp")?;
    let entry = fs::read_dir(".")?
        .find_map(|item| item.ok().filter(|e| e.file_name() == "probe.tmp"))
        .unwrap();
    assert_eq!(meta.ino(), entry.ino());
    assert_eq!(meta.size(), 7);
    assert!(meta.ino() != 0 && meta.blksize() != 0 && meta.mtime() > 0);
    fs::remove_file("probe.tmp")?;
    let missing = fs::metadata("probe.tmp").unwrap_err();
    assert_eq!(missing.kind(), io::ErrorKind::NotFound);
    assert!(missing.to_string().contains("No such file or directory"));
    println!("PASS std metadata, directory inode and errno");
    let mut bytes = vec![0; 65568];
    DefaultRandomSource.fill_bytes(&mut bytes);
    assert!(bytes[..65536].iter().any(|&b| b != 0));
    assert!(bytes[65536..].iter().any(|&b| b != 0));
    println!("PASS std random");
    let trace = Backtrace::force_capture();
    assert_eq!(trace.status(), BacktraceStatus::Captured);
    println!("PASS std backtrace");
    unsafe extern "C" {
        fn check_thread_name() -> i32;
        fn rt_heap_live() -> usize;
    }
    let mut baseline = 0;
    for i in 0..100 {
        let handle = thread::Builder::new()
            .name("nx-std-test".into())
            .spawn(|| {
                thread::current().name() == Some("nx-std-test")
                    && unsafe { check_thread_name() } == 1
            })?;
        assert!(handle.join().unwrap());
        let live = unsafe { rt_heap_live() };
        if i == 0 {
            baseline = live;
        } else {
            assert_eq!(live, baseline);
        }
    }
    println!("PASS std 100 named threads and TLS allocation balance");
    assert!(Command::new(exe).arg("child").status()?.success());
    println!("PASS std child process");
    Ok(())
}
