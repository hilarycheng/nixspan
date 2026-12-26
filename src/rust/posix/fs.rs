//! Unix ownership and permission bits are for display. File operations check actual access.
use crate::{
    Error, Result, c,
    errno::from_io,
    fd::{self, *},
    path::host,
};
pub use std::fs::{FileType, Permissions};
use std::{
    fs as win,
    io::{self, Read, Seek, SeekFrom, Write},
    os::windows::{
        ffi::OsStrExt,
        fs::OpenOptionsExt as _,
        io::{AsRawHandle, FromRawHandle},
    },
    path::{Path, PathBuf},
    ptr,
};
use windows_sys::Win32::{
    Foundation::{GENERIC_READ, GENERIC_WRITE, INVALID_HANDLE_VALUE, LocalFree},
    Security::{
        Authorization::{ConvertStringSecurityDescriptorToSecurityDescriptorW, SDDL_REVISION_1},
        SECURITY_ATTRIBUTES,
    },
    Storage::FileSystem::*,
};
pub(crate) fn resolve(file: &win::File) -> Result<PathBuf> {
    let mut path = vec![0u16; 32768];
    let n = unsafe {
        GetFinalPathNameByHandleW(
            file.as_raw_handle(),
            path.as_mut_ptr(),
            path.len() as u32,
            0,
        )
    } as usize;
    if n == 0 {
        return Err(from_io(io::Error::last_os_error()));
    }
    if n >= path.len() {
        return Err(Error::ENAMETOOLONG);
    }
    let path = String::from_utf16(&path[..n]).map_err(|_| Error::EILSEQ)?;
    crate::path::unix(Path::new(&path))
}
pub(crate) fn inspect(path: &Path, access: u32, follow: bool) -> io::Result<win::File> {
    let flags = FILE_FLAG_BACKUP_SEMANTICS
        | if follow {
            0
        } else {
            FILE_FLAG_OPEN_REPARSE_POINT
        };
    win::OpenOptions::new()
        .access_mode(access)
        .custom_flags(flags)
        .open(path)
}
#[derive(Debug)]
pub struct Metadata {
    info: win::Metadata,
    mode: u32,
    dev: u64,
    ino: u64,
    changed: i64,
    modified: i64,
}
impl Metadata {
    pub fn is_symlink(&self) -> bool {
        self.info.is_symlink()
    }
}
impl std::ops::Deref for Metadata {
    type Target = win::Metadata;
    fn deref(&self) -> &win::Metadata {
        &self.info
    }
}
fn stat(f: &win::File) -> io::Result<Metadata> {
    let mut id = BY_HANDLE_FILE_INFORMATION::default();
    let mut basic = FILE_BASIC_INFO::default();
    // SAFETY: both buffers match their respective information classes.
    if unsafe { GetFileInformationByHandle(f.as_raw_handle(), &mut id) } == 0
        || unsafe {
            GetFileInformationByHandleEx(
                f.as_raw_handle(),
                FileBasicInfo,
                (&raw mut basic).cast(),
                size_of::<FILE_BASIC_INFO>() as u32,
            )
        } == 0
    {
        return Err(io::Error::last_os_error());
    }
    let unix = |t: i64| t.saturating_sub(116444736000000000);
    unsafe extern "C" {
        fn ns_display_mode(file: *mut std::ffi::c_void, attrs: u32) -> u32;
    }
    Ok(Metadata {
        info: f.metadata()?,
        mode: unsafe { ns_display_mode(f.as_raw_handle(), basic.FileAttributes) },
        dev: id.dwVolumeSerialNumber as u64,
        ino: ((id.nFileIndexHigh as u64) << 32) | id.nFileIndexLow as u64,
        changed: unix(basic.ChangeTime),
        modified: unix(basic.LastWriteTime),
    })
}
pub fn metadata(p: impl AsRef<Path>) -> io::Result<Metadata> {
    crate::path::lookup(p.as_ref(), |p| path_stat(p, true))
}
fn path_stat(path: &Path, follow: bool) -> io::Result<Metadata> {
    let file = match inspect(path, FILE_READ_ATTRIBUTES, follow) {
        Err(e) if e.kind() == io::ErrorKind::NotFound => {
            let image = windows_image(path).ok_or(e)?;
            inspect(Path::new(&image), FILE_READ_ATTRIBUTES, false)?
        }
        result => result?,
    };
    let mut meta = stat(&file)?;
    if meta.mode & 0o100 == 0 && meta.info.is_file() && meta.info.len() >= 3
        && script_shell(path).is_some() {
        meta.mode |= 0o100;
    }
    Ok(meta)
}
pub(crate) fn windows_image(path: &Path) -> Option<String> {
    use windows_sys::Win32::Storage::FileSystem::{FILE_READ_DATA, FILE_EXECUTE};
    unsafe extern "C" {
        fn ns_console_image(file: *mut std::ffi::c_void) -> i32;
    }
    let mut file = path.to_path_buf();
    if !file.extension().is_some_and(|ext| ext.eq_ignore_ascii_case("exe")) {
        if file.try_exists().ok()? { return None; }
        file.as_mut_os_string().push(".exe");
    }
    let handle = inspect(&file, FILE_READ_DATA | FILE_EXECUTE | FILE_READ_ATTRIBUTES, false).ok()?;
    // SAFETY: the file remains open throughout the PE header check.
    if unsafe { ns_console_image(handle.as_raw_handle()) } == 0 { return None; }
    Some(std::path::absolute(file).ok()?.to_str()?.replace('/', "\\"))
}

