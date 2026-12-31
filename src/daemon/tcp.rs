use crate::bridge::Pipe;
use std::io::{self, Read, Write};
use std::net::{IpAddr, Ipv4Addr, Ipv6Addr, Shutdown, SocketAddr, TcpStream};
use std::time::Duration;

// Frames are local to a single authenticated worker and one outbound stream.
// Reply is a byte count or the negative SDK errno. No remote listener.
pub(super) fn error(e: io::Error) -> i32 {
    match e.kind() {
        io::ErrorKind::WouldBlock => -11,
        io::ErrorKind::ConnectionRefused => -107,
        io::ErrorKind::ConnectionReset => -108,
        io::ErrorKind::TimedOut => -138,
        io::ErrorKind::BrokenPipe => -32,
        io::ErrorKind::InvalidInput => -22,
        io::ErrorKind::PermissionDenied => -13,
        io::ErrorKind::NotConnected => -126,
        io::ErrorKind::AddrInUse => -100,
        io::ErrorKind::AddrNotAvailable => -101,
        _ => -5,
    }
}

pub(super) fn address(data: &[u8]) -> io::Result<SocketAddr> {
    let ip = match data[0] {
        4 => IpAddr::V4(Ipv4Addr::from(<[u8; 4]>::try_from(&data[3..7]).unwrap())),
        6 => IpAddr::V6(Ipv6Addr::from(<[u8; 16]>::try_from(&data[3..19]).unwrap())),
        _ => return Err(io::ErrorKind::InvalidInput.into()),
    };
    Ok(SocketAddr::new(ip, u16::from_be_bytes([data[1], data[2]])))
}

pub(super) fn encode(addr: SocketAddr, data: &mut [u8]) -> i32 {
    data[..19].fill(0);
    data[1..3].copy_from_slice(&addr.port().to_be_bytes());
    match addr.ip() {
        IpAddr::V4(ip) => { data[0] = 4; data[3..7].copy_from_slice(&ip.octets()); }
        IpAddr::V6(ip) => { data[0] = 6; data[3..19].copy_from_slice(&ip.octets()); }
    }
    19
}

pub fn serve(mut pipe: Pipe) {
    if !pipe.prove_session() {
        return;
    }
    let mut stream = None;
    let mut local = crate::local::Socket::default();
    let mut pane = crate::pane::Channel::default();
    let mut data = [0; 4096];
    let mut req = [0; 32];
    while pipe.read(&mut req, u32::MAX) {
        let n = u16::from_le_bytes([req[2], req[3]]) as usize;
        if req[0] == 30 && stream.is_none() && !local.active() && !pane.active() {
            return crate::udp::serve(&mut pipe, req[1]);
        }
        let reply = if stream.is_none() && !local.active() && (pane.active() || matches!(req[0], 25 | 26)) {
            if n > data.len() { break; }
            let Some(result) = pane.request(&mut pipe, req[0], req[1], &mut data[..n]) else { break; };
            result
        } else if stream.is_none() && (local.active() || matches!(req[0], 11..=14 | 19 | 20)) {
            if n > data.len() { break; }
            let Some(result) = local.request(&mut pipe, req[0], req[1], &mut data[..n]) else { break; };
            result
        } else if req[0] == 1 && stream.is_none() {
            let Ok(addr) = address(&req[1..]) else { break; };
            match TcpStream::connect_timeout(&addr, Duration::from_secs(3)) {
                Ok(s) => {
                    if s.set_nonblocking(true).is_err() {
                        break;
                    }
                    stream = Some(s);
                    0
                }
                Err(e) => error(e),
            }
        } else if let Some(s) = stream.as_mut() {
            match req[0] {
                2 if req[1] == 1 && n <= data.len() => s.peek(&mut data[..n]).map(|v| v as i32).unwrap_or_else(error),
                2 if n <= data.len() => s.read(&mut data[..n]).map(|v| v as i32).unwrap_or_else(error),
                3 if n <= data.len() => {
                    if !pipe.read(&mut data[..n], 1000) {
                        break;
                    }
                    s.write(&data[..n]).map(|v| v as i32).unwrap_or_else(error)
                }
                4 => {
                    let how = match req[1] {
                        0 => Shutdown::Read,
                        1 => Shutdown::Write,
                        2 => Shutdown::Both,
                        _ => break,
                    };
                    s.shutdown(how).map(|_| 0).unwrap_or_else(error)
                }
                5 => crate::bridge::socket_poll(s, req[1]),
                6 => s.set_nodelay(req[1] != 0).map(|_| 0).unwrap_or_else(error),
                10 => crate::bridge::tcp_keepalive(s, req[1] != 0),
                7 | 8 if n == 19 => {
                    let endpoint = if req[0] == 7 { s.local_addr() } else { s.peer_addr() };
                    endpoint.map(|a| encode(a, &mut data)).unwrap_or_else(error)
                }
                34 | 35 => crate::bridge::socket_option(s, &req, &mut data),
                9 => match s.take_error() {
                    Ok(Some(e)) => -error(e),
                    Ok(None) => 0,
                    Err(e) => error(e),
                },
                _ => break,
            }
        } else {
            -126
        };
        if matches!(req[0], 3 | 11 | 13 | 14 | 17 | 19 | 20 | 25 | 26) { data.fill(0); }
        if !pipe.send(&mut reply.to_le_bytes()) {
            break;
        }
        if matches!(req[0], 2 | 7 | 8 | 18 | 24 | 35) && reply > 0 && !pipe.send(&mut data[..reply as usize]) {
            break;
        }
        if (local.active() || pane.active()) && matches!(req[0], 2 | 18) { data.fill(0); }
    }
}
