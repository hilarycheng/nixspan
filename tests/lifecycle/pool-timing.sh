if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../tools/quiet-build.sh" "$0" "$@"
fi
set -eu
(
    out=$lab/timing
    obj=$out/obj
    native=$out/bin
    sys=$out/sysroot
    mkdir -p "$obj" "$native" "$sys"/{include,lib} "$out"/{etc,tmp,home}
    cp "$lab/etc/"{fstab,nixspan.conf} "$out/etc/"
    cp "$lab/bin/nixspand.exe" "$native/"
    "${cc[@]}" /UNATIVE /DNX_POOL_CHILD /Isrc /Itests /Fo"$obj/" tests/lifecycle/pool-worker.c src/worker-command.c
    "${host[@]}" /out:"$native/nxworker.exe" "$obj/pool-worker.obj" "$obj/worker-command.obj" kernel32.lib
    "${cc[@]}" /UNATIVE /MD /Isrc /Itests /DNX_LIFE_HOST /DNX_LIFE_PARENT /DNX_LIFE_TRACE /DNX_PROMPT_TIMING \
        /DNX_POOL_HOST /Fo"$obj/timing.obj" tests/lifecycle/pool-timing.c
    "${host[@]}" /out:"$native/compare.exe" "$obj/timing.obj" advapi32.lib bcrypt.lib kernel32.lib ntdll.lib msvcrt.lib
    cc+=(/DNX_LIFE_TRACE /DNX_PROMPT_TIMING /DNX_POOL_CHILD)
    runtime
    "${cc[@]}" "${sdk[@]}" /Fo"$obj/command.obj" tests/lifecycle/pool-command.c
    link_native command "$obj/command.obj"
)
python.exe -B tests/lifecycle/pool-timing.py "$lab"
