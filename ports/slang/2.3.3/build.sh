#!/usr/bin/env bash
if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../../tools/quiet-build.sh" "$0" "$@"
fi
# Build S-Lang's terminal layer with the SDK and ncurses termcap.
set -euo pipefail
cd "$(dirname "$0")/../../.."
root=$PWD
port=$root/ports/slang/2.3.3
out=$root/build/slang
[[ ! -L $out && -f $NIXSPAN_LIBDIR/probe.exe ]]
mkdir -p "$out"
work=$(mktemp -d "$out/work.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
archive=$root/build/win-tools-src/slang2_2.3.3.orig.tar.xz
echo "d86128b264933ad88c295b3a58127c2f29c8cb68334dd2e6a310b0a36436c64f  $archive" | sha256sum -c -
tar -xf "$archive" --strip-components=1 -C "$work"
cd "$work/src"
export CC=$root/tools/cross/nixspan-cc
export CFLAGS="-O2 -std=gnu17 -U_MSC_VER -fgnuc-version=4.2.1 -D_GNU_SOURCE -I$port -I$root/build/libm/include"
objects=(sldisply.o slsmg.o slutty.o slgetkey.o slsignal.o slutf8.o slwcwidth.o
         slwclut.o slcommon.o slmalloc.o slmisc.o slkeypad.o slkeymap.o
         slerr.o slstring.o slupper.o sllower.o slischar.o slexcept.o)
make -f /dev/null -j"${NUMBER_OF_PROCESSORS:-2}" "${objects[@]}"
llvm-ar rcs slang.lib "${objects[@]}"
cp slang.lib slang.h ../COPYING "$out/"
