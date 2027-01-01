#!/usr/bin/env bash
if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../../tools/quiet-build.sh" "$0" "$@"
fi
# Build both Windows clients without a host runtime or translation DLLs.
set -euo pipefail
cd "$(dirname "$0")/../../.."
root=$PWD
out=$root/build/clang/ports
[[ ! -L $out ]]
mkdir -p "$out"
work=$(mktemp -d "$root/build/dos2unix.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
archive=$root/build/win-tools-src/dos2unix_7.5.7.orig.tar.gz
echo "669ee27120ae71589f638fe3a167d6ea54f8633f5ab1b282551bd7a7c9510dfa  $archive" | sha256sum -c -
tar xf "$archive" -C "$work"
cd "$work/dos2unix-7.5.7"
make -j"${NUMBER_OF_PROCESSORS:-2}" D2U_OS=mingw64 CC=clang ENABLE_NLS= CRT_GLOB_OBJ= \
    CFLAGS_OS= STATIC=1 dos2unix.exe unix2dos.exe
./dos2unix.exe --version
./unix2dos.exe --version
cp --remove-destination dos2unix.exe unix2dos.exe "$out/"
cp --remove-destination COPYING.txt "$out/dos2unix-LICENSE"
