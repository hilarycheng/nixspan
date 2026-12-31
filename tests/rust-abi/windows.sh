# Rebuild the matching POSIX library and run the C SDK checks first.
source tools/cross/windows.sh
"$tools/llvm-nm.exe" -g --defined-only "$sys/lib/libc.lib" "$sys/lib/posix.lib" |
    python.exe -B tests/rust-abi/exports.py
"${cc[@]}" "${sdk[@]}" /Fo"$obj/rust-layout.obj" tests/rust-abi/layout.c
MSYS2_ARG_CONV_EXCL= NIXSPAN_LIBDIR="$PWD/$sys/lib" NIXSPAN_CLANG="$tools/clang.exe" \
    bash tools/cross/nixspan-cc -Os -c tests/rust-abi/posix-layout.c -o "$obj/posix-layout.obj"
source tools/package-runtime.sh pool-only
source tools/utility-shells.sh
utility_shells
for target in x86_64-unknown-nixspan x86_64-pc-windows-msvc; do
    (
        echo "Checking $target"
        native=$(mktemp -d "$out/abi.XXXXXXXX")
        trap 'rm -rf -- "$native"' EXIT
        link_native probe /stack:8388608 /opt:ref "$obj/rust-layout.obj" "$obj/posix-layout.obj" \
            "build/rust-abi/$target/probe.lib" \
            build/rust-abi/x86_64-pc-windows-msvc/libcompiler_builtins.rlib "$sys/lib/posix.lib" "$sys/lib/jump.lib"
        result=$(cd "$native"; timeout 40 ../nsh.exe -c './probe.exe') || { printf '%s\n' "$result"; exit 1; }
        printf '%s\n' "$result"
        [[ $(grep -c '^PASS ' <<< "$result") == 16 && ! -e $native/abi.tmp && ! -e $native/meta.tmp && ! -e $native/test.fifo ]]
    )
    source tests/rust-abi/session.sh
done
