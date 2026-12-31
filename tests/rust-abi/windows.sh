# Sourced by llvm.cmd rust-abi after staging both MINI probe.lib files.
"${cc[@]}" "${sdk[@]}" /Fo"$obj/check.obj" tests/check.c
shell clang-launcher
"${cc[@]}" "${sdk[@]}" /Fo"$obj/rust-layout.obj" tests/rust-abi/layout.c
for target in x86_64-unknown-nixspan x86_64-pc-windows-msvc; do
    (
        echo "Checking $target"
        native=$(mktemp -d "$out/abi.XXXXXXXX")
        trap 'rm -rf -- "$native"' EXIT
        link_native probe /stack:8388608 /opt:ref "$obj/rust-layout.obj" "build/rust-abi/$target/probe.lib" \
            build/rust-abi/x86_64-pc-windows-msvc/libcompiler_builtins.rlib
        result=$(cd "$native"; ../nsh.exe -c './probe.exe') || { printf '%s\n' "$result"; exit 1; }
        printf '%s\n' "$result"
        [[ $(grep -c '^PASS ' <<< "$result") == 4 && ! -e $native/abi.tmp ]]
    )
done