#[derive(Clone, Copy)]
pub(crate) struct Script {
    pub name: &'static str,
    pub errexit: bool,
}
impl Script {
    pub fn interpreter(self) -> &'static str {
        if self.name == "sh" { "bash" } else { self.name }
    }
}
pub(crate) fn script_shell(path: &Path) -> Option<Script> {
    probe_script(path, false)
}
pub(crate) fn probe_script(path: &Path, installed: bool) -> Option<Script> {
    use windows_sys::Win32::Storage::FileSystem::{FILE_READ_DATA, FILE_EXECUTE};
    unsafe extern "C" {
        fn ns_script_kind(file: *mut std::ffi::c_void) -> i32;
    }
    let file = inspect(path, FILE_READ_DATA | FILE_EXECUTE | FILE_READ_ATTRIBUTES, !installed).ok()?;
    if installed {
        let mut id = BY_HANDLE_FILE_INFORMATION::default();
        // SAFETY: id is live for the synchronous query on the inspected file.
        if unsafe { GetFileInformationByHandle(file.as_raw_handle(), &mut id) } == 0
            || id.nNumberOfLinks != 1
            || id.dwFileAttributes & (FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT) != 0
        {
            return None;
        }
    } else if !file.metadata().ok()?.is_file() {
        return None;
    }
    // SAFETY: the probe reads only this fresh handle, live for the call.
    let kind = unsafe { ns_script_kind(file.as_raw_handle()) };
    let name = match kind {
        1 | 5 => "sh",
        2 | 6 => "bash",
        3 => "python",
        4 => "python3",
        _ => return None,
    };
    Some(Script { name, errexit: matches!(kind, 5 | 6) })
}
pub fn symlink_metadata(p: impl AsRef<Path>) -> io::Result<Metadata> {
    crate::path::lookup(p.as_ref(), |p| path_stat(p, false))
}
pub fn canonicalize(p: impl AsRef<Path>) -> io::Result<PathBuf> {
    Ok(crate::path::unix(&win::canonicalize(host(p)?)?)?)
}
pub fn read_link(p: impl AsRef<Path>) -> io::Result<PathBuf> {
    let target = win::read_link(host(p)?)?;
    if target.is_absolute() {
        return Ok(crate::path::unix(&target)?);
    }
    Ok(target)
}
pub fn rename(a: impl AsRef<Path>, b: impl AsRef<Path>) -> io::Result<()> {
    win::rename(host(a)?, host(b)?)
}
pub fn remove_file(p: impl AsRef<Path>) -> io::Result<()> {
    win::remove_file(host(p)?)
}
pub fn remove_dir_all(p: impl AsRef<Path>) -> io::Result<()> {
    win::remove_dir_all(host(p)?)
}
pub fn read(p: impl AsRef<Path>) -> io::Result<Vec<u8>> {
    win::read(host(p)?)
}
pub fn write(p: impl AsRef<Path>, data: impl AsRef<[u8]>) -> io::Result<()> {
    File::create(p)?.write_all(data.as_ref())
}
pub fn create_dir_all(p: impl AsRef<Path>) -> io::Result<()> {
    DirBuilder::new().recursive(true).create(p)
}

