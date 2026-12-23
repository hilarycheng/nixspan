# Source after the Native SDK and Fish archive have been built.
utility_shells()(
    local obj=$out/obj/utility-shells native=$out/utility-shells
    mkdir -p "$obj" "$native"
    "${cc[@]}" /UNATIVE /MD /Isrc /DNX_POOL_CLIENT /Fo"$obj/" /DNIXSPAN_CLIENTS src/bash-console.c src/win32-launch.c src/core/client-host.c
    "${cc[@]}" /UNATIVE /MD /Isrc /DNX_POOL_CLIENT /Fo"$obj/fish-pipe.obj" src/daemon/transport.c
    "$tools/lld-link.exe" /nologo /wx /incremental:no /dynamicbase /highentropyva /nxcompat \
        /guard:cf /cetcompat /subsystem:console /threads:1 /manifest:embed /manifestinput:tools/utf8.manifest \
        /out:"$native/bash.exe" "$obj/client-host.obj" "$obj/bash-console.obj" "$obj/win32-launch.obj" "$obj/fish-pipe.obj" \
        advapi32.lib bcrypt.lib ntdll.lib kernel32.lib msvcrt.lib
    [[ -f build/fish/fish-shell.lib && -f build/fish/pcre2-32.lib ]] || return 0
    "${cc[@]}" /UNATIVE /MD /Isrc /DNX_POOL_CLIENT /DNX_PROMPT_POOL /DNIXSPAN_CLIENTS \
        /Fo"$obj/fish-pool.obj" src/win32-launch.c
    "$tools/lld-link.exe" /nologo /wx /incremental:no /dynamicbase /highentropyva /nxcompat \
        /guard:cf /cetcompat /subsystem:console /stack:8388608 /threads:1 /include:main /out:"$native/fish-pool.exe" \
        build/fish/{fish-shell,pcre2-32}.lib "$obj/fish-pool.obj" "$obj/client-host.obj" "$obj/fish-pipe.obj" bcrypt.lib advapi32.lib \
        kernel32.lib ole32.lib oleaut32.lib legacy_stdio_definitions.lib ntdll.lib userenv.lib \
        ws2_32.lib dbghelp.lib msvcrt.lib
)
