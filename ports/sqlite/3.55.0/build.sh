#!/usr/bin/env bash
if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../../tools/quiet-build.sh" "$0" "$@"
fi
# Generate the amalgamation with SQLite's own host tools.
set -euo pipefail
cd "$(dirname "$0")/../../.."
root=$PWD
out=$root/build/sqlite
[[ ! -L $out && -f $NIXSPAN_LIBDIR/probe.exe ]]
mkdir -p "$out"
work=$(mktemp -d "$out/work.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
archive=$root/build/win-tools-src/sqlite3_3.55.0.orig.tar.xz
echo "6d39ea6d031ff37fbc48a1bd3e589f046b745700db0b806b4cf04f2231179f00  $archive" | sha256sum -c -
tar xf "$archive" -C "$work"
cd "$work/sqlite3-3.55.0"
(
    export PATH=/usr/bin:/bin:$PATH CC=/usr/bin/gcc
    unset MSYS2_ARG_CONV_EXCL
    ./configure --disable-tcl
    make -j"${NIXSPAN_JOBS:-2}" sqlite3.c
)

# Use the SDK's Unix VFS. WAL uses the SDK's shared mappings.
# Read database pages through the normal descriptor API.
"$root/tools/cross/nixspan-cc" -U_MSC_VER -fgnuc-version=4.2.1 -O2 \
    -DSQLITE_OS_UNIX=1 -DSQLITE_THREADSAFE=0 -DSQLITE_OMIT_LOAD_EXTENSION \
    -DSQLITE_MAX_MMAP_SIZE=0 -DSQLITE_TEMP_STORE=2 -DSQLITE_ENABLE_COLUMN_METADATA \
    -DSQLITE_ENABLE_FTS5 -DSQLITE_ENABLE_RTREE -DSQLITE_ENABLE_MATH_FUNCTIONS \
    -DHAVE_USLEEP=1 -DHAVE_LOCALTIME_R=1 -I"$root/build/libm/include" \
    -c sqlite3.c -o sqlite3.o
llvm-ar rcs libsqlite3.a sqlite3.o
cp libsqlite3.a sqlite3.h sqlite3ext.h LICENSE.md "$out/"
