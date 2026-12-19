pub mod ffi {
    use std::ffi::{OsStr, OsString};
    pub trait OsStrExt {
        fn as_bytes(&self) -> &[u8];
        fn from_bytes(bytes: &[u8]) -> OsString;
    }
    impl OsStrExt for OsStr {
        fn from_bytes(input: &[u8]) -> OsString {
            bytes::from_bytes(input.to_vec())
        }
        fn as_bytes(&self) -> &[u8] {
            self.as_encoded_bytes()
        }
    }
    pub trait OsStringExt {
        fn from_vec(bytes: Vec<u8>) -> Self;
        fn into_vec(self) -> Vec<u8>;
    }
    impl OsStringExt for OsString {
        fn from_vec(bytes: Vec<u8>) -> Self {
            bytes::from_bytes(bytes)
        }
        fn into_vec(self) -> Vec<u8> {
            bytes::to_bytes(&self).into_owned()
        }
    }
    mod bytes {
        include!(concat!(env!("NIXSPAN_RUST_SDK"), "/os_bytes.rs"));
    }
}
pub mod io {
    pub use crate::fd::*;
}
pub mod fs {
    pub use crate::fs::ext::*;
}
pub mod prelude {
    pub use super::{ffi::*, fs::*, io::*};
}
