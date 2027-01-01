if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../tools/quiet-build.sh" "$0" "$@"
fi
set -eu
lab=$(mktemp -d build/pool.XXXXXXXX)
echo "LAB=$lab"
out=$lab
obj=$lab/obj
sys=$lab/sysroot
native=$lab/bin
mkdir -p "$obj" "$sys"/{lib,include} "$native" "$lab"/{etc,home,tmp}
printf '[user]\nhome = /home\n' > "$lab/etc/nixspan.conf"
: > "$lab/etc/fstab"
source tools/session-rust.sh
cp "$lab/target/release/nixspand.exe" "$native/"
runtime
"${cc[@]}" "${sdk[@]}" /Fo"$obj/command.obj" tests/lifecycle/pool-command.c
link_native command "$obj/command.obj"
host=("$tools/lld-link.exe" /nologo /wx /incremental:no /dynamicbase /highentropyva /nxcompat
      /guard:cf /cetcompat /subsystem:console /opt:ref /threads:1)
"${cc[@]}" /UNATIVE /Isrc /Fo"$obj/" src/worker.c src/worker-command.c
"${host[@]}" /out:"$native/nxworker.exe" "$obj/worker.obj" "$obj/worker-command.obj" kernel32.lib
"${cc[@]}" /UNATIVE /MD /Isrc /Fo"$obj/" src/core/worker-pool.c src/core/session-daemon.c src/win32-launch.c tests/lifecycle/pool-win.c
"${host[@]}" /out:"$native/compare.exe" "$obj/pool-win.obj" "$obj/win32-launch.obj" \
    advapi32.lib bcrypt.lib kernel32.lib psapi.lib ntdll.lib msvcrt.lib
if [[ $1 == pool-timing ]]; then
    source tests/lifecycle/pool-timing.sh
    exit 0
fi
mkdir "$lab/stall"
"${cc[@]}" /UNATIVE /Fo"$obj/stall.obj" tests/lifecycle/pool-stall.c
"${host[@]}" /out:"$lab/stall/nxworker.exe" "$obj/worker.obj" "$obj/stall.obj" kernel32.lib
cp "$native/nixspand.exe" "$native/compare.exe" "$lab/stall/"
python.exe -B tests/lifecycle/pool.py "$lab"
