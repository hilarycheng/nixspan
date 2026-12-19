use std::{fmt, io};

unsafe extern "C" {
    fn _errno() -> *mut i32;
}

macro_rules! errors {
    ($($name:ident = $code:literal => $description:literal),+ $(,)?) => {
        #[repr(i32)]
        #[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
        pub enum Errno { $($name = $code,)+ }
        impl Errno {
            pub const fn from_raw(raw: i32) -> Self {
                match raw { $($code => Self::$name,)+ _ => Self::EIO }
            }
            pub const fn desc(self) -> &'static str {
                match self { $(Self::$name => $description,)+ }
            }
        }
    }
}
errors! {
    UnknownErrno=0 => "No error",
    EPERM=1 => "Operation not permitted",
    ENOENT=2 => "No such file or directory",
    ESRCH=3 => "No such process",
    EINTR=4 => "Interrupted system call",
    EIO=5 => "Input/output error",
    ENXIO=6 => "No such device or address",
    E2BIG=7 => "Argument list too long",
    ENOEXEC=8 => "Exec format error",
    EBADF=9 => "Bad file descriptor",
    ECHILD=10 => "No child processes",
    EAGAIN=11 => "Resource temporarily unavailable",
    ENOMEM=12 => "Out of memory",
    EACCES=13 => "Permission denied",
    EFAULT=14 => "Bad address",
    EBUSY=16 => "Device busy",
    EEXIST=17 => "File exists",
    EXDEV=18 => "Cross-device link",
    ENODEV=19 => "No such device",
    ENOTDIR=20 => "Not a directory",
    EISDIR=21 => "Is a directory",
    EINVAL=22 => "Invalid argument",
    ENFILE=23 => "File table overflow",
    EMFILE=24 => "Too many open files",
    ENOTTY=25 => "Not a terminal",
    ETXTBSY=26 => "Text file busy",
    ENOSPC=28 => "No space left",
    ESPIPE=29 => "Illegal seek",
    EROFS=30 => "Read-only file system",
    EPIPE=32 => "Broken pipe",
    ERANGE=34 => "Out of range",
    ENAMETOOLONG=38 => "File name too long",
    ENOSYS=40 => "Function not implemented",
    EILSEQ=42 => "Invalid byte sequence",
    ELOOP=114 => "Too many symbolic links",
    ENOTSUP=129 => "Operation not supported",
    EOVERFLOW=132 => "Value too large",
}

impl Errno {
    pub const EWOULDBLOCK: Self = Self::EAGAIN;
    pub fn set(self) {
        Self::set_raw(self as i32)
    }
    pub fn set_raw(code: i32) {
        // SAFETY: the CRT owns a live thread-local errno slot.
        unsafe {
            *_errno() = code;
        }
    }
    pub fn last_raw() -> i32 {
        unsafe { *_errno() }
    }
    pub fn last() -> Self {
        Self::from_raw(Self::last_raw())
    }
    pub(crate) fn fail(self) -> i32 {
        self.set();
        -1
    }
}

impl fmt::Display for Errno {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str(self.desc())
    }
}
impl std::error::Error for Errno {}
impl From<Errno> for io::Error {
    fn from(e: Errno) -> Self {
        use io::ErrorKind as K;
        let kind = match e {
            Errno::EINTR => K::Interrupted,
            Errno::EAGAIN => K::WouldBlock,
            Errno::EPIPE => K::BrokenPipe,
            Errno::ENOENT => K::NotFound,
            Errno::EACCES | Errno::EPERM => K::PermissionDenied,
            Errno::EINVAL => K::InvalidInput,
            Errno::EEXIST => K::AlreadyExists,
            Errno::EISDIR => K::IsADirectory,
            Errno::ENOTDIR => K::NotADirectory,
            Errno::ENOSYS | Errno::ENOTSUP => K::Unsupported,
            _ => K::Other,
        };
        io::Error::new(kind, e)
    }
}
impl TryFrom<io::Error> for Errno {
    type Error = io::Error;
    fn try_from(e: io::Error) -> std::result::Result<Self, io::Error> {
        Ok(from_io(e))
    }
}
pub(crate) fn from_io(e: io::Error) -> Errno {
    if let Some(error) = e.get_ref().and_then(|inner| inner.downcast_ref::<Errno>()) {
        return *error;
    }
    use io::ErrorKind as K;
    match e.kind() {
        K::Interrupted => Errno::EINTR,
        K::WouldBlock => Errno::EAGAIN,
        K::PermissionDenied => Errno::EACCES,
        K::AlreadyExists => Errno::EEXIST,
        K::NotFound => Errno::ENOENT,
        K::IsADirectory => Errno::EISDIR,
        K::NotADirectory => Errno::ENOTDIR,
        K::InvalidInput => Errno::EINVAL,
        K::InvalidData => Errno::EILSEQ,
        K::BrokenPipe => Errno::EPIPE,
        K::OutOfMemory => Errno::ENOMEM,
        K::Unsupported => Errno::ENOTSUP,
        _ => match e.raw_os_error() {
            Some(6) => Errno::EBADF,
            Some(232) => Errno::EPIPE,
            _ => Errno::EIO,
        },
    }
}