#[derive(Debug)]
pub struct File(pub(crate) OwnedFd);
impl AsRawFd for File {
    fn as_raw_fd(&self) -> i32 {
        self.0.as_raw_fd()
    }
}
impl AsFd for File {
    fn as_fd(&self) -> BorrowedFd<'_> {
        self.0.as_fd()
    }
}
impl FromRawFd for File {
    unsafe fn from_raw_fd(raw: i32) -> Self {
        Self(unsafe { OwnedFd::from_raw_fd(raw) })
    }
}
impl IntoRawFd for File {
    fn into_raw_fd(self) -> i32 {
        self.0.into_raw_fd()
    }
}
impl From<OwnedFd> for File {
    fn from(fd: OwnedFd) -> Self {
        Self(fd)
    }
}
impl From<File> for OwnedFd {
    fn from(f: File) -> Self {
        f.0
    }
}
impl File {
    pub fn options() -> OpenOptions {
        OpenOptions::new()
    }
    pub fn create(path: impl AsRef<Path>) -> io::Result<Self> {
        Self::options()
            .write(true)
            .create(true)
            .truncate(true)
            .open(path)
    }
    pub fn open(path: impl AsRef<Path>) -> io::Result<Self> {
        Self::options().read(true).open(path)
    }
    pub fn metadata(&self) -> io::Result<Metadata> {
        stat(&fd::get(self.as_raw_fd())?.file)
    }
    pub fn sync_all(&self) -> io::Result<()> {
        fd::get(self.as_raw_fd())?.file.sync_all()
    }
    pub fn set_permissions(&self, _: Permissions) -> io::Result<()> {
        Err(Error::ENOTSUP.into())
    }
}
macro_rules! file_io {
    ($ty:ty) => {
        impl Read for $ty {
            fn read(&mut self, b: &mut [u8]) -> io::Result<usize> {
                Ok(fd::read(self.as_raw_fd(), b)?)
            }
        }
        impl Write for $ty {
            fn write(&mut self, b: &[u8]) -> io::Result<usize> {
                Ok(fd::write(self.as_raw_fd(), b)?)
            }
            fn flush(&mut self) -> io::Result<()> {
                (&fd::get(self.as_raw_fd())?.file).flush()
            }
        }
        impl Seek for $ty {
            fn seek(&mut self, pos: SeekFrom) -> io::Result<u64> {
                (&fd::get(self.as_raw_fd())?.file).seek(pos)
            }
        }
    };
}
file_io!(File);
file_io!(&File);
#[derive(Default)]
pub struct OpenOptions {
    read: bool,
    write: bool,
    append: bool,
    create: bool,
    create_new: bool,
    truncate: bool,
    mode: Option<u32>,
    directory: bool,
}
macro_rules! bool_options {($($name:ident),*)=>{$(pub fn $name(&mut self,on:bool)->&mut Self{self.$name=on;self})*}}
impl OpenOptions {
    pub fn new() -> Self {
        Self::default()
    }
    bool_options!(read, write, append, create, create_new, truncate, directory);
    pub fn open(&self, p: impl AsRef<Path>) -> io::Result<File> {
        let path = host(p)?;
        if !self.read && !self.write && !self.append
            || (self.truncate && (!self.write || self.append))
            || (self.directory && (self.write || self.append || self.create || self.create_new))
        {
            return Err(Error::EINVAL.into());
        }
        let mut access = 0;
        if self.read {
            access |= GENERIC_READ
        }
        if self.append {
            access |= FILE_APPEND_DATA | FILE_READ_ATTRIBUTES
        } else if self.write {
            access |= GENERIC_WRITE
        }
        let how = match (self.create_new, self.create, self.truncate) {
            (true, _, _) => CREATE_NEW,
            (_, true, true) => CREATE_ALWAYS,
            (_, true, false) => OPEN_ALWAYS,
            (_, false, true) => TRUNCATE_EXISTING,
            _ => OPEN_EXISTING,
        };
        let mut name: Vec<_> = path.as_os_str().encode_wide().collect();
        if name.contains(&0) || name.len() >= 32767 {
            return Err(Error::EINVAL.into());
        }
        name.push(0);
        let mut attrs = SECURITY_ATTRIBUTES {
            nLength: size_of::<SECURITY_ATTRIBUTES>() as u32,
            ..Default::default()
        };
        let mut sa = ptr::null();
        if self.create || self.create_new {
            // Never create a broadly readable file, even briefly. Unsupported modes fail closed.
            if (self.mode.unwrap_or(0o666) & !crate::sys::stat::mask()) & 0o700 != 0o600 {
                return Err(Error::ENOTSUP.into());
            }
            let sddl: Vec<_> = "D:P(A;;FA;;;OW)\0".encode_utf16().collect();
            if unsafe {
                ConvertStringSecurityDescriptorToSecurityDescriptorW(
                    sddl.as_ptr(),
                    SDDL_REVISION_1,
                    &raw mut attrs.lpSecurityDescriptor,
                    ptr::null_mut(),
                )
            } == 0
            {
                return Err(io::Error::last_os_error());
            }
            sa = &attrs;
        }
        let flags = if how == OPEN_EXISTING {
            FILE_FLAG_BACKUP_SEMANTICS
        } else {
            FILE_ATTRIBUTE_NORMAL
        };
        let h = unsafe {
            CreateFileW(
                name.as_ptr(),
                access,
                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                sa,
                how,
                flags,
                ptr::null_mut(),
            )
        };
        let result = if h == INVALID_HANDLE_VALUE {
            Err(io::Error::last_os_error())
        } else {
            Ok(unsafe { win::File::from_raw_handle(h) })
        };
        if !sa.is_null() {
            unsafe {
                LocalFree(attrs.lpSecurityDescriptor);
            }
        }
        let file = result?;
        if self.directory && !file.metadata()?.is_dir() {
            return Err(Error::ENOTDIR.into());
        }
        let flags = if self.write || self.append {
            if self.read { c::O_RDWR } else { c::O_WRONLY }
        } else {
            c::O_RDONLY
        };
        Ok(File(fd::register(
            file,
            Kind::File,
            flags | if self.append { c::O_APPEND } else { 0 },
            true,
        )?))
    }
}
mod private_dir {
    include!(concat!(env!("NIXSPAN_RUST_SDK"), "/private_dir.rs"));
}
#[derive(Default)]
pub struct DirBuilder {
    recursive: bool,
    mode: Option<u32>,
}
impl DirBuilder {
    pub fn new() -> Self {
        Self::default()
    }
    bool_options!(recursive);
    pub fn create(&self, p: impl AsRef<Path>) -> io::Result<()> {
        if self.mode.unwrap_or(0o777) & !crate::sys::stat::mask() & 0o700 != 0o700 {
            return Err(Error::ENOTSUP.into());
        }
        let path = std::path::absolute(host(p)?)?;
        if !self.recursive {
            return private_dir::create(&path);
        }
        let mut missing = Vec::new();
        for part in path.ancestors() {
            if part.is_dir() {
                break;
            }
            missing.push(part);
        }
        for part in missing.into_iter().rev() {
            if let Err(e) = private_dir::create(part) {
                if e.kind() != io::ErrorKind::AlreadyExists || !part.is_dir() {
                    return Err(e);
                }
            }
        }
        Ok(())
    }
}
pub mod ext {
    use super::*;
    pub trait MetadataExt {
        fn dev(&self) -> u64;
        fn ino(&self) -> u64;
        fn size(&self) -> u64;
        fn ctime(&self) -> i64;
        fn ctime_nsec(&self) -> i64;
        fn mtime(&self) -> i64;
        fn mtime_nsec(&self) -> i64;
        fn mode(&self) -> u32;
        // No SID to uid/gid mapping. Never report ownership by the effective user.
        fn uid(&self) -> u32 {
            u32::MAX
        }
        fn gid(&self) -> u32 {
            u32::MAX
        }
    }
    impl MetadataExt for Metadata {
        fn dev(&self) -> u64 {
            self.dev
        }
        fn ino(&self) -> u64 {
            self.ino
        }
        fn size(&self) -> u64 {
            self.len()
        }
        fn ctime(&self) -> i64 {
            self.changed.div_euclid(10_000_000)
        }
        fn ctime_nsec(&self) -> i64 {
            self.changed.rem_euclid(10_000_000) * 100
        }
        fn mtime(&self) -> i64 {
            self.modified.div_euclid(10_000_000)
        }
        fn mtime_nsec(&self) -> i64 {
            self.modified.rem_euclid(10_000_000) * 100
        }
        fn mode(&self) -> u32 {
            let ty = if self.is_dir() {
                c::S_IFDIR
            } else if self.is_symlink() {
                c::S_IFLNK
            } else {
                c::S_IFREG
            };
            ty | self.mode
        }
    }
    pub trait FileTypeExt {
        fn is_block_device(&self) -> bool {
            false
        }
        fn is_char_device(&self) -> bool {
            false
        }
        fn is_fifo(&self) -> bool {
            false
        }
        fn is_socket(&self) -> bool {
            false
        }
    }
    impl FileTypeExt for FileType {}
    pub trait PermissionsExt {
        fn mode(&self) -> u32;
    }
    impl PermissionsExt for Permissions {
        fn mode(&self) -> u32 {
            if self.readonly() { 0o400 } else { 0o600 }
        }
    }
    pub trait OpenOptionsExt {
        fn mode(&mut self, mode: u32) -> &mut Self;
    }
    impl OpenOptionsExt for OpenOptions {
        fn mode(&mut self, mode: u32) -> &mut Self {
            self.mode = Some(mode);
            self
        }
    }
    pub trait DirBuilderExt {
        fn mode(&mut self, mode: u32) -> &mut Self;
    }
    impl DirBuilderExt for DirBuilder {
        fn mode(&mut self, mode: u32) -> &mut Self {
            self.mode = Some(mode);
            self
        }
    }
    pub fn fchown(_: &File, _: Option<u32>, _: Option<u32>) -> io::Result<()> {
        Err(Error::ENOTSUP.into())
    }
}
