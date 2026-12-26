#!/usr/bin/env bash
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
tar xf "$archive" -C "$work" musl-1.2.6/{COPYRIGHT,arch/generic/fp_arch.h,arch/x86_64/bits/fenv.h,include/math.h,include/features.h,src/internal/libm.h,src/math}
cd "$work"
src=musl-1.2.6
mkdir -p include/bits internal
cp "$src"/include/{features,math}.h include/
cp "$src"/src/internal/libm.h "$src"/arch/generic/fp_arch.h internal/
cat >include/bits/alltypes.h <<'CONF'
#pragma once
typedef float float_t;
typedef double double_t;
CONF
cp "$src/arch/x86_64/bits/fenv.h" internal/fenv-bits.h
cp "$port/fenv.h" internal/fenv.h
cat >internal/abi.h <<'CONF'
#include <float.h>
#undef NAN
#undef INFINITY
#define hidden
#define weak_alias(sym,name) extern __typeof__(sym) name __attribute__((alias(#sym)))
CONF
echo '#define a_clz_64(n) __builtin_clzll(n)' >internal/atomic.h
echo '#define __BYTE_ORDER __ORDER_LITTLE_ENDIAN__' >internal/endian.h
cc=$root/tools/cross/nixspan-cc
flags=(-std=gnu17 -U_MSC_VER -fgnuc-version=4.2.1 -O2 -ffp-contract=off -Iinclude)
"$cc" "${flags[@]}" -Iinternal -include internal/abi.h -c "$src"/src/math/*.c
llvm-ar rcs m.lib ./*.o
"$cc" "${flags[@]}" "$port/check.c" m.lib -o math-test.exe
"$root/build/clang/nsh.exe" -c './math-test.exe'
mkdir -p "$out/include"
cp -R include/. "$out/include/"
cp "$src/COPYRIGHT" m.lib "$out/"
