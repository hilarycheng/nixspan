#!/usr/bin/env bash
if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../../tools/quiet-build.sh" "$0" "$@"
fi
set -euo pipefail
cd "$(dirname "$0")/../../.."
root=$PWD
out=$root/build/bzip2
[[ ! -L $out && -f $NIXSPAN_LIBDIR/probe.exe ]]
mkdir -p "$out"
work=$(mktemp -d "$out/work.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
archive=$root/build/win-tools-src/bzip2_1.0.8.orig.tar.gz
echo "ab5a03176ee106d3f0fa90e381da478ddae405918153cca248e682cd0c4a2269  $archive" | sha256sum -c -
tar xf "$archive" -C "$work"
cd "$work/bzip2-1.0.8"
cc=$root/tools/cross/nixspan-cc
flags=(-std=gnu17 -U_MSC_VER -fgnuc-version=4.2.1 -O2 -I. -I"$root/build/libm/include")
"$cc" "${flags[@]}" -c blocksort.c huffman.c crctable.c randtable.c compress.c decompress.c bzlib.c
llvm-ar rcs bz2.lib ./*.o
for prog in bzip2 bzip2recover; do
    NIXSPAN_TOOL_MODULES=1 "$cc" "${flags[@]}" "$prog.c" bz2.lib -o "$prog.exe"
    python3 -B "$root/tools/cross/pair.py" --verify "$prog.exe" "$prog.nx.dll"
    cp "$prog.exe" "$prog.nx.dll" "$out/"
done
for prog in bunzip2 bzcat; do
    for ext in exe nx.dll; do cp "bzip2.$ext" "$out/$prog.$ext"; done
done
cp bz2.lib bzlib.h LICENSE "$out/"
