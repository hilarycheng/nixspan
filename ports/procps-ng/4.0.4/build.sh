if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../../tools/quiet-build.sh" "$0" "$@"
fi
procps_prepare()(
    if declare -F sdk_component >/dev/null; then sdk_component procps; fi
    local recipe=ports/procps-ng/4.0.4 archive=build/upstream/procps_4.0.4.orig.tar.xz
    local digest=22870d6feb2478adb617ce4f09a787addaf2d260c5a8aa7b17d889a962c5e42e
    local work src resource
    [[ ! -L $archive ]]
    if [[ ! -f $archive ]]; then
        curl -fsSL --proto '=https' --retry 2 --remove-on-error \
            "https://deb.debian.org/debian/pool/main/p/procps/procps_4.0.4.orig.tar.xz" -o "$archive"
    fi
    echo "$digest  $archive" | sha256sum -c -
    source tools/host/stb-sprintf.sh
    work=$(mktemp -d "$obj/procps.XXXXXXXX")
    trap 'rm -rf -- "$work"' EXIT
    bsdtar -xf "$archive" -C "$work" procps-ng-4.0.4/{local,src/ps,src/top,src/pgrep.c,src/free.c,library,COPYING,COPYING.LIB}
    src=$work/procps-ng-4.0.4
    resource=$("$tools/clang.exe" -print-resource-dir)
    local flags=(/Gy /X /clang:-ffreestanding /clang:-fno-ms-compatibility /U_WIN32 /U_WIN64
        /clang:-fno-short-wchar /DHAVE_CONFIG_H /DNUMA_DISABLE /DHAVE_STDIO_EXT_H /I"$recipe" /I"$src/local" /I"$src/library/include"
        /Iinclude/posix /Iinclude/libc /Iinclude /I"$resource/include" /Iinclude/freestanding
        /DNX_NAME=\"ps\" /clang:-Wno-error)
    "${cc[@]}" "${flags[@]}" /Fo"$work/" "$recipe"/{compat,readproc}.c \
        "$src/library"/{pids,numa}.c "$src/local"/{signals,fileutils,strverscmp}.c \
        "$src/src/ps"/{global,help,output,parser,select,signames,sortformat}.c
    "$tools/llvm-lib.exe" /out:"$obj/procps.lib" "$work"/*.obj
    "${cc[@]}" "${flags[@]}" /Fo"$obj/ps.o" "$src/src/ps/display.c"
    local term=$recipe/term
    cp "$fmt" "$work/"
    cp "$obj"/getopt*.h "$work/"
    local cmd unit
    for cmd in pgrep pkill free; do
        unit=pgrep
        if [[ $cmd == free ]]; then unit=free; fi
        "${cc[@]}" "${flags[@]}" /UNX_NAME /DNX_NAME=\"$cmd\" /I"$work" /DNX_SELECTION \
            /Dkill=nx_procps_kill /Fo"$obj/$cmd.o" "$src/src/$unit.c"
        "${cc[@]}" "${flags[@]}" /UNX_NAME /DNX_NAME=\"$cmd\" /Fo"$obj/$cmd-name.obj" "$recipe/compat.c"
    done
    "${cc[@]}" "${flags[@]}" /I"$work" /DNX_SELECTION /Fo"$work/" "$recipe/selection.c" "$src/local/strutils.c"
    "$tools/llvm-lib.exe" /out:"$obj/selection.lib" "$work"/{selection,strutils}.obj
    flags+=(/UNX_NAME /DNX_NAME=\"top\" /I"$term" /I"$work")
    "${cc[@]}" "${flags[@]}" /Fo"$work/" "$recipe/compat.c" "$term"/{console,float}.c
    "${cc[@]}" "${flags[@]}" /DNX_TOP /Fo"$work/" "$src/src/top/top_nls.c"
    "${cc[@]}" "${flags[@]}" /DNX_TOP /Fo"$obj/top.o" "$src/src/top/top.c"
    "$tools/llvm-lib.exe" /out:"$obj/top.lib" "$work"/{compat,console,float,top_nls}.obj
    cp "$src/COPYING" "$native/COPYING.procps"
    cp "$src/COPYING.LIB" "$native/COPYING.LIB.procps"
)
