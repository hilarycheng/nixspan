// The CRT calls this entry point. Keep the upstream command line, reader,
// parser, executor, cleanup and exit handling in src/bin/fish.rs.
include!(concat!(env!("NIXSPAN_FISH_SRC"), "/bin/fish.rs"));

#[unsafe(export_name = "main")]
pub extern "C" fn nixspan_main() -> i32 {
    main();
    0
}
