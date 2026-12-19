// Windows std adapter. Apply a protected owner-only DACL during creation.
use std::{ffi::c_void, io, os::windows::ffi::OsStrExt, path::Path};

#[repr(C)]
struct SecurityAttributes {
    length: u32,
    descriptor: *mut c_void,
    inherit: i32,
}

#[link(name = "advapi32")]
unsafe extern "system" {
    fn ConvertStringSecurityDescriptorToSecurityDescriptorW(
        s: *const u16,
        revision: u32,
        sd: *mut *mut c_void,
        len: *mut u32,
    ) -> i32;
}

#[link(name = "kernel32")]
unsafe extern "system" {
    fn CreateDirectoryW(path: *const u16, attributes: *const SecurityAttributes) -> i32;
    fn LocalFree(mem: *mut c_void) -> *mut c_void;
}

pub fn create(path: &Path) -> io::Result<()> {
    let mut name: Vec<_> = path.as_os_str().encode_wide().collect();
    if name.contains(&0) || !path.is_absolute() || name.len() >= 32767 {
        return Err(io::ErrorKind::InvalidInput.into());
    }
    name.push(0);
    let sddl: Vec<_> = "D:P(A;OICI;FA;;;OW)\0".encode_utf16().collect();
    let mut attributes = SecurityAttributes {
        length: size_of::<SecurityAttributes>() as u32,
        descriptor: std::ptr::null_mut(),
        inherit: 0,
    };
    // SAFETY: both strings are NUL terminated and live through the calls.
    // The descriptor belongs to LocalFree only after successful conversion.
    unsafe {
        if ConvertStringSecurityDescriptorToSecurityDescriptorW(
            sddl.as_ptr(),
            1,
            &raw mut attributes.descriptor,
            std::ptr::null_mut(),
        ) == 0
        {
            return Err(io::Error::last_os_error());
        }
        let result = if CreateDirectoryW(name.as_ptr(), &attributes) == 0 {
            Err(io::Error::last_os_error())
        } else {
            Ok(())
        };
        LocalFree(attributes.descriptor);
        result
    }
}
