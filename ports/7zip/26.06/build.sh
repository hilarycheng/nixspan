#!/usr/bin/env bash
if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../../tools/quiet-build.sh" "$0" "$@"
fi
# Standalone 7-Zip console binary. This source distribution omits the RAR decoder.
set -euo pipefail
cd "$(dirname "$0")/../../.."
root=$PWD
out=$root/build/clang/ports
[[ ! -L $out ]]
mkdir -p "$out"
work=$(mktemp -d "$root/build/sevenzip.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
archive=$root/build/win-tools-src/7zip_26.06+dfsg.orig.tar.xz
echo "a7840bea960366d153359863732dc216b518f223c0d0e666921be726e9996e7c  $archive" | sha256sum -c -
tar xf "$archive" -C "$work"
src=$work/ip7z-7zip-d3296e3
cd "$src/CPP/7zip/Bundles/Alone2"
make -f makefile.gcc -j"${NUMBER_OF_PROCESSORS:-2}" O=out CC=clang CXX=clang++ \
    RC=llvm-windres IS_X64=1 IS_MINGW=1 DISABLE_RAR=1 CFLAGS_WARN_WALL=-Wall LDFLAGS_STATIC_3=-static
./out/7zz.exe i
cp --remove-destination out/7zz.exe "$out/7z.exe"
cp --remove-destination "$src/DOC/License.txt" "$out/7zip-LICENSE"
cp --remove-destination "$src/DOC/copying.txt" "$out/7zip-COPYING"
