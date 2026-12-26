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
(
    probe=$(mktemp -d "$out/sdk-test.XXXXXXXX")
    trap 'rm -rf -- "$probe"' EXIT
    cp "$sys/lib/probe.exe" "$probe/"
    result=$(cd "$probe"; ../nsh.exe -c './probe.exe')
    printf '%s\n' "$result"
    [[ $(grep -c '^PASS ' <<< "$result") == 7 ]]
)
