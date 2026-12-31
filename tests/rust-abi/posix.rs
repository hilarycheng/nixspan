use super::*;
use core::ffi::CStr;
use core::mem::MaybeUninit;
use core::ptr::null_mut;
use core::sync::atomic::{AtomicI32, Ordering::Relaxed};

unsafe extern "C" {
    fn check_posix_layout(fields: *const usize, count: usize) -> c_int;
}

static SIGNAL: AtomicI32 = AtomicI32::new(0);
static CALLS: AtomicI32 = AtomicI32::new(0);

extern "C" fn handler(sig: i32) {
    SIGNAL.store(sig, Relaxed);
}
extern "C" fn init() {
    CALLS.fetch_add(1, Relaxed);
}

pub fn test() -> i32 {
    let fields = [
        size_of::<dirent>(),
        offset_of!(dirent, d_name),
        offset_of!(dirent, d_type),
        size_of::<iovec>(),
        offset_of!(iovec, iov_len),
        size_of::<passwd>(),
        size_of::<sigset_t>(),
        size_of::<sigaction>(),
        offset_of!(sigaction, sa_mask),
        offset_of!(sigaction, sa_flags),
        SIGUSR1 as usize,
        SIG_BLOCK as usize,
        SA_RESTART as usize,
        size_of::<pthread_t>(),
        size_of::<pthread_key_t>(),
        size_of::<pthread_mutex_t>(),
        align_of::<pthread_mutex_t>(),
        size_of::<pthread_cond_t>(),
        size_of::<pthread_once_t>(),
        size_of::<pthread_mutexattr_t>(),
        size_of::<sockaddr>(),
        size_of::<sockaddr_un>(),
        size_of::<sockaddr_storage>(),
        align_of::<sockaddr_storage>(),
        size_of::<sockaddr_in>(),
        size_of::<sockaddr_in6>(),
        offset_of!(sockaddr_in6, sin6_scope_id),
        size_of::<addrinfo>(),
        offset_of!(addrinfo, ai_addr),
        offset_of!(addrinfo, ai_canonname),
        size_of::<msghdr>(),
        offset_of!(msghdr, msg_flags),
        size_of::<cmsghdr>(),
        AF_INET6 as usize,
        SOCK_STREAM as usize,
        SOL_SOCKET as usize,
        MSG_NOSIGNAL as usize,
        size_of::<pthread_attr_t>(),
        size_of::<pthread_condattr_t>(),
        size_of::<timeval>(),
        size_of::<linger>(),
        size_of::<ip_mreq>(),
        size_of::<ipv6_mreq>(),
        offset_of!(ipv6_mreq, ipv6mr_interface),
        MSG_PEEK as usize,
        IP_ADD_MEMBERSHIP as usize,
        IPV6_DROP_MEMBERSHIP as usize,
        SO_RCVTIMEO as usize,
        SO_SNDTIMEO as usize,
        SO_LINGER as usize,
        FIONBIO as usize,
        FIOCLEX as usize,
    ];
    check!(unsafe { check_posix_layout(fields.as_ptr(), fields.len()) } == 0);
    check!(native::output(b"PASS POSIX C layout and constants\n"));
    check!(filesystem() == 0);
    check!(signals() == 0);
    check!(sync() == 0);
    check!(threads() == 0);
    network()
}

