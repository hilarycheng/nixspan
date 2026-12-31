//! Keep Cargo's Linux build tools on their locked libc.
#![no_std]
#![allow(non_camel_case_types, unexpected_cfgs)]

#[cfg(not(target_os = "nixspan"))]
pub use host::*;
#[cfg(target_os = "nixspan")]
mod native;
#[cfg(target_os = "nixspan")]
pub use native::*;
