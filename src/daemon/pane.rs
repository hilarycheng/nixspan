// A master belongs to a retained tmux server. Its direct fork child
// redeems the offer once and waits for its own shell's exit status.
use crate::bridge::{Pane, Pipe};
use std::sync::{Arc, Mutex, Weak};

static PANES: Mutex<Vec<Weak<Session>>> = Mutex::new(Vec::new());

struct Session {
    ticket: [u8; 16],
    state: Mutex<State>,
}
struct State {
    host: Option<Pane>,
    started: bool,
    code: Option<i32>,
}

#[derive(Default)]
pub struct Channel {
    session: Option<Arc<Session>>,
    slave: bool,
}

impl Channel {
    pub fn active(&self) -> bool { self.session.is_some() }

    fn open(&mut self, pipe: &Pipe, op: u8, data: &mut [u8]) -> i32 {
        if self.active() || data.len() < 16 { return -22; }
        let (id, rest) = data.split_at_mut(16);
        if id == [0; 16] { return -22; }
        let mut panes = PANES.lock().unwrap();
        panes.retain(|s| s.strong_count() != 0);
        let found = panes.iter().filter_map(Weak::upgrade).find(|s| s.ticket == id);
        if op == 25 {
            if found.is_some() || panes.len() >= 16 { return -11; }
            let Ok(size) = <&[u8; 8]>::try_from(&*rest) else { return -22 };
            let Some(host) = Pane::open(pipe, size) else { return -13 };
            let session = Arc::new(Session {
                ticket: id.try_into().unwrap(),
                state: Mutex::new(State { host: Some(host), started: false, code: None }),
            });
            panes.push(Arc::downgrade(&session));
            self.session = Some(session);
        } else {
            drop(panes);
            let Some(session) = found else { return -13 };
            let mut state = session.state.lock().unwrap();
            if state.started { return -13; }
            let Some(host) = &mut state.host else { return -32 };
            let result = host.start(pipe, rest);
            if result != 0 { return result; }
            state.started = true;
            drop(state);
            self.session = Some(session);
            self.slave = true;
        }
        0
    }

    pub fn request(&mut self, pipe: &mut Pipe, op: u8, flags: u8, data: &mut [u8]) -> Option<i32> {
        if matches!(op, 3 | 25 | 26 | 28) && !pipe.read(data, 1000) { return None; }
        if matches!(op, 25 | 26) { return Some(self.open(pipe, op, data)); }
        let mut state = self.session.as_ref()?.state.lock().unwrap();
        if self.slave {
            if op != 27 || !data.is_empty() { return Some(-22); }
            if let Some(code) = state.code { return Some(code); }
            let status = state.host.as_mut()?.request(27, 0, data);
            if status >= 0 { state.code = Some(status); }
            Some(status)
        } else if !matches!(op, 2 | 3 | 5 | 28) {
            Some(-129)
        } else if let Some(host) = &mut state.host {
            Some(host.request(op, flags, data))
        } else {
            Some(match op { 5 => 16, 2 => 0, _ => -32 })
        }
    }
}

impl Drop for Channel {
    fn drop(&mut self) {
        let Some(session) = &self.session else { return };
        let mut state = session.state.lock().unwrap();
        if self.slave && state.code.is_some() { return; }
        // Closing the master also wakes a waiting child. An aborted
        // slave cannot leave a running console behind.
        if state.code.is_none() {
            let code = state.host.as_mut().map(|p| p.request(27, 0, &mut [])).unwrap_or(-1);
            state.code = Some(if code < 0 { 129 } else { code });
        }
        let host = state.host.take();
        drop(state);
        drop(host);
    }
}
