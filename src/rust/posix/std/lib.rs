//! Keep the compiler's Windows std. Overlay only interfaces used at the POSIX boundary.
pub use std::*;
pub mod os {
    pub use nixspan_posix::{fd, unix};
    pub use std::os::*;
}
pub use nixspan_posix::{fs, path::env};
