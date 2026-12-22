use super::{
    protocol::{Command::*, Decision::*, Request::*, SIZE},
    serve,
    session::*,
};
use std::time::Instant;

fn frame(seq: u32, op: u32, command: u32, id: u32, mem: u32, handles: u32) -> [u8; SIZE] {
    let mut b = [0; SIZE];
    for (dst, value) in b.chunks_exact_mut(4).zip([
        u32::from_le_bytes(*b"NXSD"),
        1,
        1,
        2,
        3,
        4,
        seq,
        op,
        command,
        id,
        mem,
        handles,
    ]) {
        dst.copy_from_slice(&value.to_le_bytes());
    }
    b
}

#[test]
fn wire_sequence_and_one_shot_grants() {
    let stream = [
        frame(1, 1, 0, 0, 0, 0),
        frame(2, 2, 2, 0, 4096, 12),
        frame(3, 3, 2, 2, 0, 0),
        frame(4, 4, 2, 0, 0, 0),
        frame(5, 4, 2, 0, 0, 0),
        frame(6, 5, 2, 2, 0, 0),
        frame(7, 5, 2, 2, 0, 0),
    ]
    .concat();
    let mut out = Vec::new();
    serve(&stream[..], &mut out).unwrap();
    assert_eq!(out.len(), stream.len());
    for ((r, q), (id, status)) in out.chunks_exact(SIZE).zip(stream.chunks_exact(SIZE)).zip([
        (0, 1),
        (2, 1),
        (2, 1),
        (2, 1),
        (0, 2),
        (2, 1),
        (2, 4),
    ]) {
        assert_eq!(&r[..36], &q[..36]);
        assert_eq!(r[36], id);
        assert_eq!(r[48], status);
    }
}

#[test]
fn malformed_or_replayed_messages_close_the_connection() {
    let hello = frame(1, 1, 0, 0, 0, 0);
    let next = frame(2, 4, 1, 0, 0, 0);
    for n in 1..SIZE {
        let mut out = Vec::new();
        assert!(serve(&hello[..n], &mut out).is_err());
        assert!(out.is_empty());
    }
    let mut bad = vec![
        hello,
        frame(2, 1, 0, 0, 0, 0),
        frame(3, 4, 1, 0, 0, 0),
        frame(2, 3, 1, 0, 0, 0),
    ];
    for i in 0..SIZE {
        let mut f = next;
        f[i] ^= 0x80;
        bad.push(f);
    }
    for invalid in bad {
        let stream = [hello, invalid, next].concat();
        let mut out = Vec::new();
        assert!(serve(&stream[..], &mut out).is_err());
        assert_eq!(out.len(), SIZE);
    }
    let mut zero = hello;
    zero[8..24].fill(0);
    assert!(serve(&zero[..], Vec::new()).is_err());
}

#[test]
fn budget_is_held_until_consume_or_explicit_retirement() {
    let t = Instant::now();
    let mut s = Session::default();
    let mut seq = 1;
    let mut ask = |r| {
        seq += 1;
        s.decide(r, seq, t)
    };
    assert_eq!(ask(Start(True, 0, 1)), Denied);
    assert_eq!(ask(Start(True, u32::MAX, 1)), Denied);
    assert_eq!(ask(Start(True, 1, u32::MAX)), Denied);
    assert_eq!(ask(Start(Ls, MEMORY_KIB - 1, HANDLES - 1)), Granted(5));
    assert_eq!(ask(Start(Date, 1, 1)), Busy);
    assert_eq!(ask(Ready(Date, 5)), Denied);
    assert_eq!(ask(Ready(Ls, 5)), Granted(5));
    assert_eq!(ask(Consume(Ls, 5)), Denied);
    assert_eq!(ask(Claim(Ls)), Granted(5));
    assert_eq!(ask(Start(Date, 2, 1)), Busy);
    assert_eq!(ask(Start(Date, 1, 2)), Busy);
    assert_eq!(ask(Start(Date, 1, 1)), Granted(13));
    assert_eq!(ask(Ready(Date, 13)), Granted(13));
    assert_eq!(ask(Start(True, 1, 1)), Busy);
    assert_eq!(ask(Retire(Ls, 5)), Granted(5));
    assert_eq!(ask(Consume(Ls, 5)), Denied);
    assert_eq!(ask(Claim(Date)), Granted(13));
    assert_eq!(ask(Consume(Date, 13)), Granted(13));
    assert_eq!(ask(Start(True, MEMORY_KIB, HANDLES)), Granted(20));
}

#[test]
fn expiry_cannot_free_capacity_or_resurrect_a_slot() {
    let mut s = Session::default();
    let t = Instant::now();
    assert_eq!(s.decide(Start(Date, 1, 1), 2, t), Granted(2));
    assert_eq!(s.decide(Ready(Date, 2), 3, t), Granted(2));
    assert_eq!(s.decide(Claim(Date), 4, t), Granted(2));
    let late = t + LEASE;
    assert_eq!(s.decide(Consume(Date, 2), 5, late), Denied);
    assert_eq!(s.decide(Start(Date, MEMORY_KIB, 1), 6, late), Busy);
    assert_eq!(s.decide(Retire(Date, 2), 7, late), Granted(2));
    assert_eq!(s.decide(Start(Date, MEMORY_KIB, 1), 8, late), Granted(8));
    assert_eq!(s.decide(Ready(Date, 2), 9, late), Denied);
    assert_eq!(s.decide(Ready(Date, 8), 10, late + LEASE), Denied);
}

#[test]
fn shared_worker_binds_exactly_one_eligible_command() {
    let mut s = Session::default();
    let t = Instant::now();
    assert_eq!(s.decide(Start(Utility, 1, 32), 1, t), Denied);
    assert_eq!(s.decide(Start(Utility, 8192, 32), 2, t), Granted(2));
    assert_eq!(s.decide(Ready(Utility, 2), 3, t), Granted(2));
    assert_eq!(s.decide(Claim(Ls), 4, t), Miss);
    assert_eq!(s.decide(Claim(Date), 5, t), Granted(2));
    assert_eq!(s.decide(Consume(True, 2), 6, t), Denied);
    assert_eq!(s.decide(Consume(Date, 2), 7, t), Granted(2));
    assert_eq!(s.decide(Claim(True), 8, t), Miss);
}

#[test]
fn parallel_utility_starts_stay_within_two_slots() {
    let mut s = Session::default();
    let t = Instant::now();
    assert_eq!(s.decide(Start(Utility, 8192, 32), 2, t), Granted(2));
    assert_eq!(s.decide(Start(True, 1, 1), 3, t), Busy);
    assert_eq!(s.decide(Start(Utility, 8192, 32), 4, t), Granted(4));
    assert_eq!(s.decide(Start(Utility, 8192, 32), 5, t), Busy);
    assert_eq!(s.decide(Ready(Utility, 4), 6, t), Granted(4));
    assert_eq!(s.decide(Claim(Date), 7, t), Granted(4));
    assert_eq!(s.decide(Start(Utility, 8192, 32), 8, t), Busy);
    assert_eq!(s.decide(Consume(Date, 4), 9, t), Granted(4));
    assert_eq!(s.decide(Start(Utility, 8192, 32), 10, t), Granted(10));
    assert_eq!(s.decide(Ready(Utility, 2), 11, t), Granted(2));
    assert_eq!(s.decide(Claim(True), 12, t), Granted(2));
    assert_eq!(s.decide(Consume(Date, 4), 13, t), Denied);
    assert_eq!(s.decide(Retire(Utility, 10), 14, t), Granted(10));
}
