use std::io::{self, Read, Write};

pub const SIZE: usize = 64;
const MAGIC: u32 = u32::from_le_bytes(*b"NXSD");
const VERSION: u32 = 1;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Command {
    True = 1,
    Date = 2,
    Ls = 3,
    Utility = 4,
}

#[derive(Clone, Copy, Debug)]
pub enum Request {
    Hello,
    Start(Command, u32, u32),
    Ready(Command, u32),
    Claim(Command),
    Consume(Command, u32),
    Retire(Command, u32),
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Decision {
    Granted(u32),
    Miss,
    Busy,
    Denied,
}

pub struct Frame([u32; SIZE / 4]);

impl Frame {
    pub fn read(input: &mut impl Read) -> io::Result<Option<Self>> {
        let mut bytes = [0; SIZE];
        if input.read(&mut bytes[..1])? == 0 {
            return Ok(None);
        }
        input.read_exact(&mut bytes[1..])?;
        let mut words = [0; SIZE / 4];
        for (word, chunk) in words.iter_mut().zip(bytes.chunks_exact(4)) {
            *word = u32::from_le_bytes([chunk[0], chunk[1], chunk[2], chunk[3]]);
        }
        Ok(Some(Self(words)))
    }

    pub fn key(&self) -> [u32; 4] {
        [self.0[2], self.0[3], self.0[4], self.0[5]]
    }

    pub fn decode(&self, key: [u32; 4], seq: u32) -> Option<Request> {
        let w = &self.0;
        if w[0] != MAGIC
            || w[1] != VERSION
            || key == [0; 4]
            || self.key() != key
            || w[6] != seq
            || w[12..] != [0; 4]
        {
            return None;
        }
        if seq == 1 {
            return (w[7..12] == [1, 0, 0, 0, 0]).then_some(Request::Hello);
        }
        let command = match w[8] {
            1 => Command::True,
            2 => Command::Date,
            3 => Command::Ls,
            4 => Command::Utility,
            _ => return None,
        };
        match (w[7], w[9], w[10], w[11]) {
            (2, 0, mem, handles) => Some(Request::Start(command, mem, handles)),
            (3, id, 0, 0) if id > 0 => Some(Request::Ready(command, id)),
            (4, 0, 0, 0) if command != Command::Utility => Some(Request::Claim(command)),
            (5, id, 0, 0) if id > 0 => Some(Request::Consume(command, id)),
            (6, id, 0, 0) if id > 0 => Some(Request::Retire(command, id)),
            _ => None,
        }
    }

    pub fn reply(mut self, decision: Decision, output: &mut impl Write) -> io::Result<()> {
        self.0[12] = match decision {
            Decision::Granted(ticket) => {
                self.0[9] = ticket;
                1
            }
            Decision::Miss => 2,
            Decision::Busy => 3,
            Decision::Denied => 4,
        };
        let mut bytes = [0; SIZE];
        for (dst, word) in bytes.chunks_exact_mut(4).zip(self.0) {
            dst.copy_from_slice(&word.to_le_bytes());
        }
        output.write_all(&bytes)?;
        output.flush()
    }
}
