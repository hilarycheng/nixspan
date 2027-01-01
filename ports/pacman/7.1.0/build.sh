#!/usr/bin/env bash
if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../../tools/quiet-build.sh" "$0" "$@"
fi
# Compile upstream pacman and libalpm with the verified Nixspan POSIX SDK.
set -euo pipefail
cd "$(dirname "$0")/../../.."
root=$PWD
port=$root/ports/pacman/7.1.0
out=$root/build/pacman
arc=$root/build/libarchive
ssl=$root/build/openssl
curl=$root/build/libcurl
gnu=$root/build/clang/obj/utils
[[ ! -L $out && -f $NIXSPAN_LIBDIR/probe.exe && -f $arc/archive.lib ]]
mkdir -p "$out"
work=$(mktemp -d "$out/work.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
source_archive=$root/build/upstream/pacman-package-manager_7.1.0.orig.tar.xz
echo "abed8e61942a78717821c914c5a8675e4bbbfddd0673a72d5d83b114edd14f99  $source_archive" | sha256sum -c -
cd "$work"
tar -xf "$source_archive" pacman-package-manager-7.1.0/{lib/libalpm,src/common,src/pacman,COPYING}
src=$work/pacman-package-manager-7.1.0
cc=$root/tools/cross/nixspan-cc
flags=(-std=gnu17 -U_MSC_VER -fgnuc-version=4.2.1 -O2 -DHAVE_CONFIG_H
    -I"$port" -I"$src/src/pacman" -I"$src/src/common" -I"$src/lib/libalpm" -I"$arc/include" -I"$ssl/include" -I"$curl/include" -I"$gnu")
# The CLI expects the port's feature settings in every translation unit.
# Accept only flags, literal paths, versions and the configured filesystem type.
string='^"[a-zA-Z0-9_./-]+"$'
while IFS='# ' read -r prefix directive name value; do
    [[ -z $prefix ]]
    [[ $directive == pragma && $name == once && -z $value ]] && continue
    [[ $directive == define && $name =~ ^[A-Z_][A-Z_0-9]*$ ]]
    [[ $value == 1 || $value =~ $string || "$name=$value" == 'FSSTATSTYPE=struct statvfs' ]]
    flags+=("-D$name=$value")
done <"$port/config.h"
mkdir lib cli
# Only getopt belongs in this link. The rest of gnulib carries utility-specific
# replacements for functions provided by the full Nixspan SDK.
for part in getopt getopt1; do
    member=$(llvm-ar t "$gnu/gnu.lib" | tr -d '\r' | grep -E "(^|/)$part[.]c[.]obj$")
    llvm-ar p "$gnu/gnu.lib" "$member" >"cli/$part.o"
    [[ -s cli/$part.o ]]
done
(
    cd lib
    units=()
    for f in "$src/lib/libalpm/"*.c; do
        [[ $f == */alpm_list.c ]] || units+=("$f")
    done
    # The MSVC target drops unreferenced inline accessors. Export the
    # standalone list implementation as ordinary external C definitions.
    "$cc" "${flags[@]}" -Dinline= -c "$src/lib/libalpm/alpm_list.c"
    "$cc" "${flags[@]}" -Darchive_read_extract2=nx_extract -c "${units[@]}" "$src/src/common/"*.c
    llvm-ar rcs ../alpm.lib ./*.o
)
(
    cd cli
    files=("$src/src/pacman/"{callback,check,conf,database,deptest,files,package,query,remove,sighandler,sync,upgrade,util}.c)
    "$cc" "${flags[@]}" -Dalpm_trans_commit=nx_commit -c "${files[@]}"
    "$cc" "${flags[@]}" --embed-dir="$root/build/signing" -c "$port/include.c" "$port/prefix.c"
    "$cc" "${flags[@]}" -Dmain=nx_pacman_main -Dneeds_root=nx_requires_privilege \
        -Dparseconfig=nx_parse_config -c "$src/src/pacman/pacman.c"
)
NIXSPAN_TOOL_MODULES=1 "$cc" -o pacman.exe cli/*.o alpm.lib "$arc/archive.lib" "$arc/zlib.lib" \
    "$curl/libcurl.a" "$ssl/libssl.a" "$ssl/libcrypto.a"
"${PYTHON:-python3}" -B "$root/tools/cross/pair.py" --verify pacman.exe pacman.nx.dll
cp alpm.lib pacman.exe pacman.nx.dll "$src/COPYING" "$out/"
