//! Compile against the real Rust std Unix APIs and the Native bindings.
use std::{ffi::OsStr, fs, os::unix::ffi::OsStrExt, process::Command};

pub fn smoke() -> std::io::Result<()> {
    assert_eq!(unsafe { libc::sysconf(libc::_SC_PAGESIZE) }, 4096);
    let path = OsStr::from_bytes(b"probe.tmp");
    fs::write(path, b"Nixspan")?;
    assert_eq!(fs::read(path)?, b"Nixspan");
    fs::remove_file(path)?;
    assert!(Command::new("./true.exe").status()?.success());
    Ok(())
}
