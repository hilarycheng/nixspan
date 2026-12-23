# Use the Native linker and PE checks shared by the other utilities.
gnu_prepare()(
    local recipe=ports/coreutils/5.97 archive=build/upstream/coreutils-5.97.tar.gz
    local digest=bdfcb6eb6c5a5bf5653252cda8aeb8f59f186b31ab06902f44f500ca1401367e
    local work src resource unit
    [[ ! -L $archive ]]
    if [[ ! -f $archive ]]; then
        curl -fsSL --proto '=https' --retry 2 --remove-on-error \
            "https://ftp.gnu.org/gnu/coreutils/coreutils-5.97.tar.gz" -o "$archive"
    fi
    echo "$digest  $archive" | sha256sum -c -
    work=$(mktemp -d "$obj/gnu.XXXXXXXX")
    trap 'rm -rf -- "$work"' EXIT
    source tools/host/make-patch.sh
    bsdtar -xf "$archive" -C "$work" coreutils-5.97/{lib,src,COPYING}
    src=$work/coreutils-5.97
    "$work/usr/bin/patch.exe" --batch --forward --fuzz=0 -p1 -d "$src" < "$recipe/noacl.patch"
    "$work/usr/bin/patch.exe" --batch --forward --fuzz=0 -p1 -d "$src" < "$recipe/console.patch"
    cp "$src/lib/getopt_.h" "$work/getopt.h"
    cp "$work/getopt.h" "$obj/getopt.h"
    cp "$src/lib/fts_.h" "$work/fts.h"
    python.exe -B tools/cross/unicode.py > "$work/unicode.inc"
    resource=$("$tools/clang.exe" -print-resource-dir)
    local flags=(/Gy /X /clang:-ffreestanding /clang:-fno-ms-compatibility /U_WIN32 /U_WIN64
        /clang:-fno-short-wchar /DHAVE_CONFIG_H /I"$recipe" /I"$work" /I"$src/lib" /I"$src/src"
        /Iinclude/posix /Iinclude/libc /Iinclude /I"$resource/include" /Iinclude/freestanding)
    local units=(fd-reopen xstrtol open-safer fd-safer dup-safer lstat xstrtoul stpcpy __fpending getopt getopt1
        closeout exitfail version-etc version-etc-fsf quote quotearg error xmalloc xalloc-die
        filemode modechange root-dev-ino xfts fts hash cycle-check userspec umaxtostr xstrtoumax)
    local inputs=("$src/src/chown-core.c")
    for unit in "${units[@]}"; do inputs+=("$src/lib/$unit.c"); done
    "${cc[@]}" "${flags[@]}" /Fo"$work/" "$recipe/compat.c" src/posix/{utf8,checked,signals,process,termios}.c
    "${cc[@]}" "${flags[@]}" /clang:-Wno-error /Fo"$work/" "${inputs[@]}"
    "$tools/llvm-lib.exe" /out:"$obj/gnu.lib" "$work"/*.obj
    for unit in chmod chown stty tty; do
        "${cc[@]}" "${flags[@]}" /clang:-Wno-error /Fo"$obj/$unit.o" "$src/src/$unit.c"
    done
    cp "$src/COPYING" "$native/COPYING.coreutils"
)
