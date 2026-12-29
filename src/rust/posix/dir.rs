//! Read-only directory iteration. The handle stays in the SDK descriptor table.
use crate::{
    Error, Result,
    errno::from_io,
    fd::{self, AsRawFd, OwnedFd},
    fs::{self, ext::MetadataExt},
    path,
};
use std::{
    ffi::{CStr, c_char},
    fs::ReadDir,
    io,
    mem::{offset_of, size_of_val},
    path::PathBuf,
    ptr,
};
use windows_sys::Win32::{
    Foundation::{
        ERROR_FILE_NOT_FOUND, ERROR_INVALID_FUNCTION, ERROR_INVALID_PARAMETER, ERROR_NO_MORE_FILES,
        ERROR_NOT_SUPPORTED,
    },
    Storage::FileSystem::{
        FILE_ATTRIBUTE_DIRECTORY, FILE_ATTRIBUTE_REPARSE_POINT, FILE_ID_BOTH_DIR_INFO,
        FileIdBothDirectoryInfo, FileIdBothDirectoryRestartInfo, GetFileInformationByHandleEx,
    },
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
enum Cursor {
    Start,
    More,
    Record(usize),
    Fallback(ReadDir),
    End,
}

pub struct DIR {
    fd: OwnedFd,
    path: PathBuf,
    bin: bool,
    client: usize,
    // NTFS supplies the file ID and type in the directory record. Opening
    // every file here blocks Fish's reader during completion autoload.
    batch: Box<[u64]>,
    cursor: Cursor,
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
        Ok(Self {
            fd,
            path,
            bin,
            client: 0,
            batch: vec![0; 2048].into_boxed_slice(),
            cursor: Cursor::Start,
            entry: DirEntry {
                d_name: [0; 1024],
                d_ino: 0,
                d_type: 0,
            },
        })
    }

    fn refill(&mut self, restart: bool) -> Result<Cursor> {
        let open = fd::get(self.fd.as_raw_fd())?;
        let class = if restart {
            FileIdBothDirectoryRestartInfo
        } else {
            FileIdBothDirectoryInfo
        };
        // SAFETY: open keeps the handle alive. The buffer is writable and
        // aligned for the variable-length FILE_ID_BOTH_DIR_INFO records.
        if unsafe {
            GetFileInformationByHandleEx(
                open.handle(),
                class,
                self.batch.as_mut_ptr().cast(),
                size_of_val(&*self.batch) as u32,
            )
        } != 0
        {
            return Ok(Cursor::Record(0));
        }
        let error = io::Error::last_os_error();
        match error.raw_os_error().map(|e| e as u32) {
            Some(ERROR_NO_MORE_FILES | ERROR_FILE_NOT_FOUND) => Ok(Cursor::End),
            // Some filesystems cannot enumerate file IDs. Only switch
            // before returning the first entry, never repeat earlier batches.
            Some(ERROR_INVALID_FUNCTION | ERROR_INVALID_PARAMETER | ERROR_NOT_SUPPORTED)
                if restart =>
            {
                Ok(Cursor::Fallback(
                    std::fs::read_dir(&self.path).map_err(from_io)?,
                ))
            }
            _ => Err(from_io(error)),
        }
    }

    fn read(&mut self) -> Result<Option<(String, u64, u8)>> {
        loop {
            match &mut self.cursor {
                Cursor::Start => self.cursor = self.refill(true)?,
                Cursor::More => self.cursor = self.refill(false)?,
                Cursor::End => return Ok(None),
                Cursor::Fallback(entries) => {
                    let Some(item) = entries.next() else {
                        return Ok(None);
                    };
                    let item = item.map_err(from_io)?;
                    let Ok(name) = item.file_name().into_string() else {
                        continue;
                    };
                    let ty = item.file_type().map_err(from_io)?;
                    let kind = if ty.is_symlink() {
                        DT_LNK
                    } else if ty.is_dir() {
                        DT_DIR
                    } else {
                        DT_REG
                    };
                    let ino = fs::symlink_metadata(item.path())
                        .map(|m| m.ino())
                        .unwrap_or_default();
                    return Ok(Some((name, ino, kind)));
                }
                Cursor::Record(offset) => {
                    const HEADER: usize = offset_of!(FILE_ID_BOTH_DIR_INFO, FileName);
                    let remaining = &self.batch[*offset..];
                    let bytes = size_of_val(remaining);
                    if bytes < size_of::<FILE_ID_BOTH_DIR_INFO>() {
                        return Err(Error::EIO);
                    }
                    // SAFETY: the offset counts whole u64 words. The fixed
                    // header fits, including the first UTF-16 code unit.
                    let ptr = remaining.as_ptr().cast::<FILE_ID_BOTH_DIR_INFO>();
                    let record = unsafe { &*ptr };
                    let next = record.NextEntryOffset as usize;
                    let span = if next == 0 { bytes } else { next };
                    let len = record.FileNameLength as usize;
                    if next % size_of::<u64>() != 0
                        || span > bytes
                        || len == 0
                        || len % 2 != 0
                        || HEADER + len > span
                    {
                        return Err(Error::EIO);
                    }
                    self.cursor = if next == 0 {
                        Cursor::More
                    } else {
                        Cursor::Record(*offset + next / size_of::<u64>())
                    };
                    // SAFETY: the counted name, including any code units
                    // beyond the first one, lies within this record.
                    let name = unsafe {
                        std::slice::from_raw_parts(
                            remaining.as_ptr().cast::<u8>().add(HEADER).cast::<u16>(),
                            len / 2,
                        )
                    };
                    let Ok(name) = String::from_utf16(name) else {
                        continue;
                    };
                    if name == "." || name == ".." {
                        continue;
                    }
                    let kind = if record.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT != 0 {
                        0 // DT_UNKNOWN: let fstatat resolve links and junctions.
                    } else if record.FileAttributes & FILE_ATTRIBUTE_DIRECTORY != 0 {
                        DT_DIR
                    } else {
                        DT_REG
                    };
                    return Ok(Some((name, record.FileId as u64, kind)));
                }
            }
        }
    }

    fn next(&mut self) -> Result<*mut DirEntry> {
        while let Some((filename, ino, kind)) = self.read()? {
            let mut name = filename.as_str();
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
            self.entry.d_type = kind;
            self.entry.d_ino = ino;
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
    d.client = 0;
    d.cursor = Cursor::Start;
}
