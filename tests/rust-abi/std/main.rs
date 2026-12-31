#![feature(restricted_std)]

fn main() {
    if let Err(e) = nixspan_std_probe::smoke() {
        eprintln!("std probe failed: {e:?}");
        std::process::exit(1);
    }
}
