#![deny(unsafe_code)]
#[allow(unsafe_code)]
mod bridge;
mod tcp;
mod udp;
mod local;
mod pane;
use bridge::{Host, Pipe, Worker};
use std::{
    collections::VecDeque,
    io::{self, Write},
    os::windows::ffi::OsStrExt,
    process::ExitCode,
    sync::{Condvar, Mutex},
    thread,
    time::{Duration, Instant},
};

const MAGIC: [u8; 4] = *b"NXP1";
const STATUS: u8 = 11;
const STOP: u8 = 12;
const QUERIES: [&str; 11] = [
    "rev-parse --git-dir",
    "config --bool bash.showDirtyState",
    "diff --no-ext-diff --quiet --exit-code",
    "diff --cached --no-ext-diff --quiet --exit-code",
    "rev-parse --verify --quiet refs/stash",
    "rev-list --left-right @{upstream}...HEAD",
    "describe --tags --exact-match",
    "symbolic-ref --quiet --short HEAD",
    "config init.defaultBranch",
    "rev-parse --show-prefix",
    "rev-parse --show-toplevel",
];
type Request = [u8; 536];
type Response = [u8; 4112];

fn header(b: &mut [u8], id: u8, seq: u8, len: usize) {
    b[..4].copy_from_slice(&MAGIC);
    b[4] = id;
    b[5] = seq;
    b[6..8].copy_from_slice(&(len as u16).to_le_bytes());
}
fn fields(b: &[u8], seq: u8) -> Option<(u8, usize)> {
    if b.len() < 16 || b[..4] != MAGIC || b[5] != seq || b[8..16] != [0; 8] {
        return None;
    }
    let len = u16::from_le_bytes([b[6], b[7]]) as usize;
    if len > b.len() - 16 || b[16 + len..].iter().any(|v| *v != 0) {
        return None;
    }
    Some((b[4], len))
}
fn decode(b: &Request, seq: u8) -> Option<(u8, [u16; 260])> {
    let (op, n) = fields(b, seq)?;
    let mut cwd = [0; 260];
    if op == STATUS || op == STOP {
        return (n == 0).then_some((op, cwd));
    }
    if usize::from(op) >= QUERIES.len() || !(8..=518).contains(&n) || n % 2 != 0 {
        return None;
    }
    for (slot, unit) in cwd.iter_mut().zip(b[16..16 + n].chunks_exact(2)) {
        *slot = u16::from_le_bytes([unit[0], unit[1]]);
    }
    let path = String::from_utf16(&cwd[..n / 2]).ok()?;
    let bytes = path.as_bytes();
    if !bytes[0].is_ascii_alphabetic() || bytes.get(1..3) != Some(b":\\") {
        return None;
    }
    if path[3..].split('\\').any(|seg| {
        seg.is_empty()
            || seg.ends_with(['.', ' '])
            || seg.contains(['/', ':', '?', '*', '<', '>', '|', '"'])
            || seg.chars().any(char::is_control)
    }) {
        return None;
    }
    Some((op, cwd))
}
fn request(op: u8, seq: u8, path: &[u16]) -> Option<Request> {
    if path.len() >= 260 {
        return None;
    }
    let mut r = [0; 536];
    header(&mut r, op, seq, path.len() * 2);
    for (v, out) in path.iter().zip(r[16..].chunks_exact_mut(2)) {
        out.copy_from_slice(&v.to_le_bytes())
    }
    decode(&r, seq)?;
    Some(r)
}

