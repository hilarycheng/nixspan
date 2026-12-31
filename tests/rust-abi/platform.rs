use super::*;
use core::ptr::null_mut;

pub fn test() -> i32 {
    check!(allocation() == 0);
    check!(metadata() == 0);
    check!(session() == 0);
    fifo()
}

fn allocation() -> i32 {
    unsafe {
        unsafe extern "C" {
            fn rt_heap_live() -> usize;
        }
        let live = rt_heap_live();
        let mut slots = [null_mut(); 128];
        for _ in 0..8 {
            for (index, p) in slots.iter_mut().enumerate() {
                check!(posix_memalign(p, 4096, index + 1) == 0 && p.addr() % 4096 == 0);
            }
            for p in slots.iter_mut().step_by(2) {
                free(*p);
            }
            for p in slots.iter_mut().skip(1).step_by(2) {
                free(*p);
            }
            check!(rt_heap_live() == live);
        }
        let mut sentinel = 42u8;
        let original = (&raw mut sentinel).cast();
        let mut ptr = original;
        *_errno() = EBADF;
        for bad in [0, 1, 4, 24] {
            check!(
                posix_memalign(&raw mut ptr, bad, 1) == EINVAL
                    && ptr == original
                    && *_errno() == EBADF
            );
        }
        check!(
            posix_memalign(&raw mut ptr, 4096, usize::MAX) == ENOMEM
                && ptr == original
                && *_errno() == EBADF
        );
        for alignment in [8, 16, 32, 64, 4096, 65536] {
            for size in [0, 1, 71, 65537] {
                let mut p = null_mut();
                check!(posix_memalign(&raw mut p, alignment, size) == 0 && !p.is_null());
                check!(p.addr() % alignment == 0 && *_errno() == EBADF);
                if size != 0 {
                    p.cast::<u8>().write_bytes(0x61, size);
                    p = realloc(p, size + 11);
                    check!(!p.is_null() && *p.cast::<u8>().add(size - 1) == 0x61);
                }
                free(p);
            }
        }
        #[repr(align(4096))]
        struct Page(u8);
        let page = alloc::boxed::Box::new(Page(7));
        check!(page.0 == 7 && (&raw const *page).addr() % 4096 == 0);
    }
    check!(native::output(
        b"PASS posix_memalign, realloc, free and Rust over-aligned Box\n"
    ));
    0
}

fn metadata() -> i32 {
    unsafe {
        let path = c"meta.tmp".as_ptr();
        let file = open(path, O_CREAT | O_EXCL | O_RDWR, 0o600u32);
        check!(file >= 0 && write(file, b"data".as_ptr().cast(), 4) == 4);
        let times = [
            timespec {
                tv_sec: 1_712_345_670,
                tv_nsec: 123456700,
            },
            timespec {
                tv_sec: 1_712_345_678,
                tv_nsec: 765432100,
            },
        ];
        check!(futimens(file, times.as_ptr()) == 0);
        let mut info = stat::default();
        check!(fstat(file, &raw mut info) == 0);
        check!(info.st_atime == times[0].tv_sec && info.st_atime_nsec == times[0].tv_nsec);
        check!(info.st_mtime == times[1].tv_sec && info.st_mtime_nsec == times[1].tv_nsec);
        check!(
            info.st_birthtime == info.st_birthtim.tv_sec
                && info.st_ctime_nsec == info.st_ctim.tv_nsec
        );
        check!(info.st_mode & S_IFMT == S_IFREG && info.st_size == 4 && info.st_nlink == 1);
        check!(info.st_uid == getuid() && info.st_gid == getgid() && info.st_blksize > 0);
        let mut by_path = stat::default();
        check!(
            stat(path, &raw mut by_path) == 0
                && by_path.st_ino == info.st_ino
                && by_path.st_dev == info.st_dev
        );
        let link = c"metadata-link".as_ptr();
        check!(symlink(path, link) == 0);
        check!(lstat(link, &raw mut by_path) == 0 && by_path.st_mode & S_IFMT == S_IFLNK);
        check!(stat(link, &raw mut by_path) == 0 && by_path.st_ino == info.st_ino);
        check!(unlink(link) == 0 && close(file) == 0 && unlink(path) == 0);
        check!(sysconf(_SC_HOST_NAME_MAX) == 255 && sysconf(_SC_GETPW_R_SIZE_MAX) >= 1024);
    }
    check!(native::output(
        b"PASS stat timestamps, identity, permissions and sysconf\n"
    ));
    0
}

fn session() -> i32 {
    unsafe {
        let parent = getsid(0);
        check!(parent > 0 && getsid(getpid()) == parent);
        let mut pipefd = [-1; 2];
        check!(pipe(pipefd.as_mut_ptr()) == 0);
        let child = fork();
        check!(child >= 0);
        if child == 0 {
            let me = getpid();
            let ok = getsid(0) == parent
                && setsid() == me
                && getsid(0) == me
                && getpgrp() == me
                && open(c"/dev/tty".as_ptr(), O_RDONLY) == -1
                && *_errno() == ENXIO
                && setsid() == -1
                && *_errno() == EPERM
                && write(pipefd[1], b"x".as_ptr().cast(), 1) == 1;
            _exit(if ok { 0 } else { 41 });
        }
        let mut status = 0;
        check!(close(pipefd[1]) == 0 && waitpid(child, &raw mut status, 0) == child && status == 0);
        let mut data = 0u8;
        check!(read(pipefd[0], (&raw mut data).cast(), 1) == 1 && data == b'x');
        check!(close(pipefd[0]) == 0 && getsid(0) == parent);
    }
    check!(native::output(
        b"PASS setsid, leader rejection, parent and pipe isolation\n"
    ));
    0
}

