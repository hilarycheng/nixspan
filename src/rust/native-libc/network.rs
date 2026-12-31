use super::*;

pub const AF_UNSPEC: c_int = 0;
pub const AF_UNIX: c_int = 1;
pub const PF_UNIX: c_int = AF_UNIX;
pub const AF_INET: c_int = 2;
pub const AF_INET6: c_int = 23;
pub const PF_UNSPEC: c_int = AF_UNSPEC;
pub const MSG_NOSIGNAL: c_int = 0x4000;
pub const PF_INET: c_int = AF_INET;
pub const PF_INET6: c_int = AF_INET6;
pub const SO_ERROR: c_int = 0x1007;
pub const SO_TYPE: c_int = 0x1008;
pub const SO_REUSEADDR: c_int = 4;
pub const SOMAXCONN: c_int = 16;
pub const SOCK_STREAM: c_int = 1;
pub const SOCK_DGRAM: c_int = 2;
pub const SOL_SOCKET: c_int = 65535;
pub const SO_KEEPALIVE: c_int = 8;
pub const SHUT_RD: c_int = 0;
pub const SHUT_WR: c_int = 1;
pub const SHUT_RDWR: c_int = 2;
pub const IPPROTO_IP: c_int = 0;
pub const IP_TOS: c_int = 3;
pub const IPPROTO_TCP: c_int = 6;
pub const IPPROTO_UDP: c_int = 17;
pub const INET_ADDRSTRLEN: c_int = 16;
pub const INET6_ADDRSTRLEN: c_int = 46;
pub const TCP_NODELAY: c_int = 1;
pub const AI_PASSIVE: c_int = 1;
pub const AI_CANONNAME: c_int = 2;
pub const AI_NUMERICHOST: c_int = 4;
pub const AI_NUMERICSERV: c_int = 8;
pub const NI_NUMERICHOST: c_int = 1;
pub const NI_NUMERICSERV: c_int = 2;
pub const NI_NAMEREQD: c_int = 4;
pub const NI_MAXHOST: c_int = 1025;
pub const NI_MAXSERV: c_int = 32;
pub const EAI_AGAIN: c_int = 1;
pub const EAI_BADFLAGS: c_int = 2;
pub const EAI_FAMILY: c_int = 3;
pub const EAI_MEMORY: c_int = 4;
pub const EAI_NONAME: c_int = 5;
pub const EAI_SERVICE: c_int = 6;
pub const EAI_SOCKTYPE: c_int = 7;
pub const EAI_OVERFLOW: c_int = 8;
pub const EAI_FAIL: c_int = 9;
pub const EAI_SYSTEM: c_int = 10;
pub const INADDR_ANY: in_addr_t = 0;
pub const INADDR_LOOPBACK: in_addr_t = 0x7f000001;
pub const INADDR_NONE: in_addr_t = 0xffffffff;
pub const INADDR_BROADCAST: in_addr_t = 0xffffffff;

pub type sa_family_t = u16;
pub type socklen_t = c_uint;
pub type in_port_t = u16;
pub type in_addr_t = u32;

#[repr(C)]
#[derive(Clone, Copy)]
pub struct sockaddr {
    pub sa_family: sa_family_t,
    pub sa_data: [c_char; 14],
}
#[repr(C)]
#[derive(Clone, Copy)]
pub struct sockaddr_storage {
    pub ss_family: sa_family_t,
    pad: [u8; 118],
    align: u64,
}
#[repr(C)]
#[derive(Clone, Copy)]
pub struct sockaddr_un {
    pub sun_family: sa_family_t,
    pub sun_path: [c_char; 108],
}
#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct in_addr {
    pub s_addr: in_addr_t,
}
#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct in6_addr {
    pub s6_addr: [u8; 16],
}
#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct sockaddr_in {
    pub sin_family: sa_family_t,
    pub sin_port: in_port_t,
    pub sin_addr: in_addr,
    pub sin_zero: [u8; 8],
}
#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct sockaddr_in6 {
    pub sin6_family: sa_family_t,
    pub sin6_port: in_port_t,
    pub sin6_flowinfo: u32,
    pub sin6_addr: in6_addr,
    pub sin6_scope_id: u32,
}
#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct addrinfo {
    pub ai_flags: c_int,
    pub ai_family: c_int,
    pub ai_socktype: c_int,
    pub ai_protocol: c_int,
    pub ai_addrlen: socklen_t,
    pub ai_canonname: *mut c_char,
    pub ai_addr: *mut sockaddr,
    pub ai_next: *mut addrinfo,
}
#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct msghdr {
    pub msg_name: *mut c_void,
    pub msg_namelen: socklen_t,
    pub msg_iov: *mut iovec,
    pub msg_iovlen: size_t,
    pub msg_control: *mut c_void,
    pub msg_controllen: size_t,
    pub msg_flags: c_int,
}
#[repr(C)]
#[derive(Clone, Copy)]
pub struct cmsghdr {
    pub cmsg_len: size_t,
    pub cmsg_level: c_int,
    pub cmsg_type: c_int,
}

