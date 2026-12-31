use super::*;

pub const FD_CLOEXEC: c_int = 1;
pub const F_DUPFD: c_int = 0;
pub const F_GETFD: c_int = 1;
pub const F_SETFD: c_int = 2;
pub const F_GETFL: c_int = 3;
pub const F_DUPFD_CLOEXEC: c_int = 1030;
pub const O_CLOEXEC: c_int = 0x80000;
pub const O_DIRECTORY: c_int = 0x10000;
pub const O_NOFOLLOW: c_int = 0x20000;
pub const AT_SYMLINK_NOFOLLOW: c_int = 0x100;
pub const AT_EACCESS: c_int = 512;
pub const AT_REMOVEDIR: c_int = 0x200;
pub const AT_SYMLINK_FOLLOW: c_int = 0x400;
pub const O_ACCMODE: c_int = 3;
pub const O_RDONLY: c_int = 0;
pub const O_WRONLY: c_int = 1;
pub const O_RDWR: c_int = 2;
pub const O_CREAT: c_int = 64;
pub const O_EXCL: c_int = 128;
pub const O_TRUNC: c_int = 512;
pub const O_APPEND: c_int = 1024;
pub const O_NONBLOCK: c_int = 2048;
pub const F_SETFL: c_int = 4;
pub const F_GETLK: c_int = 5;
pub const F_SETLK: c_int = 6;
pub const F_SETLKW: c_int = 7;
pub const F_RDLCK: c_int = 0;
pub const F_WRLCK: c_int = 1;
pub const F_UNLCK: c_int = 2;
pub const O_NOCTTY: c_int = 0;
pub const F_OK: c_int = 0;
pub const X_OK: c_int = 1;
pub const W_OK: c_int = 2;
pub const R_OK: c_int = 4;
pub const SEEK_SET: c_int = 0;
pub const SEEK_CUR: c_int = 1;
pub const SEEK_END: c_int = 2;
pub const S_IFMT: mode_t = 0o170000;
pub const S_IFLNK: mode_t = 0o120000;
pub const S_IFREG: mode_t = 0o100000;
pub const S_IFDIR: mode_t = 0o040000;
pub const S_IFIFO: mode_t = 0o010000;
pub const S_IFBLK: mode_t = 0o060000;
pub const S_IFCHR: mode_t = 0o020000;
pub const S_ISUID: mode_t = 0o4000;
pub const S_ISGID: mode_t = 0o2000;
pub const S_ISVTX: mode_t = 0o1000;
pub const S_IRUSR: mode_t = 0o400;
pub const S_IWUSR: mode_t = 0o200;
pub const S_IXUSR: mode_t = 0o100;
pub const S_IRGRP: mode_t = 0o040;
pub const S_IWGRP: mode_t = 0o020;
pub const S_IXGRP: mode_t = 0o010;
pub const S_IROTH: mode_t = 0o004;
pub const S_IWOTH: mode_t = 0o002;
pub const S_IXOTH: mode_t = 0o001;
pub const S_IRWXU: mode_t = 0o700;
pub const S_IRWXG: mode_t = 0o070;
pub const S_IRWXO: mode_t = 0o007;
pub const UTIME_NOW: c_long = 1073741823;
pub const UTIME_OMIT: c_long = 1073741822;
pub const DT_UNKNOWN: c_uchar = 0;
pub const DT_DIR: c_uchar = 4;
pub const DT_REG: c_uchar = 8;
pub const DT_LNK: c_uchar = 10;
pub const PATH_MAX: c_int = 4096;
pub const NAME_MAX: c_int = 255;
pub const AT_FDCWD: c_int = -100;
pub const IOV_MAX: c_int = 1024;
pub type blkcnt_t = i64;
pub type suseconds_t = c_long;

#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct timeval {
    pub tv_sec: time_t,
    pub tv_usec: suseconds_t,
}