fn filesystem() -> i32 {
    // The launcher owns a private working directory. closedir consumes the fd.
    unsafe {
        let path = c"entry".as_ptr();
        let dir = open(c".".as_ptr(), O_DIRECTORY | O_RDONLY);
        check!(dir >= 0);
        let file = openat(dir, path, O_CREAT | O_EXCL | O_RDWR, 0o600u32);
        check!(file >= 0);
        let mut pieces = *b"abcdef";
        let bytes = pieces.as_mut_ptr();
        let iov = [
            iovec {
                iov_base: bytes.cast(),
                iov_len: 2,
            },
            iovec {
                iov_base: bytes.add(2).cast(),
                iov_len: 4,
            },
        ];
        check!(writev(file, iov.as_ptr(), 2) == 6 && lseek(file, 0, SEEK_SET) == 0);
        bytes.write_bytes(0, 6);
        check!(readv(file, iov.as_ptr(), 2) == 6 && &pieces == b"abcdef");
        let alias = dup(file);
        check!(alias >= 0);
        check!(pwrite(alias, b"xy".as_ptr().cast(), 2, 1) == 2);
        check!(pread(file, bytes.cast(), 6, 0) == 6 && &pieces == b"axydef");
        check!(pread(file, bytes.cast(), 1, 7) == 0);
        check!(pwrite(file, bytes.cast(), 1, -1) == -1 && *_errno() == EINVAL);
        check!(lseek(alias, 0, SEEK_CUR) == 6 && close(alias) == 0);
        check!(native::output(
            b"PASS pread/pwrite, EOF and shared offset\n"
        ));
        check!(ftruncate(file, 3) == 0 && close(file) == 0);
        let mut info = stat::default();
        check!(fstatat(dir, path, &raw mut info, AT_SYMLINK_NOFOLLOW) == 0 && info.st_size == 3);
        let stream = fdopendir(dir);
        check!(!stream.is_null() && dirfd(stream) == dir);
        let mut storage = MaybeUninit::<dirent>::uninit();
        let entry = storage.as_mut_ptr();
        let mut next = null_mut();
        let mut found = false;
        loop {
            *_errno() = EINVAL;
            check!(readdir_r(stream, entry, &raw mut next) == 0 && *_errno() == EINVAL);
            if next.is_null() {
                break;
            }
            check!(next == entry);
            if CStr::from_ptr((*next).d_name.as_ptr()) == c"entry" {
                check!((*next).d_type == DT_REG);
                found = true;
            }
        }
        check!(found && unlinkat(dir, path, 0) == 0 && closedir(stream) == 0);
        let mut record = MaybeUninit::<passwd>::uninit();
        let user = record.as_mut_ptr();
        let mut result = null_mut();
        let mut buf = [0i8; 4096];
        check!(
            getpwuid_r(getuid(), user, buf.as_mut_ptr(), 1, &raw mut result) == ERANGE
                && result.is_null()
        );
        check!(getpwuid_r(getuid(), user, buf.as_mut_ptr(), buf.len(), &raw mut result) == 0);
        check!(
            result == user && (*result).pw_name == buf.as_mut_ptr() && (*result).pw_uid == getuid()
        );
    }
    check!(native::output(
        b"PASS directory, vectored I/O, truncate and identity\n"
    ));
    0
}

fn signals() -> i32 {
    // Keep the handler valid for the whole process and restore the old mask.
    unsafe {
        let mut old = sigaction::default();
        let action = sigaction {
            sa_handler: handler as *const () as usize,
            ..Default::default()
        };
        let (mut set, mut saved, mut pending) = (0, 0, 0);
        check!(sigaction(SIGUSR1, &raw const action, &raw mut old) == 0);
        check!(sigemptyset(&raw mut set) == 0 && sigaddset(&raw mut set, SIGUSR1) == 0);
        check!(sigprocmask(SIG_BLOCK, &raw const set, &raw mut saved) == 0);
        check!(raise(SIGUSR1) == 0 && SIGNAL.load(Relaxed) == 0);
        check!(sigpending(&raw mut pending) == 0 && sigismember(&raw const pending, SIGUSR1) == 1);
        check!(
            sigprocmask(SIG_UNBLOCK, &raw const set, null_mut()) == 0
                && SIGNAL.load(Relaxed) == SIGUSR1
        );
        check!(sigprocmask(SIG_SETMASK, &raw const saved, null_mut()) == 0);
        check!(sigaction(SIGUSR1, &raw const old, null_mut()) == 0);
        check!(sigaddset(&raw mut set, NSIG) == -1 && *_errno() == EINVAL);
    }
    check!(native::output(
        b"PASS signal mask, pending, delivery and restore\n"
    ));
    0
}

fn sync() -> i32 {
    // The TLS key is deleted before its stack-backed value goes out of scope.
    unsafe {
        let mut mutex = PTHREAD_MUTEX_INITIALIZER;
        let mut cond = PTHREAD_COND_INITIALIZER;
        let mut once = PTHREAD_ONCE_INIT;
        check!(pthread_equal(pthread_self(), pthread_self()) != 0);
        check!(pthread_mutex_lock(&raw mut mutex) == 0);
        check!(pthread_mutex_trylock(&raw mut mutex) == EBUSY);
        check!(
            pthread_mutex_unlock(&raw mut mutex) == 0 && pthread_mutex_destroy(&raw mut mutex) == 0
        );
        check!(
            pthread_cond_signal(&raw mut cond) == 0 && pthread_cond_broadcast(&raw mut cond) == 0
        );
        check!(pthread_cond_destroy(&raw mut cond) == 0);
        for _ in 0..2 {
            check!(pthread_once(&raw mut once, init) == 0);
        }
        check!(CALLS.load(Relaxed) == 1);
        let mut key = 0;
        let mut value = 42;
        let addr = (&raw mut value).cast::<c_void>();
        check!(pthread_key_create(&raw mut key, None) == 0);
        check!(pthread_setspecific(key, addr) == 0 && pthread_getspecific(key) == addr);
        check!(pthread_key_delete(key) == 0);
    }
    check!(native::output(b"PASS mutex, condition, once and TLS\n"));
    0
}

