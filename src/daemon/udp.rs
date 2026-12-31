use crate::bridge::{self, Pipe};
use crate::tcp::{address, encode, error};

const MAX_PACKET: usize = 65507;

pub fn serve(pipe: &mut Pipe, family: u8) {
    let socket = match bridge::udp_socket(family) {
        Ok(s) => s,
        Err(e) => {
            pipe.send(&mut error(e).to_le_bytes());
            return;
        }
    };
    if !pipe.send(&mut [0; 4]) {
        return;
    }
    let mut data = vec![0; 65535];
    let mut req = [0; 32];
    while pipe.read(&mut req, u32::MAX) {
        let n = u16::from_le_bytes([req[2], req[3]]) as usize;
        let reply = match req[0] {
            1 => address(&req[1..])
                .and_then(|a| socket.connect(a))
                .map(|_| 0)
                .unwrap_or_else(error),
            5 => bridge::socket_poll(&socket, req[1]),
            7 | 8 if n == 19 => {
                let addr = if req[0] == 7 {
                    socket.local_addr()
                } else {
                    socket.peer_addr()
                };
                addr.map(|a| encode(a, &mut data)).unwrap_or_else(error)
            }
            9 => match socket.take_error() {
                Ok(Some(e)) => -error(e),
                Ok(None) => 0,
                Err(e) => error(e),
            },
            31 if n == 19 => address(&req[4..])
                .and_then(|a| bridge::udp_bind(&socket, a))
                .map(|_| 0)
                .unwrap_or_else(error),
            32 if n <= MAX_PACKET => {
                let bytes = &mut data[..n];
                if !bytes.chunks_mut(4096).all(|part| pipe.read(part, 1000)) {
                    break;
                }
                let sent = if req[4] == 0 {
                    socket.send(bytes)
                } else {
                    address(&req[4..]).and_then(|addr| socket.send_to(bytes, addr))
                };
                sent.map(|k| k as i32).unwrap_or_else(error)
            }
            33 if n <= MAX_PACKET => {
                // Receive the complete datagram before truncating. Winsock
                // otherwise reports WSAEMSGSIZE and loses the sender.
                let read = if req[1] == 0 {
                    socket.recv_from(&mut data)
                } else {
                    socket.peek_from(&mut data)
                };
                match read {
                    Ok((size, addr)) => {
                        let count = size.min(n);
                        let mut peer = [0; 19];
                        encode(addr, &mut peer);
                        if !pipe.send(&mut (count as i32).to_le_bytes())
                            || !pipe.send(&mut peer)
                            || !data[..count].chunks_mut(4096).all(|part| pipe.send(part))
                        {
                            break;
                        }
                        continue;
                    }
                    Err(e) => error(e),
                }
            }
            34 | 35 => bridge::socket_option(&socket, &req, &mut data),
            _ => -129,
        };
        if !pipe.send(&mut reply.to_le_bytes()) {
            break;
        }
        if matches!(req[0], 7 | 8 | 35) && reply > 0 && !pipe.send(&mut data[..reply as usize]) {
            break;
        }
    }
}
