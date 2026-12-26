//! Read-only directory iteration. The handle stays in the SDK descriptor table.
use crate::{
    Error, Result,
    errno::from_io,
    fd::{AsRawFd, OwnedFd},
    fs::{self, ext::MetadataExt},
    path,
};
use std::{
    ffi::{CStr, c_char},
    fs::ReadDir,
    path::PathBuf,
    ptr,
};
pub const DT_FIFO: u8 = 1;
pub const DT_CHR: u8 = 2;
pub const DT_DIR: u8 = 4;
pub const DT_BLK: u8 = 6;
pub const DT_REG: u8 = 8;
pub const DT_LNK: u8 = 10;
pub const DT_SOCK: u8 = 12;
pub struct DirEntry {
    pub d_name: [c_char; 1024],
    pub d_ino: u64,
    pub d_type: u8,
}
pub struct DIR {
    fd: OwnedFd,
    path: PathBuf,
    bin: bool,
    client: usize,
    entries: ReadDir,
    entry: DirEntry,
}
impl DIR {
    fn new(s: &str) -> Result<Self> {
        let path = path::host(s)?;
        let fd = fs::File::options()
            .read(true)
            .directory(true)
            .open(s)
            .map_err(from_io)?
            .into();
        let bin = matches!(s, "/bin" | "/bin/" | "/usr/bin" | "/usr/bin/");
        let entries = std::fs::read_dir(&path).map_err(from_io)?;
        Ok(Self {
            fd,
            path,
            bin,
            client: 0,
            entries,
            entry: DirEntry {
                d_name: [0; 1024],
                d_ino: 0,
                d_type: 0,
            },
        })
    }
    fn next(&mut self) -> Result<*mut DirEntry> {
        for item in self.entries.by_ref() {
            let item = item.map_err(from_io)?;
            let os = item.file_name();
            let Some(mut name) = os.to_str() else {
                continue;
            };
            if self.bin {
                let stem = name.strip_suffix(".exe").unwrap_or(name);
                if path::command(&format!("/bin/{stem}")).is_err()
                    || crate::interop::CONSOLE_TOOLS.contains(&stem)
                    || (stem == name && path::installed_script(stem).is_none())
                {
                    continue;
                }
                name = stem;
            }
            if name.len() >= self.entry.d_name.len() {
                return Err(Error::ENAMETOOLONG);
            }
            let ty = item.file_type().map_err(from_io)?;
            self.entry.d_type = if ty.is_symlink() {
                DT_LNK
            } else if ty.is_dir() {
                DT_DIR
            } else {
                DT_REG
            };
            self.entry.d_ino = fs::symlink_metadata(item.path())
                .map(|m| m.ino())
                .unwrap_or_default();
            for (dst, b) in self.entry.d_name.iter_mut().zip(name.bytes().chain([0])) {
                *dst = b as c_char
            }
            return Ok(&raw mut self.entry);
        }
        while self.bin && self.client < crate::interop::CONSOLE_TOOLS.len() {
            let name = crate::interop::CONSOLE_TOOLS[self.client];
            self.client += 1;
            let Ok(meta) = fs::symlink_metadata(format!("/bin/{name}")) else {
                continue;
            };
            if !meta.is_file() || meta.is_symlink() {
                continue;
            }
            self.entry.d_type = DT_REG;
            self.entry.d_ino = meta.ino();
            for (dst, b) in self.entry.d_name.iter_mut().zip(name.bytes().chain([0])) {
                *dst = b as c_char
            }
            return Ok(&raw mut self.entry);
        }
        Ok(ptr::null_mut())
    }
}
pub unsafe fn opendir(name: *const c_char) -> *mut DIR {
    let name = unsafe { CStr::from_ptr(name) };
    match name.to_str().map_err(|_| Error::EILSEQ).and_then(DIR::new) {
        Ok(d) => Box::into_raw(Box::new(d)),
        Err(e) => {
            e.set();
            ptr::null_mut()
        }
    }
}
pub unsafe fn readdir(dir: *mut DIR) -> *mut DirEntry {
    unsafe { &mut *dir }.next().unwrap_or_else(|e| {
        e.set();
        ptr::null_mut()
    })
}
pub unsafe fn dirfd(dir: *mut DIR) -> i32 {
    unsafe { &*dir }.fd.as_raw_fd()
}
pub unsafe fn closedir(dir: *mut DIR) -> i32 {
    drop(unsafe { Box::from_raw(dir) });
    0
}
pub unsafe fn rewinddir(dir: *mut DIR) {
    let d = unsafe { &mut *dir };
    match std::fs::read_dir(&d.path) {
        Ok(entries) => {
            d.client = 0;
            d.entries = entries;
        }
        Err(e) => from_io(e).set(),
    }
}
