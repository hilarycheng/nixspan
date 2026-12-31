# Exercise the real pipe protocol in a disposable prefix with its own pool.
(
    native=$(mktemp -d "$out/session.XXXXXXXX")
    lab=$native
    trap 'rm -rf -- "$lab"' EXIT
    mkdir -p "$lab"/{bin,home,etc,tmp}
    printf '[user]\nhome = /home\n' > "$lab/etc/nixspan.conf"
    : > "$lab/etc/fstab"
    native=$lab/bin
    cp "$out/pool/"nx{pool,worker}.exe "$out/utility-shells/bash.exe" "$native/"
    "${cc[@]}" "${sdk[@]}" /Fo"$obj/abi-session.obj" tests/rust-abi/session.c
    link_native bash-native "$obj/abi-session.obj"
    NIXSPAN_TOOL_MODULES=1 link_native netprobe /opt:ref "$obj/rust-layout.obj" "$obj/posix-layout.obj" \
        "build/rust-abi/$target/probe.lib" \
        build/rust-abi/x86_64-pc-windows-msvc/libcompiler_builtins.rlib "$sys/lib/posix.lib" "$sys/lib/jump.lib"
    python.exe -B tests/rust-abi/session.py "$lab"
)
