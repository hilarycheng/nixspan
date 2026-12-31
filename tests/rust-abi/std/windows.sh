# A real Rust main initializes std, including the Unix argc/argv slot.
(
    native=$(mktemp -d "$out/std.XXXXXXXX")
    trap 'rm -rf -- "$native"' EXIT
    "${cc[@]}" "${platform[@]}" /Fo"$obj/rust-unwind.obj" src/rust/unwind.c
    "${cc[@]}" "${platform[@]}" /Fo"$obj/rust-thread.obj" tests/rust-abi/std/thread.c
    link_native stdprobe "$obj/rust-thread.obj" "$obj/rust-unwind.obj" /stack:8388608 /opt:ref build/rust-abi/std/main.obj \
        build/rust-abi/std/stdprobe.lib build/rust-abi/x86_64-pc-windows-msvc/libcompiler_builtins.rlib \
        "$sys/lib/posix.lib" "$sys/lib/jump.lib"
    result=$(cd "$native"; timeout 40 ../nsh.exe -c './stdprobe.exe argument') || { echo "stdprobe status $?" >&2; printf '%s\n' "$result"; exit 1; }
    printf '%s\n' "$result"
    [[ $(grep -c '^PASS std ' <<< "$result") == 7 && ! -e $native/probe.tmp ]]
)
