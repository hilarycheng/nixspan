#!/usr/bin/env bash
if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../../tools/quiet-build.sh" "$0" "$@"
fi
# GNU nano with native wide ncurses and the bundled GNU option parser.
set -euo pipefail
cd "$(dirname "$0")/../../.."
root=$PWD
port=$root/ports/nano/9.3
out=$root/build/nano
nc=$root/build/ncurses
[[ ! -L $out && -f $NIXSPAN_LIBDIR/probe.exe && -f $nc/ncursesw.lib ]]
mkdir -p "$out"
work=$(mktemp -d "$out/work.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
archive=$root/build/win-tools-src/nano_9.3.orig.tar.xz
echo "a9affc52c9596ee0682bcdd4ceb3c0b235eb221d83d733dfd9b0dff45897cb0d  $archive" | sha256sum -c -
tar xf "$archive" -C "$work" nano-9.3/{COPYING,src,lib}
cd "$work/nano-9.3"
[[ ! -L $out/include ]]
mkdir -p "$out/include"
sed -e 's/@GUARD_PREFIX@/NIXSPAN/g;s/@PRAGMA_SYSTEM_HEADER@//;s/@PRAGMA_COLUMNS@//;s/@HAVE_GETOPT_H@/0/g' \
    -e '/definition of _GL_ARG_NONNULL/r lib/arg-nonnull.h' lib/getopt.in.h >"$out/include/getopt.h"
sed 's/@HAVE_SYS_CDEFS_H@/0/g' lib/getopt-cdefs.in.h >"$out/include/getopt-cdefs.h"
cc=$root/tools/cross/nixspan-cc
flags=(-O2 -std=gnu17 -U_MSC_VER -fgnuc-version=4.2.1 -D_GNU_SOURCE -DHAVE_CONFIG_H -DNCURSES_STATIC \
       -I"$port" -I"$out/include" -I. -Isrc -I"$nc/include" -Ilib)
"$cc" "${flags[@]}" -c lib/getopt{,1}.c src/*.c
NIXSPAN_TOOL_MODULES=1 "$cc" ./*.o "$nc/ncursesw.lib" -o nano.exe
python3 -B "$root/tools/cross/pair.py" --verify nano.exe nano.nx.dll
cp nano.exe nano.nx.dll COPYING "$out/"