fn network() -> i32 {
    // Numeric addresses and a private stream pair need no external network.
    unsafe {
        let mut addr = in6_addr::default();
        check!(
            inet_pton(AF_INET6, c"::1".as_ptr(), (&raw mut addr).cast()) == 1
                && addr.s6_addr[15] == 1
        );
        let mut text = [0i8; 46];
        check!(!inet_ntop(AF_INET6, (&raw const addr).cast(), text.as_mut_ptr(), 46).is_null());
        check!(CStr::from_ptr(text.as_ptr()) == c"::1");
        let hints = addrinfo {
            ai_family: AF_INET,
            ai_flags: AI_NUMERICHOST | AI_NUMERICSERV,
            ai_socktype: SOCK_STREAM,
            ..Default::default()
        };
        let mut result = null_mut();
        check!(
            getaddrinfo(
                c"127.0.0.1".as_ptr(),
                c"80".as_ptr(),
                &raw const hints,
                &raw mut result
            ) == 0
                && !result.is_null()
        );
        check!(
            (*result).ai_addrlen as usize == size_of::<sockaddr_in>()
                && !(*result).ai_addr.is_null()
        );
        let ipv4 = &*(*result).ai_addr.cast::<sockaddr_in>();
        check!(ntohs(ipv4.sin_port) == 80 && ntohl(ipv4.sin_addr.s_addr) == INADDR_LOOPBACK);
        freeaddrinfo(result);
        let udp = addrinfo {
            ai_socktype: SOCK_DGRAM,
            ai_protocol: IPPROTO_UDP,
            ..hints
        };
        check!(
            getaddrinfo(
                c"127.0.0.1".as_ptr(),
                c"53".as_ptr(),
                &raw const udp,
                &raw mut result
            ) == 0
        );
        check!(
            !result.is_null()
                && (*result).ai_socktype == SOCK_DGRAM
                && (*result).ai_protocol == IPPROTO_UDP
        );
        freeaddrinfo(result);
        let mut pair = [-1; 2];
        check!(socketpair(AF_UNIX, SOCK_STREAM, 0, pair.as_mut_ptr()) == 0);
        let mut kind = 0i32;
        let mut len = size_of::<c_int>() as socklen_t;
        check!(
            getsockopt(
                pair[0],
                SOL_SOCKET,
                SO_TYPE,
                (&raw mut kind).cast(),
                &raw mut len
            ) == 0
                && kind == SOCK_STREAM
        );
        let mut buf = [0u8; 3];
        check!(send(pair[0], b"abc".as_ptr().cast(), 3, MSG_NOSIGNAL) == 3);
        check!(recv(pair[1], buf.as_mut_ptr().cast(), 3, 0) == 3 && &buf == b"abc");
        let mut peer = sockaddr {
            sa_family: 0,
            sa_data: [0; 14],
        };
        let mut capacity = size_of::<sockaddr>() as socklen_t;
        check!(
            sendto(
                pair[1],
                b"x".as_ptr().cast(),
                1,
                0,
                &raw const peer,
                capacity
            ) == -1
                && *_errno() == ENOTSUP
        );
        check!(sendto(pair[1], b"y".as_ptr().cast(), 1, 0, core::ptr::null(), 0) == 1);
        check!(
            recvfrom(
                pair[0],
                buf.as_mut_ptr().cast(),
                1,
                0,
                &raw mut peer,
                &raw mut capacity
            ) == 1
        );
        check!(
            buf[0] == b'y'
                && peer.sa_family as c_int == AF_UNIX
                && capacity as usize == size_of::<sa_family_t>()
        );
        check!(close(pair[0]) == 0 && close(pair[1]) == 0);
        check!(socket(AF_INET, SOCK_DGRAM, 0) == -1 && *_errno() == EAGAIN);
    }
    check!(native::output(
        b"PASS IPv4/IPv6, address lookup and local socketpair\n"
    ));
    0
}

