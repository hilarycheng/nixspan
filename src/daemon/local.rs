// Local streams never leave an authenticated pool. A separate, random
// listener ticket is needed to accept a queued client on another worker pipe.
use crate::bridge::Pipe;
use std::collections::VecDeque;
use std::sync::{Arc, Mutex, Weak};

const LIMIT: usize = 65536;
static LISTENERS: Mutex<Vec<Weak<Listener>>> = Mutex::new(Vec::new());
const TAG: usize = 32;
static STREAMS: Mutex<Vec<Weak<Offer>>> = Mutex::new(Vec::new());

/* A stream offer grants one anonymous byte channel. It never refers to
   another process's memory, handle table, filesystem or network socket. */
struct Offer {
    ticket: [u8; 16],
    terminal: bool,
    peer: Mutex<Option<End>>,
}

struct Listener {
    name: Vec<u8>,
    ticket: [u8; 16],
    queue: Mutex<(usize, VecDeque<End>)>,
}

#[derive(Default)]
struct Buffers {
    data: [VecDeque<u8>; 2],
    // A tag belongs to one particular byte in the stream. Keep it separate
    // from payload so no byte sequence can be mistaken for a control record.
    tags: [VecDeque<(usize, [u8; TAG])>; 2],
    closed: [bool; 2],
    terminal: bool,
    raw: bool,
    size: [u8; 8],
}

struct End(Arc<Mutex<Buffers>>, usize);
impl Drop for End {
    fn drop(&mut self) {
        let mut q = self.0.lock().unwrap();
        q.closed[self.1] = true;
        for byte in &mut q.data[self.1] { *byte = 0; }
        for (_, tag) in &mut q.tags[self.1] { tag.fill(0); }
        std::hint::black_box(&q.data[self.1]);
        std::hint::black_box(&q.tags[self.1]);
    }
}

impl End {
    fn pair() -> (Self, Self) {
        let buffers = Arc::new(Mutex::new(Buffers {
            data: std::array::from_fn(|_| VecDeque::with_capacity(LIMIT)),
            ..Default::default()
        }));
        (End(buffers.clone(), 0), End(buffers, 1))
    }

    fn transfer(&self, op: u8, events: u8, data: &mut [u8]) -> i32 {
        let mut q = self.0.lock().unwrap();
        let i = self.1;
        let j = 1 - i;
        let closed = q.closed[j];
        let space = LIMIT - q.data[j].len();
        let avail = q.data[i].len();
        match op {
            17 | 18 if data.len() <= TAG => -22,
            2 | 18 if avail == 0 && !closed => -11,
            2 | 18 if avail == 0 => 0,
            2 | 18 => {
                let prefix = if op == 18 { TAG } else { 0 };
                let mut n = avail.min(data.len() - prefix);
                if n == 0 { return 0; }
                data[..prefix].fill(0);
                if let Some((0, tag)) = q.tags[i].front_mut() {
                    if prefix != 0 { data[..prefix].copy_from_slice(tag); }
                    tag.fill(0);
                    q.tags[i].pop_front();
                }
                if let Some((next, _)) = q.tags[i].front() { n = n.min(*next); }
                for (at, _) in &mut q.tags[i] { *at -= n; }
                for byte in &mut data[prefix..prefix+n] {
                    *byte = q.data[i][0];
                    q.data[i][0] = 0;
                    q.data[i].pop_front();
                }
                (n + prefix) as i32
            }
            3 | 17 if closed => -32,
            3 | 17 if space == 0 => -11,
            17 if q.tags[j].len() >= 8 => -11,
            3 | 17 => {
                let prefix = if op == 17 { TAG } else { 0 };
                if prefix != 0 {
                    let offset = q.data[j].len();
                    q.tags[j].push_back((offset, data[..TAG].try_into().unwrap()));
                }
                let n = space.min(data.len() - prefix);
                q.data[j].extend(&data[prefix..prefix+n]);
                n as i32
            }
            5 | 22 => {
                if op == 22 && (!q.terminal || i != 0) { return -22; }
                let mut ready = if closed { 16 } else { 0 };
                if avail != 0 && events & 1 != 0 { ready |= 1; }
                if !closed && space != 0 && events & 4 != 0 { ready |= 4; }
                if op == 22 && q.raw { ready |= 32; }
                ready
            }
            16 => 0,
            21 if q.terminal && i == 1 && events <= 1 => {
                q.raw = events != 0;
                0
            }
            23 if q.terminal && i == 0 && data.len() == 8 => {
                q.size.copy_from_slice(data);
                0
            }
            24 if q.terminal && i == 1 && data.len() == 8 => {
                data.copy_from_slice(&q.size);
                8
            }
            _ => -129,
        }
    }
}

#[derive(Default)]
pub struct Socket {
    listener: Option<Arc<Listener>>,
    endpoint: Option<End>,
    offer: Option<Arc<Offer>>,
}

