if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../tools/quiet-build.sh" "$0" "$@"
fi
set -eu
prefix=lifecycle
if [[ $1 == prompt-paths ]]; then prefix=prompt; fi
lab=$(mktemp -d "build/$prefix.XXXXXXXX")
echo "LAB=$lab"
out=$lab
obj=$out/obj
native=$out/direct
sys=$out/sysroot
sdk=(/I"$sys/include" /Itests)
mkdir -p "$lab/control"/{tmp,home}
mkdir -p "$obj" "$native" "$sys"/{lib,include}
runtime
"${cc[@]}" "${sdk[@]}" /Fo"$obj/empty.obj" tests/lifecycle/empty.c
link_native empty "$obj/empty.obj"
"${cc[@]}" "${platform[@]}" /Fo"$obj/tiny.obj" tests/lifecycle/tiny.c
"${ld[@]}" /out:"$native/tiny.exe" "$obj/tiny.obj" ntdll.lib libcmt.lib libvcruntime.lib
check_native "$native/tiny.exe"
host=("$tools/lld-link.exe" /nologo /wx /incremental:no /dynamicbase /highentropyva /nxcompat
    /guard:cf /cetcompat /subsystem:console /opt:ref /stack:8388608)
"${cc[@]}" /UNATIVE /MD /Fo"$obj/win.obj" tests/lifecycle/empty.c
"${host[@]}" /out:"$native/win.exe" "$obj/win.obj" kernel32.lib msvcrt.lib
"${cc[@]}" /UNATIVE /MD /Gy /Isrc /Itests /DNX_LIFE_HOST /Fo"$obj/driver.obj" tests/lifecycle/driver.c
"${host[@]}" /out:"$native/driver.exe" "$obj/driver.obj" bcrypt.lib advapi32.lib kernel32.lib ntdll.lib msvcrt.lib
stage_native_fish "$lab/control"
native=$lab/control/bin
link_tool nxempty "$obj/empty.obj" "$sys/lib/crt0.obj" "$sys/lib/libc.lib" ntdll.lib libcmt.lib libvcruntime.lib
if [[ $1 == prompt-paths ]]; then
    "${cc[@]}" "${sdk[@]}" /Fo"$obj/path-cost.obj" tests/lifecycle/path-cost.c
    link_tool path-cost "$obj/path-cost.obj" "$sys/lib/crt0.obj" "$sys/lib/libc.lib" ntdll.lib libcmt.lib libvcruntime.lib
elif [[ $1 == lifecycle ]]; then
    source tools/cross/export.sh
fi
echo "READY=$lab"
