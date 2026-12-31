use super::*;
use core::ptr::null_mut;

fn set<T>(fd: i32, level: i32, opt: i32, value: T) -> bool {
    unsafe {
        setsockopt(
            fd,
            level,
            opt,
            (&raw const value).cast(),
            size_of::<T>() as u32,
        ) == 0
    }
}
fn get<T: Default>(fd: i32, level: i32, opt: i32) -> Option<T> {
    let mut result = T::default();
    let mut size = size_of::<T>() as u32;
    let rc = unsafe { getsockopt(fd, level, opt, (&raw mut result).cast(), &raw mut size) };
    (rc == 0 && size as usize == size_of::<T>()).then_some(result)
}
fn loopback(port: u16) -> sockaddr_in {
    unsafe {
        sockaddr_in {
            sin_family: AF_INET as _,
            sin_port: htons(port),
            sin_addr: in_addr {
                s_addr: htonl(INADDR_LOOPBACK),
            },
            ..Default::default()
        }
    }
}

pub fn run(port: u16) -> i32 {
    let mut path = [0u8; 4096];
    let n = unsafe {
        readlink(
            c"/proc/self/exe".as_ptr(),
            path.as_mut_ptr().cast(),
            path.len(),
        )
    };
    check!(n > 0 && path[..n as usize].ends_with(b"/bin/netprobe.exe"));
    check!(platform::fifo_child() == 44);
    check!(unsafe { unlink(c"session.fifo".as_ptr()) } == 0);
    check!(native::output(
        b"PASS worker current_exe and FIFO transfer\n"
    ));
    // The broker gives this probe a single-process job. Test the worker
    // itself and then prove its existing lease and output still work.
    unsafe {
        let me = getpid();
        let group = getpgrp();
        check!(group > 0 && getsid(0) > 0);
        if group == me {
            check!(setsid() == -1 && *_errno() == EPERM);
            check!(native::output(b"PASS worker session leader rejection\n"));
        } else {
            check!(setsid() == me && getsid(0) == me && getpgrp() == me);
            check!(tcgetpgrp(0) == -1 && *_errno() == ENOTTY);
            check!(native::output(b"PASS worker session separation\n"));
        }
    }
    unsafe {
        let fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        check!(fd >= 0);
        let mut addr = loopback(0);
        let mut len = size_of::<sockaddr_in>() as u32;
        check!(get::<i32>(fd, SOL_SOCKET, SO_TYPE) == Some(SOCK_DGRAM));
        check!(set(fd, SOL_SOCKET, SO_REUSEADDR, 1));
        check!(bind(fd, (&raw const addr).cast(), len) == 0);
        check!(getsockname(fd, (&raw mut addr).cast(), &raw mut len) == 0 && addr.sin_port != 0);
        for (level, opt, value) in [
            (SOL_SOCKET, SO_BROADCAST, 1),
            (IPPROTO_IP, IP_TTL, 42),
            (IPPROTO_IP, IP_MULTICAST_TTL, 3),
            (IPPROTO_IP, IP_MULTICAST_LOOP, 1),
        ] {
            check!(set(fd, level, opt, value));
            check!(get::<i32>(fd, level, opt) == Some(value));
        }
        let m = ip_mreq {
            imr_multiaddr: in_addr {
                s_addr: htonl(0xefff002a),
            },
            imr_interface: addr.sin_addr,
        };
        check!(set(fd, IPPROTO_IP, IP_ADD_MEMBERSHIP, m));
        // TTL zero and the loopback interface keep the packet on this host.
        check!(set(fd, IPPROTO_IP, IP_MULTICAST_IF, addr.sin_addr));
        check!(set(fd, IPPROTO_IP, IP_MULTICAST_TTL, 0));
        let group = sockaddr_in {
            sin_addr: m.imr_multiaddr,
            ..addr
        };
        let mut one = 0u8;
        check!(
            sendto(
                fd,
                b"M".as_ptr().cast(),
                1,
                0,
                (&raw const group).cast(),
                len
            ) == 1
        );
        let mut ready = pollfd {
            fd,
            events: POLLIN,
            revents: 0,
        };
        check!(poll(&raw mut ready, 1, 1000) == 1);
        check!(recv(fd, (&raw mut one).cast(), 1, 0) == 1 && one == b'M');
        check!(set(fd, IPPROTO_IP, IP_DROP_MEMBERSHIP, m));
        check!(!set(fd, IPPROTO_IP, IP_ADD_MEMBERSHIP, 1));
        check!(set(
            fd,
            SOL_SOCKET,
            SO_RCVTIMEO,
            timeval {
                tv_sec: 0,
                tv_usec: 30000
            }
        ));
        check!(get::<timeval>(fd, SOL_SOCKET, SO_RCVTIMEO).unwrap().tv_usec == 30000);
        let mut buf = [0u8; 8193];
        let ptr = buf.as_mut_ptr().cast();
        let dst = (&raw const addr).cast();
        let payload = [77u8; 8193];
        check!(sendto(fd, payload.as_ptr().cast(), 8193, 0, dst, len) == 8193);
        let mut event = pollfd {
            fd,
            events: POLLIN,
            revents: 0,
        };
        check!(poll(&raw mut event, 1, 1000) == 1 && event.revents & POLLIN != 0);
        let mut from = sockaddr_in::default();
        check!(
            recvfrom(fd, ptr, 2, MSG_PEEK, (&raw mut from).cast(), &raw mut len) == 2
                && from.sin_port == addr.sin_port
        );
        check!(recv(fd, ptr, 8193, 0) == 8193 && buf == payload);
        check!(sendto(fd, ptr, 0, 0, dst, len) == 0 && recv(fd, ptr, 1, 0) == 0);
        // Two buffers in one packet exceed the ordinary stream scratch buffer.
        let mut segments = [
            iovec {
                iov_base: ptr,
                iov_len: 8193,
            },
            iovec {
                iov_base: ptr,
                iov_len: 8193,
            },
        ];
        let message = msghdr {
            msg_name: dst.cast_mut().cast(),
            msg_namelen: len,
            msg_iov: segments.as_mut_ptr(),
            msg_iovlen: 2,
            ..Default::default()
        };
        check!(sendmsg(fd, &raw const message, 0) == 16386);
        let mut receive = msghdr {
            msg_name: (&raw mut from).cast(),
            msg_namelen: len,
            msg_iov: segments.as_mut_ptr(),
            msg_iovlen: 1,
            ..Default::default()
        };
        check!(recvmsg(fd, &raw mut receive, MSG_PEEK) == 8193 && receive.msg_flags == MSG_TRUNC);
        receive.msg_iovlen = 2;
        check!(recvmsg(fd, &raw mut receive, 0) == 16386 && receive.msg_flags == 0);
        let oversized = alloc::vec![0u8;65508];
        check!(
            sendto(fd, oversized.as_ptr().cast(), oversized.len(), 0, dst, len) == -1
                && *_errno() == EMSGSIZE
        );
        let alias = dup(fd);
        check!(alias >= 0 && ioctl(alias, FIOCLEX) == 0 && fcntl(alias, F_GETFD) == FD_CLOEXEC);
        check!(
            get::<timeval>(alias, SOL_SOCKET, SO_RCVTIMEO)
                .unwrap()
                .tv_usec
                == 30000
        );
        check!(ioctl(alias, FIONBIO, &1i32) == 0 && fcntl(alias, F_GETFL) & O_NONBLOCK != 0);
        check!(recv(alias, ptr, 1, 0) == -1 && *_errno() == EAGAIN);
        check!(ioctl(alias, FIONBIO, &0i32) == 0 && close(alias) == 0);
        check!(recv(fd, ptr, 1, 0) == -1 && *_errno() == EAGAIN);
        check!(connect(fd, dst, len) == 0 && send(fd, ptr, 3, 0) == 3 && recv(fd, ptr, 2, 0) == 2);
        check!(close(fd) == 0);
        check!(native::output(
            b"PASS UDP, poll, peek, truncation, multicast and timeout\n"
        ));

        let fd = socket(AF_INET6, SOCK_DGRAM, 0);
        check!(fd >= 0 && set(fd, IPPROTO_IPV6, IPV6_V6ONLY, 1));
        let mut v6 = sockaddr_in6 {
            sin6_family: AF_INET6 as _,
            ..Default::default()
        };
        v6.sin6_addr.s6_addr[15] = 1;
        len = size_of::<sockaddr_in6>() as u32;
        check!(bind(fd, (&raw const v6).cast(), len) == 0);
        check!(getsockname(fd, (&raw mut v6).cast(), &raw mut len) == 0);
        check!(set(fd, IPPROTO_IPV6, IPV6_MULTICAST_LOOP, 1));
        let mut m = ipv6_mreq {
            ipv6mr_interface: 1,
            ..Default::default()
        };
        check!(
            inet_pton(
                AF_INET6,
                c"ff02::114".as_ptr(),
                (&raw mut m.ipv6mr_multiaddr).cast()
            ) == 1
        );
        check!(set(fd, IPPROTO_IPV6, IPV6_ADD_MEMBERSHIP, m));
        check!(set(fd, IPPROTO_IPV6, IPV6_DROP_MEMBERSHIP, m));
        check!(set(
            fd,
            SOL_SOCKET,
            SO_RCVTIMEO,
            timeval {
                tv_sec: 1,
                tv_usec: 0
            }
        ));
        check!(sendto(fd, ptr, 1, 0, (&raw const v6).cast(), len) == 1 && recv(fd, ptr, 1, 0) == 1);
        check!(close(fd) == 0);
        check!(native::output(b"PASS IPv6 datagram and socket options\n"));

        let fd = socket(AF_INET, SOCK_STREAM, 0);
        let dest = loopback(port);
        check!(
            fd >= 0
                && connect(
                    fd,
                    (&raw const dest).cast(),
                    size_of::<sockaddr_in>() as u32
                ) == 0
        );
        check!(set(
            fd,
            SOL_SOCKET,
            SO_LINGER,
            linger {
                l_onoff: 1,
                l_linger: 2
            }
        ));
        check!(get::<linger>(fd, SOL_SOCKET, SO_LINGER).unwrap().l_linger == 2);
        check!(set(fd, IPPROTO_TCP, TCP_NODELAY, 1));
        check!(get::<i32>(fd, IPPROTO_TCP, TCP_NODELAY) == Some(1));
        check!(set(
            fd,
            SOL_SOCKET,
            SO_SNDTIMEO,
            timeval {
                tv_sec: 2,
                tv_usec: 0
            }
        ));
        check!(recv(fd, ptr, 1, MSG_PEEK) == 1 && buf[0] == b'h');
        check!(recvfrom(fd, ptr, 1, 0, null_mut(), null_mut()) == 1 && buf[0] == b'h');
        check!(close(fd) == 0);
        check!(native::output(
            b"PASS TCP peek, linger, send timeout and nodelay\n"
        ));
    }
    0
}
