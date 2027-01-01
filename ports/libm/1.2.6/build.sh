#!/usr/bin/env bash
if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../../tools/quiet-build.sh" "$0" "$@"
fi
# Use musl's generic C math routines with the Windows x64 SDK ABI.
set -euo pipefail
cd "$(dirname "$0")/../../.."
root=$PWD
out=$root/build/libm
port=$root/ports/libm/1.2.6
[[ ! -L $out && -f $NIXSPAN_LIBDIR/probe.exe ]]
mkdir -p "$out"
work=$(mktemp -d "$out/work.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
archive=$root/build/win-tools-src/musl_1.2.6.orig.tar.gz
echo "d585fd3b613c66151fc3249e8ed44f77020cb5e6c1e635a616d3f9f82460512a  $archive" | sha256sum -c -
tar xf "$archive" -C "$work" musl-1.2.6/{COPYRIGHT,arch/generic/fp_arch.h,arch/x86_64/bits/fenv.h,include/math.h,include/features.h,src/include/features.h,src/internal/libm.h,src/math}
cd "$work"
src=musl-1.2.6
mkdir -p include/bits
cp "$src"/include/{features,math}.h include/
cp "$port/public/bits/alltypes.h" include/bits/
cc=$root/tools/cross/nixspan-cc
flags=(-std=gnu17 -U_MSC_VER -fgnuc-version=4.2.1 -O2 -ffp-contract=off)
"$cc" "${flags[@]}" -I"$src/src/include" -Iinclude -I"$src/src/internal" -I"$src/arch/generic" -I"$port" -I"$src/arch/x86_64" -c "$src"/src/math/*.c
llvm-ar rcs m.lib ./*.o
"$cc" "${flags[@]}" -Iinclude "$port/check.c" m.lib -o math-test.exe
"$root/build/clang/nsh.exe" -c './math-test.exe'
mkdir -p "$out/include"
cp -R include/. "$out/include/"
cp "$src/COPYRIGHT" m.lib "$out/"