#[repr(C)]
pub struct DIR {
    _private: [u8; 0],
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct dirent {
    pub d_ino: ino_t,
    pub d_name: [c_char; 1024],
    pub d_type: c_uchar,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct iovec {
    pub iov_base: *mut c_void,
    pub iov_len: size_t,
}

#[repr(C)]
pub struct flock {
    pub l_type: c_short,
    pub l_whence: c_short,
    pub l_start: off_t,
    pub l_len: off_t,
    pub l_pid: pid_t,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct passwd {
    pub pw_name: *mut c_char,
    pub pw_passwd: *mut c_char,
    pub pw_uid: uid_t,
    pub pw_gid: gid_t,
    pub pw_gecos: *mut c_char,
    pub pw_dir: *mut c_char,
    pub pw_shell: *mut c_char,
}

unsafe extern "C" {
    pub fn getpwuid(uid: uid_t) -> *mut passwd;
    pub fn getpwnam(name: *const c_char) -> *mut passwd;
    pub fn gettimeofday(time: *mut timeval, zone: *mut c_void) -> c_int;
    pub fn opendir(path: *const c_char) -> *mut DIR;
    pub fn fdopendir(fd: c_int) -> *mut DIR;
    pub fn dirfd(dir: *mut DIR) -> c_int;
    pub fn readdir(dir: *mut DIR) -> *mut dirent;
    pub fn rewinddir(dir: *mut DIR);
    pub fn closedir(dir: *mut DIR) -> c_int;
    pub fn openat(dir: c_int, path: *const c_char, flags: c_int, ...) -> c_int;
    pub fn creat(path: *const c_char, mode: mode_t) -> c_int;
    pub fn fcntl(fd: c_int, cmd: c_int, ...) -> c_int;
    pub fn dup(fd: c_int) -> c_int;
    pub fn dup2(fd: c_int, newfd: c_int) -> c_int;
    pub fn pipe2(ends: *mut c_int, flags: c_int) -> c_int;
    pub fn readv(fd: c_int, iov: *const iovec, count: c_int) -> ssize_t;
    pub fn writev(fd: c_int, iov: *const iovec, count: c_int) -> ssize_t;
    pub fn fsync(fd: c_int) -> c_int;
    pub fn fdatasync(fd: c_int) -> c_int;
    pub fn ftruncate(fd: c_int, length: off_t) -> c_int;
    pub fn access(path: *const c_char, mode: c_int) -> c_int;
    pub fn faccessat(dir: c_int, path: *const c_char, mode: c_int, flags: c_int) -> c_int;
    pub fn chdir(path: *const c_char) -> c_int;
    pub fn fchdir(fd: c_int) -> c_int;
    pub fn chroot(path: *const c_char) -> c_int;
    pub fn realpath(path: *const c_char, buf: *mut c_char) -> *mut c_char;
    pub fn mkdir(path: *const c_char, mode: mode_t) -> c_int;
    pub fn mkdirat(dir: c_int, path: *const c_char, mode: mode_t) -> c_int;
    pub fn rmdir(path: *const c_char) -> c_int;
    pub fn rename(old: *const c_char, new: *const c_char) -> c_int;
    pub fn renameat(from: c_int, old: *const c_char, to: c_int, new: *const c_char) -> c_int;
    pub fn unlinkat(dir: c_int, path: *const c_char, flags: c_int) -> c_int;
    pub fn link(old: *const c_char, new: *const c_char) -> c_int;
    pub fn linkat(
        from: c_int,
        old: *const c_char,
        to: c_int,
        new: *const c_char,
        flags: c_int,
    ) -> c_int;
    pub fn symlink(target: *const c_char, link: *const c_char) -> c_int;
    pub fn symlinkat(target: *const c_char, dir: c_int, link: *const c_char) -> c_int;
    pub fn readlink(path: *const c_char, buf: *mut c_char, cap: size_t) -> ssize_t;
    pub fn readlinkat(dir: c_int, path: *const c_char, buf: *mut c_char, cap: size_t) -> ssize_t;
    pub fn lstat(path: *const c_char, out: *mut stat) -> c_int;
    pub fn fstatat(dir: c_int, path: *const c_char, out: *mut stat, flags: c_int) -> c_int;
    pub fn umask(mode: mode_t) -> mode_t;
    pub fn chmod(path: *const c_char, mode: mode_t) -> c_int;
    pub fn fchmod(fd: c_int, mode: mode_t) -> c_int;
    pub fn fchmodat(dir: c_int, path: *const c_char, mode: mode_t, flags: c_int) -> c_int;
    pub fn chown(path: *const c_char, uid: uid_t, gid: gid_t) -> c_int;
    pub fn lchown(path: *const c_char, uid: uid_t, gid: gid_t) -> c_int;
    pub fn fchown(fd: c_int, uid: uid_t, gid: gid_t) -> c_int;
    pub fn fchownat(dir: c_int, path: *const c_char, uid: uid_t, gid: gid_t, flags: c_int)
    -> c_int;
    pub fn futimens(fd: c_int, times: *const timespec) -> c_int;
    pub fn utimensat(
        dir: c_int,
        path: *const c_char,
        times: *const timespec,
        flags: c_int,
    ) -> c_int;
}

// File type encodings shared with the Nixspan directory adapter.
pub const S_IFSOCK: mode_t = 0o140000;
pub const DT_FIFO: c_uchar = 1;
pub const DT_CHR: c_uchar = 2;
pub const DT_BLK: c_uchar = 6;
pub const DT_SOCK: c_uchar = 12;

/// Copy the SDK's borrowed directory entry into caller storage.
///
/// # Safety
/// The caller must hold exclusive access to the directory and supply
/// distinct, writable entry and result pointers for the duration of the call.
pub unsafe extern "C" fn readdir_r(
    dir: *mut DIR,
    entry: *mut dirent,
    result: *mut *mut dirent,
) -> c_int {
    unsafe {
        *result = core::ptr::null_mut();
        let slot = _errno();
        let saved = *slot;
        *slot = 0;
        let next = readdir(dir);
        let error = *slot;
        *slot = saved;
        if next.is_null() {
            return error;
        }
        core::ptr::copy_nonoverlapping(next, entry, 1);
        *result = entry;
        0
    }
}

/// Copy the single Native process identity, including its current HOME.
///
/// # Safety
/// The output pointers and the buffer of length cap must be writable,
/// non-overlapping and separate from the SDK's own identity storage.
pub unsafe extern "C" fn getpwuid_r(
    uid: uid_t,
    out: *mut passwd,
    buf: *mut c_char,
    cap: size_t,
    result: *mut *mut passwd,
) -> c_int {
    unsafe {
        *result = core::ptr::null_mut();
        let user = getpwuid(uid);
        if user.is_null() {
            return 0;
        }
        let mut copy = *user;
        let mut used = 0;
        for field in [
            &mut copy.pw_name,
            &mut copy.pw_passwd,
            &mut copy.pw_gecos,
            &mut copy.pw_dir,
            &mut copy.pw_shell,
        ] {
            let bytes = core::ffi::CStr::from_ptr(*field).to_bytes_with_nul();
            if bytes.len() > cap - used {
                return ERANGE;
            }
            *field = buf.add(used);
            core::ptr::copy_nonoverlapping(bytes.as_ptr().cast(), *field, bytes.len());
            used += bytes.len();
        }
        out.write(copy);
        *result = out;
        0
    }
}