struct State {
    ready: VecDeque<Worker>,
    running: usize,
    starting: bool,
    closed: bool,
    created: u64,
    busy_since: Option<Instant>,
    refill_us: u128,
    hits: u64,
    waits: u64,
    errors: u64,
    leased: u64,
}
struct Pool {
    capacity: usize,
    inner: Mutex<State>,
    changed: Condvar,
}
impl Pool {
    fn new(n: usize, first: Worker) -> Self {
        let mut ready = VecDeque::with_capacity(n);
        ready.push_back(first);
        Self {
            capacity: n,
            inner: Mutex::new(State {
                ready,
                running: 0,
                starting: false,
                closed: false,
                created: 1,
                busy_since: None,
                refill_us: 0,
                hits: 0,
                waits: 0,
                errors: 0,
                leased: 0,
            }),
            changed: Condvar::new(),
        }
    }
    fn close(&self) {
        self.inner.lock().unwrap().closed = true;
        self.changed.notify_all();
    }
    fn settled(&self, s: &mut State) {
        if s.ready.len() == self.capacity && s.running == 0 {
            if let Some(t) = s.busy_since.take() {
                s.refill_us = t.elapsed().as_micros();
            }
        }
    }
    fn refill(&self) {
        let mut failures = 0;
        loop {
            let mut s = self.inner.lock().unwrap();
            while !s.closed {
                let active = Worker::outstanding();
                if s.ready.len() < self.capacity && s.ready.len() + s.running + active < 64 {
                    break;
                }
                s = if active == 0 {
                    self.changed.wait(s).unwrap()
                } else {
                    self.changed
                        .wait_timeout(s, Duration::from_millis(250))
                        .unwrap()
                        .0
                };
            }
            if s.closed {
                return;
            }
            s.starting = true;
            drop(s);
            let worker = Worker::create();
            let mut s = self.inner.lock().unwrap();
            s.starting = false;
            if s.closed {
                return;
            }
            if let Some(w) = worker {
                s.ready.push_back(w);
                self.settled(&mut s);
                s.created = s.created.saturating_add(1);
                failures = 0;
                self.changed.notify_all();
            } else {
                s.errors = s.errors.saturating_add(1);
                failures = (failures + 1).min(6);
                drop(
                    self.changed
                        .wait_timeout_while(s, Duration::from_millis(50 << failures), |v| !v.closed)
                        .unwrap(),
                );
            }
        }
    }
    fn take(&self) -> Option<Worker> {
        let until = Instant::now() + Duration::from_millis(2000);
        let mut s = self.inner.lock().unwrap();
        let mut waited = false;
        while !s.closed && Instant::now() < until {
            if let Some(c) = s.ready.pop_front() {
                s.busy_since.get_or_insert_with(Instant::now);
                s.running += 1;
                self.changed.notify_all();
                drop(s);
                let valid = c.alive();
                s = self.inner.lock().unwrap();
                if !valid || s.closed {
                    s.errors = s.errors.saturating_add(1);
                    drop(s);
                    drop(c);
                    s = self.inner.lock().unwrap();
                    s.running -= 1;
                    self.changed.notify_all();
                    continue;
                }
                if waited {
                    s.waits = s.waits.saturating_add(1)
                } else {
                    s.hits = s.hits.saturating_add(1)
                }
                return Some(c);
            }
            waited = true;
            s = self
                .changed
                .wait_timeout(s, until.saturating_duration_since(Instant::now()))
                .unwrap()
                .0;
        }
        None
    }
    fn status(&self) -> String {
        let s = self.inner.lock().unwrap();
        // Keep the aggregate for existing clients. Ready workers are replaced
        // after a lease, so also report the long-lived host independently.
        let host = Worker::usage(None);
        let mut usage = host;
        for w in &s.ready {
            usage = usage
                .zip(Worker::usage(Some(w)))
                .map(|(a, b)| std::array::from_fn(|i| a[i].saturating_add(b[i])));
        }
        let mem = usage
            .zip(host)
            .map(|([private, ws, handles], [host_private, _, host_handles])| {
                format!(
                    "private_kib={} ws_kib={} handles={} host_private_kib={} host_handles={}",
                    private / 1024,
                    ws / 1024,
                    handles,
                    host_private / 1024,
                    host_handles
                )
            })
            .unwrap_or_else(|| "usage=unavailable".to_string());
        format!(
            "capacity={} ready={} running={} starting={} created={} hits={} waits={} errors={} leased={} active={} refill_us={} {mem}\n",
            self.capacity,
            s.ready.len(),
            s.running,
            u8::from(s.starting),
            s.created,
            s.hits,
            s.waits,
            s.errors,
            s.leased,
            Worker::outstanding(),
            s.refill_us
        )
    }
    fn execute(&self, p: &mut Pipe, op: u8, cwd: &[u16; 260], out: &mut [u8; 4096]) -> (u8, usize) {
        if op == STATUS || op == STOP {
            let status = if op == STATUS {
                self.status()
            } else {
                "stopping\n".to_string()
            };
            out[..status.len()].copy_from_slice(status.as_bytes());
            return (0, status.len());
        }
        let Some(w) = self.take() else {
            return (125, 0);
        };
        let (code, n) = w.execute(p, op, cwd, out);
        let mut s = self.inner.lock().unwrap();
        s.running -= 1;
        self.settled(&mut s);
        if matches!(code, 124 | 125 | 130) {
            s.errors = s.errors.saturating_add(1)
        }
        self.changed.notify_all();
        (code, n)
    }
}

