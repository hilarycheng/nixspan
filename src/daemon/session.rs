use crate::protocol::{Command, Decision, Request};
use std::time::{Duration, Instant};

pub const SLOTS: usize = 2;
pub const MEMORY_KIB: u32 = 16 * 1024;
pub const HANDLES: u32 = 64;
pub const LEASE: Duration = Duration::from_secs(5);

#[derive(Clone, Copy, PartialEq, Eq)]
enum State {
    Starting,
    Ready,
    Claimed,
}

struct Slot {
    command: Command,
    id: u32,
    state: State,
    created: Instant,
    memory: u32,
    handles: u32,
}

impl Slot {
    fn live(&self, now: Instant) -> bool {
        now.saturating_duration_since(self.created) < LEASE
    }
}

#[derive(Default)]
pub struct Session {
    slots: [Option<Slot>; SLOTS],
}

impl Session {
    fn reserve(
        &mut self,
        command: Command,
        id: u32,
        memory: u32,
        handles: u32,
        now: Instant,
    ) -> Decision {
        if command == Command::Utility && (memory != MEMORY_KIB / 2 || handles != HANDLES / 2) {
            return Decision::Denied;
        }
        if !(1..=MEMORY_KIB).contains(&memory) || !(1..=HANDLES).contains(&handles) {
            return Decision::Denied;
        }
        let mut free_memory = MEMORY_KIB - memory;
        let mut free_handles = HANDLES - handles;
        for slot in self.slots.iter().flatten() {
            if (slot.state == State::Starting
                && (slot.command != Command::Utility || command != Command::Utility))
                || slot.memory > free_memory
                || slot.handles > free_handles
            {
                return Decision::Busy;
            }
            free_memory -= slot.memory;
            free_handles -= slot.handles;
        }
        let Some(empty) = self.slots.iter_mut().find(|s| s.is_none()) else {
            return Decision::Busy;
        };
        *empty = Some(Slot {
            command,
            id,
            state: State::Starting,
            created: now,
            memory,
            handles,
        });
        Decision::Granted(id)
    }

    pub fn decide(&mut self, req: Request, seq: u32, now: Instant) -> Decision {
        let (cmd, id) = match req {
            Request::Hello => return Decision::Granted(0),
            Request::Start(c, m, h) => return self.reserve(c, seq, m, h, now),
            Request::Claim(c) => {
                let Some(slot) = self
                    .slots
                    .iter_mut()
                    .flatten()
                    .filter(|s| {
                        let matches = s.command == c
                            || (s.command == Command::Utility
                                && matches!(c, Command::True | Command::Date));
                        matches && s.state == State::Ready && s.live(now)
                    })
                    .min_by_key(|s| s.id)
                else {
                    return Decision::Miss;
                };
                slot.command = c;
                slot.state = State::Claimed;
                return Decision::Granted(slot.id);
            }
            Request::Ready(c, i) | Request::Consume(c, i) | Request::Retire(c, i) => (c, i),
        };
        let Some(entry) = self
            .slots
            .iter_mut()
            .find(|s| s.as_ref().is_some_and(|s| s.command == cmd && s.id == id))
        else {
            return Decision::Denied;
        };
        match (req, entry.as_mut()) {
            (Request::Ready(..), Some(s)) if s.state == State::Starting && s.live(now) => {
                s.state = State::Ready
            }
            (Request::Consume(..), Some(s)) if s.state == State::Claimed && s.live(now) => {
                *entry = None
            }
            (Request::Retire(..), _) => *entry = None,
            _ => return Decision::Denied,
        }
        Decision::Granted(id)
    }
}
