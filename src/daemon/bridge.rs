use std::ffi::c_void;
use std::ptr::NonNull;

type Raw = *mut c_void;
unsafe extern "C" {
    fn shared_init(server: i32, managed: i32) -> i32;
    fn shared_listener(first: i32) -> Raw;
    fn shared_connect() -> Raw;
    fn shared_accept(pipe: Raw) -> i32;
    fn shared_transfer(pipe: Raw, data: *mut u8, size: u32, write: i32, timeout: u32) -> i32;
    fn shared_disconnect(pipe: Raw);
    fn shared_close(pipe: Raw);
    fn shared_shutdown();
    fn shared_register(pipe: Raw) -> i32;
    fn shared_watch();
    fn shared_finish();
    fn pool_start(depth: u32) -> i32;
    fn pool_end();
    fn pool_outstanding() -> u32;
    fn pool_detach(pipe: Raw) -> i32;
    fn pool_is_server(pipe: Raw) -> i32;
    fn pool_pane_open(pipe: Raw, size: *const u8) -> Raw;
    fn pool_pane_start(pane: Raw, pipe: Raw, data: *mut u8, len: u32) -> i32;
    fn pool_pane_request(pane: Raw, op: u32, flags: u32, data: *mut u8, len: u32) -> i32;
    fn pool_pane_close(pane: Raw);
    fn pool_hello(key: *mut u8) -> i32;
    fn pool_lease(child: Raw, pipe: Raw, name: *const u16) -> i32;
    fn pool_usage(child: Raw, usage: *mut u64) -> i32;
    fn pool_alive(child: Raw) -> i32;
    fn pool_create() -> Raw;
    fn pool_execute(
        child: Raw,
        pipe: Raw,
        op: u32,
        cwd: *const u16,
        buf: *mut u8,
        n: *mut u32,
    ) -> u32;
    fn ns_release(child: Raw);
}

pub struct Host;
impl Host {
    pub fn start(depth: usize, managed: bool) -> Option<Self> {
        if !(1..=64).contains(&depth) || unsafe { shared_init(1, managed.into()) } == 0 {
            return None;
        }
        let host = Self;
        (unsafe { pool_start(depth as u32) } != 0).then_some(host)
    }
    pub fn stop(&self) {
        unsafe { shared_shutdown() }
    }
    pub fn watch(&self) {
        unsafe { shared_watch() }
    }
}
impl Drop for Host {
    fn drop(&mut self) {
        unsafe {
            pool_end();
            shared_finish()
        }
    }
}

pub struct Pipe(NonNull<c_void>);
pub struct Pane(NonNull<c_void>);
// The session mutex serializes all operations including the final close.
unsafe impl Send for Pane {}
impl Pane {
    pub fn open(pipe: &Pipe, size: &[u8; 8]) -> Option<Self> {
        NonNull::new(unsafe { pool_pane_open(pipe.0.as_ptr(), size.as_ptr()) }).map(Self)
    }
    pub fn start(&mut self, pipe: &Pipe, data: &mut [u8]) -> i32 {
        let Ok(n) = u32::try_from(data.len()) else { return -22 };
        unsafe { pool_pane_start(self.0.as_ptr(), pipe.0.as_ptr(), data.as_mut_ptr(), n) }
    }
    pub fn request(&mut self, op: u8, flags: u8, data: &mut [u8]) -> i32 {
        let Ok(n) = u32::try_from(data.len()) else { return -22 };
        unsafe { pool_pane_request(self.0.as_ptr(), op.into(), flags.into(), data.as_mut_ptr(), n) }
    }
}
impl Drop for Pane {
    fn drop(&mut self) {
        unsafe { pool_pane_close(self.0.as_ptr()) }
    }
}
unsafe impl Send for Pipe {}
impl Pipe {
    pub fn listen(first: bool) -> Option<Self> {
        NonNull::new(unsafe { shared_listener(first.into()) }).map(Self)
    }
    pub fn connect() -> Option<Self> {
        if unsafe { shared_init(0, 0) } == 0 {
            return None;
        }
        for _ in 0..10 {
            if let Some(raw) = NonNull::new(unsafe { shared_connect() }) {
                return Some(Self(raw));
            }
            std::thread::sleep(std::time::Duration::from_millis(10));
        }
        None
    }
    pub fn accept(&mut self) -> i32 {
        unsafe { shared_accept(self.0.as_ptr()) }
    }
    pub fn prove_session(&mut self) -> bool {
        let mut key = [0; 16];
        unsafe { pool_hello(key.as_mut_ptr()) != 0 && self.send(&mut key) }
    }
    pub fn is_server(&self) -> bool {
        unsafe { pool_is_server(self.0.as_ptr()) != 0 }
    }
    pub fn detach(&mut self) {
        let mut ack = [0; 1];
        if self.prove_session() && self.read(&mut ack, 1000) && ack == [1] {
            let ok = unsafe { pool_detach(self.0.as_ptr()) } != 0;
            if self.send(&mut [u8::from(ok)]) {
                self.read(&mut [0; 1], 1000);
            }
        }
    }
    pub fn hello(&mut self) {
        let mut key = [0; 16];
        if unsafe { shared_register(self.0.as_ptr()) != 0 && pool_hello(key.as_mut_ptr()) != 0 }
            && self.send(&mut key)
        {
            // Wait for the shell to read the key before disconnecting the pipe.
            self.read(&mut [0; 1], 1000);
        }
    }
    pub fn disconnect(&mut self) {
        unsafe { shared_disconnect(self.0.as_ptr()) }
    }
    fn transfer(&mut self, data: &mut [u8], write: bool, timeout: u32) -> bool {
        let Ok(n) = u32::try_from(data.len()) else {
            return false;
        };
        unsafe {
            shared_transfer(self.0.as_ptr(), data.as_mut_ptr(), n, write.into(), timeout) != 0
        }
    }
    pub fn send(&mut self, data: &mut [u8]) -> bool {
        self.transfer(data, true, 1000)
    }
    pub fn read(&mut self, data: &mut [u8], timeout: u32) -> bool {
        self.transfer(data, false, timeout)
    }
}
impl Drop for Pipe {
    fn drop(&mut self) {
        unsafe { shared_close(self.0.as_ptr()) }
    }
}