const CLAIM: u8 = 13;
const HELLO: u8 = 14;
const RESOLVE: u8 = 15;

// Prove the session before the worker discloses its hostname.
fn resolve(pipe: &mut Pipe) {
    use std::net::{IpAddr, ToSocketAddrs};
    let mut query = [0; 256];
    if !pipe.prove_session() || !pipe.read(&mut query, 1000) {
        return;
    }
    let Some(end) = query.iter().position(|&b| b == 0) else { return };
    let Ok(host) = std::str::from_utf8(&query[..end]) else { return };
    if host.is_empty() || host.contains([':', '/', '\\']) {
        return;
    }
    let mut result = [0; 1 + 64 * 17];
    let mut count = 0;
    if let Ok(addresses) = (host, 0).to_socket_addrs() {
        for (item, addr) in result[1..].chunks_exact_mut(17).zip(addresses) {
            let bytes: &[u8] = match addr.ip() {
                IpAddr::V4(ip) => &ip.octets(),
                IpAddr::V6(ip) => &ip.octets(),
            };
            item[0] = if bytes.len() == 4 { 4 } else { 6 };
            item[1..=bytes.len()].copy_from_slice(bytes);
            count += 1;
        }
    }
    result[0] = count;
    if pipe.send(&mut result) {
        pipe.read(&mut [0; 1], 1000);
    }
}

fn tool_name(r: &Request) -> Option<[u16; 65]> {
    let (op, n) = fields(r, 1)?;
    if op != CLAIM || !(1..=64).contains(&n) {
        return None;
    }
    let mut name = [0; 65];
    for (slot, &c) in name.iter_mut().zip(&r[16..16 + n]) {
        if !c.is_ascii_alphanumeric() && !matches!(c, b'-' | b'_') {
            return None;
        }
        *slot = u16::from(c);
    }
    Some(name)
}

fn lend(pool: &Pool, pipe: &mut Pipe, r: &Request) {
    let Some(name) = tool_name(r) else { return };
    let Some(worker) = pool.take() else { return };
    let ok = worker.lend(pipe, &name);
    let mut s = pool.inner.lock().unwrap();
    s.running -= 1;
    if ok {
        s.leased = s.leased.saturating_add(1);
    } else {
        s.errors = s.errors.saturating_add(1);
    }
    pool.settled(&mut s);
    pool.changed.notify_all();
}

