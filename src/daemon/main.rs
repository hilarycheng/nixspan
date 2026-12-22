#![forbid(unsafe_code)]

mod protocol;
mod session;

use protocol::Frame;
use session::Session;
use std::{
    io::{self, Read, Write},
    process::ExitCode,
    time::Instant,
};

fn serve(mut input: impl Read, mut output: impl Write) -> io::Result<()> {
    let mut session = Session::default();
    let mut key = None;
    let mut seq = 0u32;
    while let Some(frame) = Frame::read(&mut input)? {
        seq = seq.checked_add(1).ok_or(io::ErrorKind::InvalidData)?;
        let key = *key.get_or_insert_with(|| frame.key());
        let request = frame.decode(key, seq).ok_or(io::ErrorKind::InvalidData)?;
        let decision = session.decide(request, seq, Instant::now());
        frame.reply(decision, &mut output)?;
    }
    Ok(())
}

fn main() -> ExitCode {
    if std::env::args_os().len() != 1 {
        return ExitCode::FAILURE;
    }
    match serve(io::stdin().lock(), io::stdout().lock()) {
        Ok(()) => ExitCode::SUCCESS,
        Err(_) => ExitCode::FAILURE,
    }
}

#[cfg(test)]
mod tests;
