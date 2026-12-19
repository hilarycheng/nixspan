//! Win32 backend for Rust programs which need Nixspan's Unix interfaces.
//! The shell runs with Rust std. Native children use the single-threaded C SDK.
#![cfg(all(windows, target_arch = "x86_64"))]

pub mod errno;
pub use errno::Errno as Error;
pub type Result<T> = std::result::Result<T, Error>;
pub mod c;
pub mod fcntl;
pub mod fd;
pub mod fs;
mod interop;
pub mod path;
pub mod sys;
pub mod unistd;
pub mod unix;
pub trait NixPath {
    fn is_empty(&self) -> bool;
}
impl NixPath for std::path::PathBuf {
    fn is_empty(&self) -> bool {
        self.as_os_str().is_empty()
    }
}
mod dir;
pub mod mman;
mod poll;
mod process;
pub mod resource;
pub mod signal;
mod spawn;
mod system;
pub mod termios;
pub mod wait;
