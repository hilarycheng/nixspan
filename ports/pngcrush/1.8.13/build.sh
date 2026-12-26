#!/usr/bin/env bash
# Use libpng's fixed-point API and the SDK's existing zlib build.
set -euo pipefail
cd "$(dirname "$0")/../../.."
root=$PWD
out=$root/build/pngcrush
arc=$root/build/libarchive
[[ ! -L $out && -f $arc/zlib.lib && -f $NIXSPAN_LIBDIR/probe.exe ]]
mkdir -p "$out"
work=$(mktemp -d "$out/work.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
cd "$root/build/win-tools-src"
echo '3b4eac8c5c69fe0894ad63534acedf6375b420f7038f7fc003346dd352618350  pngcrush_1.8.13.orig.tar.xz' | sha256sum -c -
echo '2540302a1844ad2b2b501977abecfa850f265f97b78f065a712ab4074a89f5b5  libpng1.6_1.6.59.orig.tar.gz' | sha256sum -c -
tar -xf pngcrush_1.8.13.orig.tar.xz -C "$work"
tar -xf libpng1.6_1.6.59.orig.tar.gz -C "$work"
cd "$work"
png=libpng-1.6.59
src=pngcrush-1.8.13-nolib
cc=$root/tools/cross/nixspan-cc
cat >pnglibconf.h <<'CONF'
#include "scripts/pnglibconf.h.prebuilt"
#undef PNG_FLOATING_POINT_SUPPORTED
#undef PNG_FLOATING_ARITHMETIC_SUPPORTED
#define PNG_DISABLE_ADLER32_CHECK_SUPPORTED
#define PNG_INTEL_SSE_OPT 0
CONF
flags=(-std=gnu17 -U_MSC_VER -fgnuc-version=4.2.1 -DPNGCRUSH_USE_CLOCK_GETTIME=1 -O2 -I. -I"$png" -I"$arc/include")
"$cc" "${flags[@]}" -c "$png"/png{,error,get,mem,pread,read,rio,rtran,rutil,set,trans,wio,write,wtran,wutil}.c
llvm-ar rcs png.lib ./*.o
NIXSPAN_TOOL_MODULES=1 "$cc" "${flags[@]}" "$src/pngcrush.c" png.lib "$arc/zlib.lib" -o pngcrush.exe
python3 -B "$root/tools/cross/pair.py" --verify pngcrush.exe pngcrush.nx.dll
cp pngcrush.exe pngcrush.nx.dll "$src/LICENSE" "$out/"
cp "$png/LICENSE" "$out/libpng-LICENSE"