unsafe extern "C" {
    pub fn socket(family: c_int, kind: c_int, protocol: c_int) -> c_int;
    pub fn socketpair(family: c_int, kind: c_int, protocol: c_int, pair: *mut c_int) -> c_int;
    pub fn bind(fd: c_int, addr: *const sockaddr, len: socklen_t) -> c_int;
    pub fn connect(fd: c_int, addr: *const sockaddr, len: socklen_t) -> c_int;
    pub fn shutdown(fd: c_int, how: c_int) -> c_int;
    pub fn listen(fd: c_int, backlog: c_int) -> c_int;
    pub fn accept(fd: c_int, addr: *mut sockaddr, len: *mut socklen_t) -> c_int;
    pub fn getsockname(fd: c_int, addr: *mut sockaddr, len: *mut socklen_t) -> c_int;
    pub fn getpeername(fd: c_int, addr: *mut sockaddr, len: *mut socklen_t) -> c_int;
    pub fn getsockopt(
        fd: c_int,
        level: c_int,
        opt: c_int,
        value: *mut c_void,
        len: *mut socklen_t,
    ) -> c_int;
    pub fn setsockopt(
        fd: c_int,
        level: c_int,
        opt: c_int,
        value: *const c_void,
        len: socklen_t,
    ) -> c_int;
    pub fn send(fd: c_int, buf: *const c_void, len: size_t, flags: c_int) -> ssize_t;
    pub fn recv(fd: c_int, buf: *mut c_void, len: size_t, flags: c_int) -> ssize_t;
    pub fn sendmsg(fd: c_int, msg: *const msghdr, flags: c_int) -> ssize_t;
    pub fn recvmsg(fd: c_int, msg: *mut msghdr, flags: c_int) -> ssize_t;
    pub fn htons(port: u16) -> u16;
    pub fn ntohs(port: u16) -> u16;
    pub fn htonl(addr: u32) -> u32;
    pub fn ntohl(addr: u32) -> u32;
    pub fn inet_aton(text: *const c_char, out: *mut in_addr) -> c_int;
    pub fn inet_addr(text: *const c_char) -> in_addr_t;
    pub fn inet_ntoa(addr: in_addr) -> *mut c_char;
    pub fn inet_pton(family: c_int, text: *const c_char, out: *mut c_void) -> c_int;
    pub fn inet_ntop(
        family: c_int,
        addr: *const c_void,
        text: *mut c_char,
        cap: socklen_t,
    ) -> *const c_char;
    pub fn getaddrinfo(
        node: *const c_char,
        service: *const c_char,
        hints: *const addrinfo,
        result: *mut *mut addrinfo,
    ) -> c_int;
    pub fn freeaddrinfo(info: *mut addrinfo);
    pub fn gai_strerror(code: c_int) -> *const c_char;
    pub fn getnameinfo(
        addr: *const sockaddr,
        len: socklen_t,
        host: *mut c_char,
        hostlen: socklen_t,
        service: *mut c_char,
        servlen: socklen_t,
        flags: c_int,
    ) -> c_int;
}

pub const MSG_TRUNC: c_int = 32;
pub const MSG_PEEK: c_int = 2;
pub const SO_BROADCAST: c_int = 32;
pub const SO_LINGER: c_int = 128;
pub const SO_SNDBUF: c_int = 4097;
pub const SO_RCVBUF: c_int = 4098;
pub const SO_SNDTIMEO: c_int = 4101;
pub const SO_RCVTIMEO: c_int = 4102;
pub const IPPROTO_IPV6: c_int = 41;
pub const IP_TTL: c_int = 4;
pub const IP_MULTICAST_IF: c_int = 9;
pub const IP_MULTICAST_TTL: c_int = 10;
pub const IP_MULTICAST_LOOP: c_int = 11;
pub const IP_ADD_MEMBERSHIP: c_int = 12;
pub const IP_DROP_MEMBERSHIP: c_int = 13;
pub const IPV6_UNICAST_HOPS: c_int = 4;
pub const IPV6_MULTICAST_IF: c_int = 9;
pub const IPV6_MULTICAST_HOPS: c_int = 10;
pub const IPV6_MULTICAST_LOOP: c_int = 11;
pub const IPV6_ADD_MEMBERSHIP: c_int = 12;
pub const IPV6_DROP_MEMBERSHIP: c_int = 13;
pub const IPV6_V6ONLY: c_int = 27;

#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct ip_mreq {
    pub imr_multiaddr: in_addr,
    pub imr_interface: in_addr,
}
#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct ipv6_mreq {
    pub ipv6mr_multiaddr: in6_addr,
    pub ipv6mr_interface: c_uint,
}
#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct linger {
    pub l_onoff: c_int,
    pub l_linger: c_int,
}
unsafe extern "C" {
    pub fn sendto(
        fd: c_int,
        buf: *const c_void,
        len: size_t,
        flags: c_int,
        dest: *const sockaddr,
        dest_len: socklen_t,
    ) -> ssize_t;
    pub fn recvfrom(
        fd: c_int,
        buf: *mut c_void,
        len: size_t,
        flags: c_int,
        addr: *mut sockaddr,
        addrlen: *mut socklen_t,
    ) -> ssize_t;
}