impl Socket {
    fn stream(&mut self, op: u8, arg: u8, ticket: &[u8], server: bool) -> i32 {
        if self.active() || arg > 1 || ticket.len() != 16 || ticket == [0; 16] { return -22; }
        let mut streams = STREAMS.lock().unwrap();
        streams.retain(|s| s.strong_count() != 0);
        let found = streams.iter().filter_map(Weak::upgrade).find(|s| s.ticket == ticket);
        if op == 20 {
            let Some(offer) = found else { return -107 };
            if offer.terminal != (arg == 1) || (offer.terminal && !server) { return -13; }
            self.endpoint = offer.peer.lock().unwrap().take();
            return if self.endpoint.is_some() { 0 } else { -107 };
        }
        if found.is_some() { return -100; }
        if streams.len() >= 32 { return -24; }
        let (local, peer) = End::pair();
        local.0.lock().unwrap().terminal = arg == 1;
        let offer = Arc::new(Offer {
            ticket: ticket.try_into().unwrap(),
            terminal: arg == 1,
            peer: Mutex::new(Some(peer)),
        });
        streams.push(Arc::downgrade(&offer));
        self.offer = Some(offer);
        self.endpoint = Some(local);
        0
    }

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
            let (client, peer) = End::pair();
            pending.1.push_back(peer);
            self.endpoint = Some(client);
        }
        0
    }

    pub fn active(&self) -> bool { self.listener.is_some() || self.endpoint.is_some() }

    pub fn request(&mut self, pipe: &mut Pipe, op: u8, arg: u8, data: &mut [u8]) -> Option<i32> {
        if matches!(op, 3 | 11 | 13 | 14 | 17 | 19 | 20 | 23) && !pipe.read(data, 1000) { return None; }
        Some(if matches!(op, 19 | 20) {
            self.stream(op, arg, data, op == 20 && arg == 1 && pipe.is_server())
        } else if matches!(op, 11 | 13 | 14) {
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

#[test]
fn terminal_stream_is_private_and_single_use() {
    let mut owner = Socket::default();
    let mut server = Socket::default();
    let ticket = [5; 16];
    assert_eq!(owner.stream(19, 1, &ticket, false), 0);
    assert_eq!(server.stream(20, 0, &ticket, false), -13);
    assert_eq!(server.stream(20, 1, &ticket, false), -13);
    assert_eq!(server.stream(20, 1, &[6; 16], true), -107);
    assert_eq!(server.stream(20, 1, &ticket, true), 0);
    assert_eq!(Socket::default().stream(20, 1, &ticket, true), -107);
    let client = owner.endpoint.as_ref().unwrap();
    let peer = server.endpoint.as_ref().unwrap();
    assert_eq!(client.transfer(21, 1, &mut []), -129);
    assert_eq!(peer.transfer(21, 1, &mut []), 0);
    assert_eq!(client.transfer(22, 0, &mut []), 32);
    assert_eq!(client.transfer(23, 0, &mut [9; 8]), 0);
    let mut size = [0; 8];
    assert_eq!(peer.transfer(24, 0, &mut size), 8);
    assert_eq!(size, [9; 8]);
    drop(owner);
    assert_eq!(server.endpoint.unwrap().transfer(2, 0, &mut [0]), 0);
    let mut abandoned = Socket::default();
    assert_eq!(abandoned.stream(19, 1, &ticket, false), 0);
    drop(abandoned);
    assert_eq!(Socket::default().stream(20, 1, &ticket, true), -107);
}

#[test]
fn ancillary_data_keeps_its_offset_across_short_reads() {
    let (a, b) = End::pair();
    let mut data = [0; TAG+8];
    assert_eq!(a.transfer(3, 0, &mut [1; 3]), 3);
    assert_eq!(a.transfer(17, 0, &mut [2; TAG+2]), 2);
    assert_eq!(a.transfer(17, 0, &mut [3; TAG+2]), 2);
    assert_eq!(b.transfer(18, 0, &mut data), (TAG+3) as i32);
    assert_eq!(&data[..TAG], &[0; TAG]);
    assert_eq!(b.transfer(18, 0, &mut data[..TAG+1]), (TAG+1) as i32);
    assert_eq!(&data[..TAG+1], &[2; TAG+1]);
    assert_eq!(b.transfer(18, 0, &mut data), (TAG+1) as i32);
    assert_eq!(&data[..TAG], &[0; TAG]);
    assert_eq!(b.transfer(2, 0, &mut [0]), 1);
    assert_eq!(b.transfer(18, 0, &mut data), (TAG+1) as i32);
    assert_eq!(&data[..TAG], &[0; TAG]);
    assert_eq!(data[TAG], 3);
    assert_eq!(b.transfer(18, 0, &mut data), -11);
    for _ in 0..8 { assert_eq!(a.transfer(17, 0, &mut [4; TAG+1]), 1); }
    assert_eq!(a.transfer(17, 0, &mut [4; TAG+1]), -11);
}