fn fifo() -> i32 {
    unsafe {
        let path = c"test.fifo".as_ptr();
        let mask = umask(0o027);
        check!(mkfifo(path, 0o666) == 0);
        umask(mask);
        check!(mkfifo(path, 0o600) == -1 && *_errno() == EEXIST);
        let mut meta = stat::default();
        check!(
            lstat(path, &raw mut meta) == 0 && meta.st_mode == S_IFIFO | 0o640 && meta.st_size == 0
        );
        check!(stat(path, &raw mut meta) == 0 && meta.st_mode & S_IFMT == S_IFIFO);
        check!(open(path, O_WRONLY | O_NONBLOCK) == -1 && *_errno() == ENXIO);
        let reader = open(path, O_RDONLY | O_NONBLOCK);
        check!(reader >= 0);
        let mut data = [0u8; 7];
        let buf = data.as_mut_ptr().cast();
        check!(read(reader, buf, 7) == 0);
        let mut current = stat::default();
        check!(
            fstat(reader, &raw mut current) == 0
                && current.st_ino == meta.st_ino
                && current.st_mode == meta.st_mode
        );
        let writer = open(path, O_WRONLY | O_NONBLOCK | O_NOFOLLOW);
        check!(writer >= 0 && read(reader, buf, 1) == -1 && *_errno() == EAGAIN);
        check!(lseek(reader, 0, SEEK_CUR) == -1 && *_errno() == ESPIPE);
        let alias = dup(writer);
        check!(alias >= 0 && close(writer) == 0);
        check!(unlink(path) == 0 && stat(path, &raw mut meta) == -1 && *_errno() == ENOENT);
        check!(fstat(reader, &raw mut current) == 0 && current.st_nlink == 0);
        check!(write(alias, b"Nixspan".as_ptr().cast(), 7) == 7 && close(alias) == 0);
        check!(read(reader, buf, 7) == 7 && &data == b"Nixspan" && read(reader, buf, 1) == 0);
        check!(close(reader) == 0);

        check!(mkfifo(path, 0o600) == 0);
        let reader = open(path, O_RDONLY | O_NONBLOCK);
        check!(reader >= 0);
        let child = fork();
        check!(child >= 0);
        if child == 0 {
            let out = open(path, O_WRONLY | O_NONBLOCK);
            let ok = close(reader) == 0 && out >= 0 && write(out, b"child".as_ptr().cast(), 5) == 5;
            _exit(if ok { 0 } else { 42 });
        }
        let mut status = 0;
        check!(waitpid(child, &raw mut status, 0) == child && status == 0);
        let mut event = pollfd {
            fd: reader,
            events: POLLIN,
            revents: 0,
        };
        check!(poll(&raw mut event, 1, 200) == 1 && event.revents & POLLIN != 0);
        check!(read(reader, buf, 7) == 5 && &data[..5] == b"child");
        check!(read(reader, buf, 1) == 0 && close(reader) == 0);
        // Fresh opens in separate processes must rendezvous in either order.
        let child = fork();
        check!(child >= 0);
        if child == 0 {
            let out = open(path, O_WRONLY);
            let ok = out >= 0 && write(out, b"paired".as_ptr().cast(), 6) == 6 && close(out) == 0;
            _exit(if ok { 0 } else { 43 });
        }
        let reader = open(path, O_RDONLY);
        check!(reader >= 0 && read(reader, buf, 7) == 6 && &data[..6] == b"paired");
        check!(waitpid(child, &raw mut status, 0) == child && status == 0 && close(reader) == 0);
        let both = open(path, O_RDWR | O_NONBLOCK);
        check!(both >= 0 && write(both, buf, 7) == 7 && read(both, buf, 7) == 7);
        check!(close(both) == 0);
        // Only the process replacing its image owns the queued data.
        let child = fork();
        check!(child >= 0);
        if child == 0 {
            let fd = open(path, O_RDWR | O_NONBLOCK | O_CLOEXEC);
            if fd < 0 || dup2(fd, 15) != 15 || write(fd, b"exec".as_ptr().cast(), 4) != 4 {
                _exit(45);
            }
            let args = [
                c"./probe.exe".as_ptr(),
                c"fifo-child".as_ptr(),
                core::ptr::null(),
            ];
            execvp(args[0], args.as_ptr());
            _exit(46);
        }
        check!(waitpid(child, &raw mut status, 0) == child);
        check!(WIFEXITED(status) && WEXITSTATUS(status) == 44 && unlink(path) == 0);
    }
    check!(native::output(
        b"PASS named FIFO, nonblocking, fork, exec, dup, poll, unlink and EOF\n"
    ));
    0
}

pub fn fifo_child() -> i32 {
    unsafe {
        let mut data = [0u8; 4];
        let buf = data.as_mut_ptr().cast();
        check!(read(15, buf, 4) == 4 && &data == b"exec");
        check!(read(15, buf, 1) == -1 && *_errno() == EAGAIN);
        check!(write(15, buf, 4) == 4 && read(15, buf, 4) == 4 && close(15) == 0);
    }
    44
}
