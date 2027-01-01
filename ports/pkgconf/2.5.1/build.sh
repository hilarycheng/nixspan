#!/usr/bin/env bash
if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../../tools/quiet-build.sh" "$0" "$@"
fi
# Static CLI and libpkgconf with Unix paths in the mounted Nixspan prefix.
set -euo pipefail
cd "$(dirname "$0")/../../.."
root=$PWD
port=$root/ports/pkgconf/2.5.1
out=$root/build/pkgconf
[[ ! -L $out && -f $NIXSPAN_LIBDIR/probe.exe ]]
mkdir -p "$out"
work=$(mktemp -d "$out/work.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
archive=$root/build/win-tools-src/pkgconf_2.5.1.orig.tar.xz
echo "cd05c9589b9f86ecf044c10a2269822bc9eb001eced2582cfffd658b0a50c243  $archive" | sha256sum -c -
tar xf "$archive" -C "$work"
cd "$work/pkgconf-2.5.1"
cc=$root/tools/cross/nixspan-cc
flags=(-std=gnu17 -U_MSC_VER -fgnuc-version=4.2.1 -O2 -I"$port" -I"$port/libpkgconf" -I. -Ilibpkgconf -Icli)
"$cc" "${flags[@]}" -c libpkgconf/*.c
llvm-ar rcs pkgconf.lib ./*.o
NIXSPAN_TOOL_MODULES=1 "$cc" "${flags[@]}" cli/*.c pkgconf.lib -o pkgconf.exe
python3 -B "$root/tools/cross/pair.py" --verify pkgconf.exe pkgconf.nx.dll
cp pkgconf.exe pkgconf.nx.dll COPYING "$out/"
for ext in exe nx.dll; do cp "pkgconf.$ext" "$out/pkg-config.$ext"; done