pub struct Worker(NonNull<c_void>);
unsafe impl Send for Worker {}
impl Worker {
    pub fn outstanding() -> usize {
        unsafe { pool_outstanding() as usize }
    }
    pub fn create() -> Option<Self> {
        NonNull::new(unsafe { pool_create() }).map(Self)
    }
    pub fn usage(worker: Option<&Self>) -> Option<[u64; 3]> {
        let raw = worker.map_or(std::ptr::null_mut(), |w| w.0.as_ptr());
        let mut result = [0; 3];
        (unsafe { pool_usage(raw, result.as_mut_ptr()) } != 0).then_some(result)
    }
    pub fn alive(&self) -> bool {
        unsafe { pool_alive(self.0.as_ptr()) != 0 }
    }
    pub fn lend(self, pipe: &mut Pipe, name: &[u16; 65]) -> bool {
        name[64] == 0 && unsafe { pool_lease(self.0.as_ptr(), pipe.0.as_ptr(), name.as_ptr()) } != 0
    }
    pub fn execute(
        self,
        pipe: &mut Pipe,
        query: u8,
        path: &[u16; 260],
        body: &mut [u8; 4096],
    ) -> (u8, usize) {
        let mut n = 0;
        if path[259] != 0 || query >= 11 {
            return (125, 0);
        }
        let code = unsafe {
            pool_execute(
                self.0.as_ptr(),
                pipe.0.as_ptr(),
                query.into(),
                path.as_ptr(),
                body.as_mut_ptr(),
                &mut n,
            )
        };
        if code > 255 || n > 4096 {
            return (125, 0);
        }
        (code as u8, n as usize)
    }
}
impl Drop for Worker {
    fn drop(&mut self) {
        unsafe { ns_release(self.0.as_ptr()) }
    }
}

pub fn tcp_poll(s: &std::net::TcpStream, events: u8) -> i32 {
    use std::os::windows::io::AsRawSocket;
    #[repr(C)]
    struct PollFd { socket: usize, events: i16, revents: i16 }
    #[link(name = "ws2_32")]
    unsafe extern "system" {
        fn WSAPoll(fds: *mut PollFd, count: u32, timeout: i32) -> i32;
    }
    let mut fd = PollFd { socket: s.as_raw_socket() as usize, events: 0, revents: 0 };
    if events & 1 != 0 { fd.events |= 0x100; }
    if events & 4 != 0 { fd.events |= 0x10; }
    if unsafe { WSAPoll(&mut fd, 1, 0) } < 0 { return -5; }
    let mut result = 0;
    if fd.revents & 0x100 != 0 { result |= 1; }
    if fd.revents & 0x10 != 0 { result |= 4; }
    if fd.revents & 1 != 0 { result |= 8; }
    if fd.revents & 2 != 0 { result |= 16; }
    result
}

pub fn tcp_keepalive(stream: &std::net::TcpStream, enabled: bool) -> i32 {
    use std::os::windows::io::AsRawSocket;
    #[link(name = "ws2_32")]
    unsafe extern "system" {
        fn setsockopt(socket: usize, level: i32, option: i32, value: *const i32, size: i32) -> i32;
    }
    let value = i32::from(enabled);
    // SOL_SOCKET, SO_KEEPALIVE. Winsock copies the BOOL during the call.
    if unsafe { setsockopt(stream.as_raw_socket() as usize, 0xffff, 8, &value, 4) } == 0 {
        0
    } else {
        -5
    }
}
