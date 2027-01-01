#!/usr/bin/env bash
if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../../tools/quiet-build.sh" "$0" "$@"
fi
# Native pipelines for man-db. Build only the statically linked library.
set -euo pipefail
cd "$(dirname "$0")/../../.."
root=$PWD
out=$root/build/libpipeline
[[ ! -L $out && -f $NIXSPAN_LIBDIR/probe.exe ]]
mkdir -p "$out"
work=$(mktemp -d "$out/work.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
archive=$root/build/win-tools-src/libpipeline_1.5.8.orig.tar.gz
echo "1b1203ca152ccd63983c3f2112f7fe6fa5afd453218ede5153d1b31e11bb8405  $archive" | sha256sum -c -
tar -xf "$archive" --strip-components=1 -C "$work"
cd "$work"
export CC=$root/tools/cross/nixspan-cc AR=llvm-ar RANLIB=llvm-ranlib NM=llvm-nm
export CFLAGS="-O2 -std=gnu17 -U_MSC_VER -fgnuc-version=4.2.1"
unset CPPFLAGS LIBS LDFLAGS NIXSPAN_TOOL_MODULES
# The SDK returns non-empty messages for 0 and unknown error numbers.
export gl_cv_func_strerror_0_works=yes gl_cv_func_working_strerror=yes
sh configure --prefix=/usr --host=x86_64-unknown-none --build=x86_64-pc-msys \
    --disable-shared --enable-static --disable-dependency-tracking --disable-threads
# gnulib sets per-file guards before config.h. Including that header early
# redirects the allocator wrappers back to themselves.
make -j"${NUMBER_OF_PROCESSORS:-2}" -C gl/lib
# The two static libraries must have distinct debug symbols in man-db.
names="-Dinit_debug=nx_pipeline_init_debug -Ddebug_level=nx_pipeline_debug_level -Ddebug=nx_pipeline_debug"
make -j"${NUMBER_OF_PROCESSORS:-2}" -C lib CFLAGS="$CFLAGS $names"
cp lib/.libs/libpipeline.a "$out/pipeline.lib"
cp lib/pipeline.h COPYING "$out/"
