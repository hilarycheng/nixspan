// Local streams never leave an authenticated pool. A separate, random
// listener ticket is needed to accept a queued client on another worker pipe.
use crate::bridge::Pipe;
use std::collections::VecDeque;
use std::sync::{Arc, Mutex, Weak};

const LIMIT: usize = 65536;
static LISTENERS: Mutex<Vec<Weak<Listener>>> = Mutex::new(Vec::new());

struct Listener {
    name: Vec<u8>,
    ticket: [u8; 16],
    queue: Mutex<(usize, VecDeque<End>)>,
}

#[derive(Default)]
struct Buffers {
    data: [VecDeque<u8>; 2],
    closed: [bool; 2],
}

struct End(Arc<Mutex<Buffers>>, usize);
impl Drop for End {
    fn drop(&mut self) {
        let mut q = self.0.lock().unwrap();
        q.closed[self.1] = true;
        for byte in &mut q.data[self.1] { *byte = 0; }
        std::hint::black_box(&q.data[self.1]);
    }
}

impl End {
    fn transfer(&self, op: u8, events: u8, data: &mut [u8]) -> i32 {
        let mut q = self.0.lock().unwrap();
        let i = self.1;
        let j = 1 - i;
        let closed = q.closed[j];
        let space = LIMIT - q.data[j].len();
        let avail = q.data[i].len();
        match op {
            2 if avail == 0 && !closed => -11,
            2 => {
                let n = avail.min(data.len());
                for byte in &mut data[..n] {
                    *byte = q.data[i][0];
                    q.data[i][0] = 0;
                    q.data[i].pop_front();
                }
                n as i32
            }
            3 if closed => -32,
            3 if space == 0 => -11,
            3 => {
                let n = space.min(data.len());
                q.data[j].extend(&data[..n]);
                n as i32
            }
            5 => {
                let mut ready = if closed { 16 } else { 0 };
                if avail != 0 && events & 1 != 0 { ready |= 1; }
                if !closed && space != 0 && events & 4 != 0 { ready |= 4; }
                ready
            }
            16 => 0,
            _ => -129,
        }
    }
}

#[derive(Default)]
pub struct Socket {
    listener: Option<Arc<Listener>>,
    endpoint: Option<End>,
}

impl Socket {
    fn open(&mut self, op: u8, data: &[u8]) -> i32 {
        if self.listener.is_some() || self.endpoint.is_some() { return -113; }
        let mut registry = LISTENERS.lock().unwrap();
        registry.retain(|item| item.strong_count() != 0);
        if op == 14 {
            let Some(server) = registry.iter().filter_map(Weak::upgrade)
                .find(|s| s.ticket == data) else { return -107; };
            self.endpoint = server.queue.lock().unwrap().1.pop_front();
            return if self.endpoint.is_some() { 0 } else { -11 };
        }
        let (ticket, name) = if op == 11 && data.len() > 16 {
            data.split_at(16)
        } else if op == 13 {
            data.split_at(0)
        } else {
            return -22;
        };
        if name.first() != Some(&b'/') || name.len() > 107 || name.contains(&0)
            || name[1..].split(|b| *b == b'/').any(|s| s.is_empty() || s == b"." || s == b"..") {
            return -22;
        }
        let found = registry.iter().filter_map(Weak::upgrade).find(|s| s.name == name);
        if op == 11 {
            if found.is_some() || registry.iter().filter_map(Weak::upgrade).any(|s| s.ticket == ticket) {
                return -100;
            }
            if registry.len() >= 16 { return -24; }
            let server = Arc::new(Listener {
                name: name.to_vec(), ticket: ticket.try_into().unwrap(),
                queue: Mutex::new((0, VecDeque::new())),
            });
            registry.push(Arc::downgrade(&server));
            self.listener = Some(server);
        } else {
            let Some(server) = found else { return -107; };
            let mut pending = server.queue.lock().unwrap();
            if pending.1.len() >= pending.0 { return -107; }
            let buffers = Arc::new(Mutex::new(Buffers {
                data: std::array::from_fn(|_| VecDeque::with_capacity(LIMIT)),
                closed: [false; 2],
            }));
            pending.1.push_back(End(buffers.clone(), 1));
            self.endpoint = Some(End(buffers, 0));
        }
        0
    }

    pub fn active(&self) -> bool { self.listener.is_some() || self.endpoint.is_some() }

    pub fn request(&mut self, pipe: &mut Pipe, op: u8, arg: u8, data: &mut [u8]) -> Option<i32> {
        if matches!(op, 3 | 11 | 13 | 14) && !pipe.read(data, 1000) { return None; }
        Some(if matches!(op, 11 | 13 | 14) {
            self.open(op, data)
        } else if let Some(s) = &self.listener {
            let mut q = s.queue.lock().unwrap();
            match op {
                15 if q.0 > 0 => 0,
                12 => { q.0 = usize::from(arg.clamp(1, 16)); 0 }
                5 => i32::from(!q.1.is_empty() && arg & 1 != 0),
                _ => -129,
            }
        } else if let Some(end) = &self.endpoint {
            end.transfer(op, arg, data)
        } else { -126 })
    }
}

#[test]
fn private_accept_and_eof() {
    let mut server = Socket::default();
    let mut client = Socket::default();
    let mut accepted = Socket::default();
    assert_eq!(server.open(11, b"0123456789abcdef/tmp/agent"), 0);
    server.listener.as_ref().unwrap().queue.lock().unwrap().0 = 1;
    assert_eq!(client.open(13, b"/tmp/agent"), 0);
    assert_eq!(accepted.open(14, b"0123456789abcdeg"), -107);
    assert_eq!(accepted.open(14, b"0123456789abcdef"), 0);
    assert_eq!(client.endpoint.as_ref().unwrap().transfer(3, 0, &mut [7]), 1);
    drop(client);
    let end = accepted.endpoint.unwrap();
    let mut buf = [0u8];
    assert_eq!(end.transfer(2, 0, &mut buf), 1);
    assert_eq!(buf, [7]);
    assert_eq!(end.transfer(2, 0, &mut buf), 0);
}
