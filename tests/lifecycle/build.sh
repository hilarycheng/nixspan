set -eu
lab=$(mktemp -d build/lifecycle.XXXXXXXX)
echo "LAB=$lab"
out=$lab
obj=$out/obj
native=$out/direct
sys=$out/sysroot
for set in control trace; do
    mkdir -p "$out/$set"/{bin,etc,tmp,home}
    printf '# isolated\n' > "$out/$set/etc/fstab"
    printf '[user]\nhome = /home\n' > "$out/$set/etc/nixspan.conf"
done
mkdir -p "$obj" "$native" "$sys"/{lib,include}
runtime
"${cc[@]}" "${sdk[@]}" /Fo"$obj/empty.obj" tests/lifecycle/empty.c
link_native empty "$obj/empty.obj"
cp "$native/empty.exe" "$lab/control/bin/nxempty.exe"
"${cc[@]}" "${platform[@]}" /Fo"$obj/tiny.obj" tests/lifecycle/tiny.c
"${ld[@]}" /out:"$native/tiny.exe" "$obj/tiny.obj" ntdll.lib libcmt.lib libvcruntime.lib
check_native "$native/tiny.exe"
host=("$tools/lld-link.exe" /nologo /wx /incremental:no /dynamicbase /highentropyva /nxcompat
    /guard:cf /cetcompat /subsystem:console /opt:ref /stack:8388608)
"${cc[@]}" /UNATIVE /MD /Fo"$obj/win.obj" tests/lifecycle/empty.c
"${host[@]}" /out:"$native/win.exe" "$obj/win.obj" kernel32.lib msvcrt.lib
"${cc[@]}" /UNATIVE /MD /Gy /Isrc /Itests /DNX_LIFE_HOST /Fo"$obj/driver.obj" tests/lifecycle/driver.c
"${host[@]}" /out:"$native/driver.exe" "$obj/driver.obj" bcrypt.lib advapi32.lib kernel32.lib ntdll.lib msvcrt.lib
for set in control parent trace; do
    extra=()
    target=$set
    file=fish
    if [[ $set == parent ]]; then extra=(/DNX_LIFE_HOST /DNX_LIFE_PARENT); target=control; file=measured; fi
    if [[ $set == trace ]]; then
        extra=(/DNX_LIFE_HOST /DNX_LIFE_PARENT /DNX_LIFE_TRACE)
        if [[ $1 == prompt-timing ]]; then
            extra+=(/DNX_PROMPT_POOL /DNX_PROMPT_TIMING)
            : > "$lab/prompt-timing"
            printf '[performance]\ngit_precreate = 1\n' >> "$lab/trace/etc/nixspan.conf"
            mkdir -p "$lab/trace/interop/git/ucrt64/bin"
            : > "$lab/trace/interop/git/ucrt64/bin/git.exe"
        fi
    fi
    "${cc[@]}" /UNATIVE /MD /Isrc /Itests "${extra[@]}" /Fo"$obj/$set.obj" src/win32-launch.c
    "${host[@]}" /include:main /out:"$lab/$target/bin/$file.exe" build/fish/{fish-shell,pcre2-32}.lib \
        "$obj/$set.obj" bcrypt.lib advapi32.lib kernel32.lib ole32.lib oleaut32.lib \
        legacy_stdio_definitions.lib ntdll.lib userenv.lib ws2_32.lib dbghelp.lib msvcrt.lib
done
cc+=(/DNX_LIFE_TRACE)
if [[ $1 == prompt-timing ]]; then cc+=(/DNX_PROMPT_TIMING); fi
native=$lab/trace/bin
runtime
link_native nxempty "$obj/empty.obj"
if [[ -f build/git/git.exe && ! -L build/git/git.exe && ! -L build/git/git.nx.dll ]]; then
    cp build/git/git.exe "$lab/control/bin/nxgit.exe"
    cp build/git/git.nx.dll "$lab/control/bin/nxgit.nx.dll"
fi
source tools/cross/export.sh
echo "READY=$lab"
