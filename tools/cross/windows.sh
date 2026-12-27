# Sourced by llvm.cmd posix-sdk. Keep private Windows kit inputs on this host.
source tools/cross/export.sh
"${cc[@]}" "${sdk[@]}" /Fo"$obj/check.obj" tests/check.c
shell clang-launcher
(
    export NIXSPAN_LIBDIR="$PWD/$sys/lib" NIXSPAN_CLANG=clang PYTHON=python.exe
    export NIXSPAN_RESOURCE_DIR=$(clang -print-resource-dir)
    # Translate source paths and include directories but preserve lld-link options.
    export MSYS2_ARG_CONV_EXCL='-Wl,;/subsystem:;/entry:;/nologo;/dll;/guard:;/noentry;/nodefaultlib;/out:;-D'
    unset NIXSPAN_TOOL_MODULES
    bash tools/cross/bootstrap.sh
)
check_native "$sys/lib/probe.exe"
# Only the lifecycle fixture stages this tool in an unpacked test prefix.
"${cc[@]}" "${platform[@]}" /Fo"$obj/sdk-session.obj" tests/lifecycle/sdk-session.c
link_tool sdk-session "$obj/sdk-session.obj" "$sys/lib/crt0.obj" "$sys/lib/posix.lib" \
    "$sys/lib/libc.lib" "$sys/lib/jump.lib" ntdll.lib libcmt.lib libvcruntime.lib
(
    probe=$(mktemp -d "$out/sdk-test.XXXXXXXX")
    trap 'rm -rf -- "$probe"' EXIT
    cp "$sys/lib/probe.exe" "$probe/"
    result=$(cd "$probe"; ../nsh.exe -c './probe.exe')
    printf '%s\n' "$result"
    [[ $(grep -c '^PASS ' <<< "$result") == 7 ]]
    # Only the test host creates threads. Reuse the SDK object so the
    # concurrency test exercises the same locks and local data callbacks.
    "${cc[@]}" /UNATIVE /Fo"$probe/sync-win.obj" tests/sync-win.c
    "$tools/lld-link.exe" /nologo /subsystem:console /dynamicbase /guard:cf /cetcompat \
        /out:"$probe/sync-test.exe" "$probe/sync-win.obj" "$obj/sync.obj" kernel32.lib ntdll.lib
    "$probe/sync-test.exe"
)
