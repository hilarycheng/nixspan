#!/usr/bin/env bash
if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../../tools/quiet-build.sh" "$0" "$@"
fi
# Static database library for the Native man-db commands.
set -euo pipefail
cd "$(dirname "$0")/../../.."
root=$PWD
out=$root/build/gdbm
[[ ! -L $out && -f $NIXSPAN_LIBDIR/probe.exe ]]
mkdir -p "$out"
work=$(mktemp -d "$out/work.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
archive=$root/build/win-tools-src/gdbm_1.26.orig.tar.gz
echo "6a24504a14de4a744103dcb936be976df6fbe88ccff26065e54c1c47946f4a5e  $archive" | sha256sum -c -
tar -xf "$archive" --strip-components=1 -C "$work"
cd "$work"
export CC=$root/tools/cross/nixspan-cc AR=llvm-ar RANLIB=llvm-ranlib NM=llvm-nm
export CFLAGS="-O2 -std=gnu17 -U_MSC_VER -fgnuc-version=4.2.1"
unset CPPFLAGS LIBS LDFLAGS NIXSPAN_TOOL_MODULES
sh configure --prefix=/usr --host=x86_64-unknown-none --build=x86_64-pc-msys \
    --disable-shared --enable-static --disable-dependency-tracking --disable-nls \
    --disable-memory-mapped-io --disable-rpath --without-readline
# The Native worker runs one command on one thread. Its freestanding
# module has no Windows CRT TLS directory for GDBM's errno slot.
make -j"${NUMBER_OF_PROCESSORS:-2}" -C src libgdbm.la CFLAGS="$CFLAGS -D__thread="
cp src/.libs/libgdbm.a "$out/gdbm.lib"
cp src/gdbm.h COPYING "$out/"