fn transaction<'s>(pool: &Pool, pipe: &mut Pipe, role: i32, scope: &'s thread::Scope<'s, '_>) -> bool {
    for seq in 1..=32 {
        let mut r = [0; 536];
        if !pipe.read(&mut r, 1000) {
            break;
        }
        if seq == 1 && role == 2 && fields(&r, 1) == Some((HELLO, 0)) {
            pipe.hello();
            break;
        }
        if seq == 1 && matches!(role, 2..=4) && r[4] == CLAIM {
            lend(pool, pipe, &r);
            break;
        }
        if seq == 1 && role == 3 && fields(&r, 1) == Some((RESOLVE, 0)) {
            resolve(pipe);
            break;
        }
        if seq == 1 && role == 3 && fields(&r, 1) == Some((17, 0)) {
            pipe.detach();
            break;
        }
        if seq == 1 && role == 3 && fields(&r, 1) == Some((16, 0)) {
            // A live connection owns its pipe until the worker closes it.
            // Replace the listener first, keeping normal tool requests available.
            if let Some(listener) = Pipe::listen(false) {
                let session = std::mem::replace(pipe, listener);
                let _ = thread::Builder::new().spawn_scoped(scope, move || tcp::serve(session));
            }
            break;
        }
        if matches!(role, 3 | 4) {
            break;
        }
        let Some((op, path)) = decode(&r, seq) else {
            break;
        };
        if role != 1 && op >= STATUS {
            break;
        }
        let mut b: Response = [0; 4112];
        let (code, n) = pool.execute(pipe, op, &path, (&mut b[16..]).try_into().unwrap());
        header(&mut b, code, seq, n);
        if !pipe.send(&mut b) {
            break;
        }
        let mut ack = [0; 1];
        if !pipe.read(&mut ack, 1000) || ack[0] != seq {
            break;
        }
        if op == STOP {
            return true;
        }
    }
    false
}
fn serve(depth: usize, managed: bool) -> Result<u8, &'static str> {
    let host = Host::start(depth, managed).ok_or("cannot start host or pin the native worker")?;
    let ports = (0..4)
        .map(|i| Pipe::listen(i == 0))
        .collect::<Option<Vec<_>>>()
        .ok_or("shared endpoint is unavailable")?;
    let pool = Pool::new(
        depth,
        Worker::create().ok_or("native worker did not become ready")?,
    );
    thread::scope(|scope| {
        scope.spawn(|| pool.refill());
        if managed {
            scope.spawn(|| host.watch());
        }
        for mut pipe in ports {
            let pool = &pool;
            let host = &host;
            scope.spawn(move || {
                loop {
                    match pipe.accept() {
                        role @ 1..=4 => {
                            let stop = transaction(pool, &mut pipe, role, scope);
                            pipe.disconnect();
                            if stop {
                                break;
                            }
                        }
                        0 => continue,
                        _ => break,
                    }
                }
                pool.close();
                host.stop();
            });
        }
    });
    Ok(0)
}
fn exchange(pipe: &mut Pipe, op: u8, seq: u8, cwd: &[u16]) -> Result<(u8, Vec<u8>), &'static str> {
    let mut r = request(op, seq, cwd).ok_or("unsupported request or directory")?;
    let mut b = [0; 4112];
    if !pipe.send(&mut r) || !pipe.read(&mut b, 7000) {
        return Err("request interrupted");
    }
    let (code, n) = fields(&b, seq).ok_or("invalid response")?;
    if !pipe.send(&mut [seq]) {
        return Err("reply interrupted");
    }
    let text = &b[16..16 + n];
    if text
        .iter()
        .any(|&v| (v < 32 && v != b'\n' && v != b'\t') || v == 127)
    {
        return Err("invalid output");
    }
    Ok((code, text.to_vec()))
}
fn run() -> Result<u8, &'static str> {
    let args = std::env::args_os()
        .skip(1)
        .map(|x| x.into_string().map_err(|_| "invalid argument"))
        .collect::<Result<Vec<_>, _>>()?;
    let op = match args.first().map(String::as_str) {
        Some("serve" | "session") if args.len() <= 2 => {
            let depth = args
                .get(1)
                .map_or(Ok(16), |v| v.parse::<usize>())
                .map_err(|_| "invalid capacity")?;
            if !(1..=64).contains(&depth) {
                return Err("capacity must be 1..64");
            }
            return serve(depth, args[0] == "session");
        }
        Some("stop") if args.len() == 1 => STOP,
        Some("status") if args.len() == 1 => STATUS,
        Some("prompt") if args.len() == 1 || (args.len() == 2 && args[1] == "--timing") => 0,
        Some("git") => QUERIES
            .iter()
            .position(|q| {
                q.split_ascii_whitespace()
                    .eq(args[1..].iter().map(String::as_str))
            })
            .ok_or("unsupported git query")? as u8,
        _ => return Err("nxpool serve [1..64] | status | stop | prompt | git <query>"),
    };
    let cwd = if op < STATUS {
        std::env::current_dir()
            .map_err(|_| "invalid directory")?
            .as_os_str()
            .encode_wide()
            .take(260)
            .collect()
    } else {
        Vec::new()
    };
    let start = Instant::now();
    let mut pipe = Pipe::connect().ok_or("shared daemon unavailable")?;
    let mut out = io::stdout().lock();
    if args[0] == "prompt" {
        for q in 0..11 {
            let (code, body) = exchange(&mut pipe, q, q + 1, &cwd)?;
            if matches!(code, 124 | 125 | 130) {
                return Err("request failed");
            }
            write!(out, "{} {} {}\n", q, code, body.len())
                .and_then(|_| out.write_all(&body))
                .map_err(|_| "output error")?;
        }
        out.flush().map_err(|_| "output error")?;
        if args.len() == 2 {
            eprintln!("elapsed_us={}", start.elapsed().as_micros());
        }
        Ok(0)
    } else {
        let (code, body) = exchange(&mut pipe, op, 1, &cwd)?;
        out.write_all(&body).map_err(|_| "output error")?;
        Ok(code)
    }
}
fn main() -> ExitCode {
    match run() {
        Ok(code) => ExitCode::from(code),
        Err(msg) => {
            eprintln!("nxpool: {msg}");
            ExitCode::from(125)
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn tool_frames() {
        for (name, valid) in [
            ("x", true),
            ("new-tool_42", true),
            ("", false),
            ("../x", false),
            ("ls.exe", false),
            ("x:y", false),
            ("a\0", false),
        ] {
            let mut req = [0; 536];
            header(&mut req, CLAIM, 1, name.len());
            req[16..16 + name.len()].copy_from_slice(name.as_bytes());
            assert_eq!(tool_name(&req).is_some(), valid);
            req[535] = 1;
            assert!(tool_name(&req).is_none());
        }
        let mut req = [0; 536];
        header(&mut req, CLAIM, 1, 65);
        req[16..81].fill(b'x');
        assert!(tool_name(&req).is_none());
    }
    #[test]
    fn validate_only_fixed_operations() {
        let path = "C:\\repo".encode_utf16().collect::<Vec<_>>();
        for op in 0..11 {
            assert!(request(op, 1, &path).is_some())
        }
        for op in 11..=255 {
            assert!(request(op, 1, &path).is_none())
        }
        assert!(request(STATUS, 1, &[]).is_some());
        assert!(request(STOP, 1, &[]).is_some());
        assert!(request(0, 1, &[]).is_none());
    }
    #[test]
    fn path_limits() {
        for p in [
            "C:\\foo\\..\\bar",
            "C:\\repo:ads",
            "\\\\server\\dir",
            "C:\\a\0b",
            "C:\\x.",
            "c:/repo",
        ] {
            assert!(request(1, 1, &p.encode_utf16().collect::<Vec<_>>()).is_none())
        }
        let mut v = "C:\\".encode_utf16().collect::<Vec<_>>();
        v.resize(259, 97);
        assert!(request(1, 1, &v).is_some());
        v.push(97);
        assert!(request(1, 1, &v).is_none());
        v.truncate(4);
        v[3] = 0xd800;
        assert!(request(1, 1, &v).is_none());
    }
    #[test]
    fn reject_corrupt_and_replayed_frames() {
        let r = request(STATUS, 1, &[]).unwrap();
        for i in [0, 3, 5, 6, 7, 8, 15, 16, 535] {
            let mut wrong = r;
            wrong[i] = 255;
            assert!(decode(&wrong, 1).is_none())
        }
        assert!(decode(&r, 2).is_none());
        for i in 0..16 {
            assert!(fields(&r[..i], 1).is_none())
        }
        let mut b = [0; 4112];
        header(&mut b, 0, 1, 4096);
        assert_eq!(fields(&b, 1), Some((0, 4096)));
        header(&mut b, 0, 1, 4097);
        assert!(fields(&b, 1).is_none());
    }
}
