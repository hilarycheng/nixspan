#!/usr/bin/env bash
if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../../tools/quiet-build.sh" "$0" "$@"
fi
set -euo pipefail
cd "$(dirname "$0")/../../.."
root=$PWD
out=$root/build/rsync
[[ ! -L $out && -f $NIXSPAN_LIBDIR/probe.exe ]]
mkdir -p "$out"
work=$(mktemp -d "$out/work.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
archive=$root/build/win-tools-src/rsync_3.5.2+ds1.orig.tar.xz
echo "a2cc02b428f109d15b0b60d859ae74e2dcbabd23254296df5399714f74cbbdff  $archive" | sha256sum -c -
tar xf "$archive" -C "$work" --exclude='*/md2man' --exclude='*/testsuite/*'
cd "$work/rsync-3.5.2"
cp "$root/build/libarchive/zlib.lib" z.lib
cp "$root/build/popt/popt.lib" "$root/build/libm/m.lib" .
export CC="$root/tools/cross/nixspan-cc" AR=llvm-ar RANLIB=llvm-ranlib NM=llvm-nm
export CFLAGS="-O2 -std=gnu17 -U_MSC_VER -fgnuc-version=4.2.1"
export CPPFLAGS="-I$root/build/popt -I$root/build/libarchive/include -I$root/build/libm/include"
export LDFLAGS="-L." LIBS=m.lib
sh configure.sh --no-create --prefix=/usr --build=x86_64-pc-msys --host=x86_64-unknown-none \
    --disable-debug --disable-md2man --disable-roll-simd --disable-roll-asm --disable-md5-asm \
    --disable-openssl --disable-xxhash --disable-zstd --disable-lz4 --disable-idn \
    --disable-iconv --disable-iconv-open --disable-acl-support --disable-xattr-support \
    --without-included-popt --without-included-zlib --with-rsh=ssh
# The Debian source omits the bundled zlib and popt directories.
sh config.status Makefile config.h lib/dummy shconfig
NIXSPAN_TOOL_MODULES=1 make -j"${NUMBER_OF_PROCESSORS:-2}" EXEEXT=.exe rsync.exe
python3 -B "$root/tools/cross/pair.py" --verify rsync.exe rsync.nx.dll
cp rsync.exe rsync.nx.dll COPYING "$out/"