static RUNNING: AtomicI32 = AtomicI32::new(0);
static FINISHED: AtomicI32 = AtomicI32::new(0);
static RESET: AtomicI32 = AtomicI32::new(0);
extern "C" fn deferred(value: *mut c_void) {
    let key = value as usize as pthread_key_t - 1;
    unsafe {
        if !pthread_getspecific(key).is_null() {
            return;
        }
        if RESET.fetch_add(1, Relaxed) == 0 {
            pthread_setspecific(key, value);
        }
    }
}
extern "C" fn register_deferred(value: *mut c_void) -> *mut c_void {
    let key = value as usize as pthread_key_t - 1;
    unsafe {
        pthread_setspecific(key, value);
    }
    null_mut()
}
static CLEANED: AtomicI32 = AtomicI32::new(0);
extern "C" fn cleaned(_: *mut c_void) {
    CLEANED.fetch_add(1, Relaxed);
}
extern "C" fn worker(arg: *mut c_void) -> *mut c_void {
    unsafe {
        *_errno() = EBADF;
        let key = arg as usize as pthread_key_t;
        let id = pthread_self();
        if pthread_setspecific(key, id) != 0 || pthread_getspecific(key) != id {
            return null_mut();
        }
        RUNNING.fetch_add(1, Relaxed);
        // Require eight live threads, even when the scheduler runs one at a time.
        for _ in 0..5000 {
            if RUNNING.load(Relaxed) == 8 {
                break;
            }
            nanosleep(
                &timespec {
                    tv_sec: 0,
                    tv_nsec: 1000000,
                },
                null_mut(),
            );
        }
        if RUNNING.load(Relaxed) != 8 {
            return null_mut();
        }
        let mut v = alloc::vec::Vec::new();
        for i in 0..1024 {
            v.push(i);
        }
        sched_yield();
        if *_errno() != EBADF || v[1023] != 1023 {
            return null_mut();
        }
        FINISHED.fetch_add(1, Relaxed);
        id
    }
}
fn threads() -> i32 {
    unsafe {
        let mut attr = pthread_attr_t::default();
        check!(pthread_attr_init(&raw mut attr) == 0);
        check!(pthread_attr_setstacksize(&raw mut attr, 1) == EINVAL);
        check!(pthread_attr_setstacksize(&raw mut attr, 2 * 1024 * 1024) == 0);
        let mut key = 0;
        check!(pthread_key_create(&raw mut key, Some(deferred)) == 0);
        let mut id = null_mut();
        check!(
            pthread_create(
                &raw mut id,
                &raw const attr,
                register_deferred,
                (key as usize + 1) as *mut c_void
            ) == 0
        );
        check!(pthread_join(id, null_mut()) == 0 && RESET.load(Relaxed) == 2);
        check!(pthread_key_delete(key) == 0);
        check!(pthread_key_create(&raw mut key, Some(cleaned)) == 0);
        let mut ids = [null_mut(); 8];
        *_errno() = EINVAL;
        for id in &mut ids {
            check!(pthread_create(id, &raw const attr, worker, key as usize as *mut c_void) == 0);
        }
        check!(pthread_attr_destroy(&raw mut attr) == 0);
        check!(pthread_detach(ids[0]) == 0);
        for id in &ids[1..] {
            let mut result = null_mut();
            check!(pthread_join(*id, &raw mut result) == 0 && result == *id);
        }
        check!(*_errno() == EINVAL && pthread_getspecific(key).is_null());
        for _ in 0..1000 {
            if CLEANED.load(Relaxed) == 8 {
                break;
            }
            nanosleep(
                &timespec {
                    tv_sec: 0,
                    tv_nsec: 1000000,
                },
                null_mut(),
            );
        }
        check!(FINISHED.load(Relaxed) == 8 && CLEANED.load(Relaxed) == 8);
        check!(pthread_key_delete(key) == 0);
        for clock in [CLOCK_MONOTONIC, CLOCK_REALTIME] {
            let mut a = 0;
            let mut cond = PTHREAD_COND_INITIALIZER;
            let mut m = PTHREAD_MUTEX_INITIALIZER;
            check!(pthread_condattr_init(&raw mut a) == 0);
            check!(pthread_condattr_setclock(&raw mut a, clock) == 0);
            check!(pthread_cond_init(&raw mut cond, &raw const a) == 0);
            check!(pthread_condattr_destroy(&raw mut a) == 0);
            let mut now = timespec::default();
            check!(clock_gettime(clock, &raw mut now) == 0);
            check!(pthread_mutex_lock(&raw mut m) == 0);
            check!(pthread_cond_timedwait(&raw mut cond, &raw mut m, &raw const now) == ETIMEDOUT);
            check!(pthread_mutex_unlock(&raw mut m) == 0);
            check!(pthread_cond_destroy(&raw mut cond) == 0);
        }
    }
    check!(native::output(
        b"PASS Native threads, join, detach, errno, TLS cleanup and timed waits\n"
    ));
    0
}
