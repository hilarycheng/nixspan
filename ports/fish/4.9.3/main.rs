// The CRT calls this entry point. Keep the upstream command line, reader,
// parser, executor, cleanup and exit handling in src/bin/fish.rs.
include!(concat!(env!("NIXSPAN_FISH_SRC"), "/bin/fish.rs"));

#[unsafe(export_name = "main")]
pub extern "C" fn nixspan_main() -> i32 {
    unsafe extern "C" {
        fn ns_session() -> i32;
        fn ns_mapping(index: usize, target: bool) -> *const u16;
    }
    if unsafe { ns_session() } < 0 || unsafe { nix::path::init_mounts(ns_mapping) }.is_err() {
        return 125;
    }
    main();
    0
}
