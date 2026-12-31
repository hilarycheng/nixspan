# Source after the Native SDK and Fish archive have been built.
utility_shells()(
    local obj=$out/obj/utility-shells native=$out/utility-shells
    mkdir -p "$obj" "$native"
    "${cc[@]}" /UNATIVE /Isrc /DNX_POOL_CLIENT /Fo"$obj/" /DNIXSPAN_CLIENTS src/bash-console.c src/win32-launch.c src/core/client-host.c
    "${cc[@]}" /UNATIVE /Isrc /DNX_POOL_CLIENT /Fo"$obj/fish-pipe.obj" "$@" src/daemon/transport.c
    "${cc[@]}" /UNATIVE /Isrc /DNX_POOL_CLIENT /DNX_NATIVE_FISH /DNIXSPAN_CLIENTS /Fo"$obj/fish-console.obj" src/bash-console.c
    local shell
    for shell in bash fish; do
        "$tools/lld-link.exe" /nologo /wx /incremental:no /dynamicbase /highentropyva /nxcompat \
            /guard:cf /cetcompat /subsystem:console /threads:1 /manifest:embed /manifestinput:tools/utf8.manifest \
            /out:"$native/$shell.exe" "$obj/client-host.obj" "$obj/$shell-console.obj" "$obj/win32-launch.obj" "$obj/fish-pipe.obj" \
            advapi32.lib bcrypt.lib ntdll.lib kernel32.lib libcmt.lib
    done
)

# Validate the exact ABI and std archives supplied by the MINI Fish build.
fish_sdk()(
    local abi=build/fish/native/probes
    python.exe -B tools/packages/rules.py fish-inputs
    source tests/rust-abi/windows.sh
    source tests/rust-abi/std/windows.sh
)

# Pair an interpreter with its Win32 launcher. Native sessions enter the
# same module through nxworker. Never install another executable for it.
shell_module()(
    local name=$1
    shift
    [[ $name == bash || $name == fish ]]
    local module=$native/$name.nx.dll
    if [[ $# == 1 && $1 == *.nx.dll ]]; then
        cp -- "$1" "$module"
    else
        "${ld[@]/\/entry:entry/\/dll}" /noentry /noimplib /export:nx_tool_v1 \
            /map:"$obj/$name.map" /out:"$module" "$@" \
            "$sys/lib/crt0.obj" "$sys/lib/libc.lib" ntdll.lib libcmt.lib libvcruntime.lib
    fi
    check_native "$module"
    python.exe -B tools/cross/pair.py "$native/$name.exe" "$module"
    python.exe -B tools/cross/pair.py --verify "$native/$name.exe" "$module"
)

fish_module()(
    local obj=$out/obj/utility-shells native=$out/utility-shells
    local inputs=build/fish/native
    python.exe -B tools/packages/rules.py fish-inputs
    "${cc[@]}" "${platform[@]}" /Fo"$obj/rust-unwind.obj" src/rust/unwind.c
    shell_module fish /opt:ref "$obj/rust-unwind.obj" "$inputs/main.obj" "$inputs/fish.lib" \
        "$inputs/probes/x86_64-pc-windows-msvc/libcompiler_builtins.rlib" build/libm/m.lib "$sys/lib/posix.lib" "$sys/lib/jump.lib"
)
