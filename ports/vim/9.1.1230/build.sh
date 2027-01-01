#!/usr/bin/env bash
if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../../tools/quiet-build.sh" "$0" "$@"
fi
# Build the upstream Windows console editor and ship its runtime beside it.
set -euo pipefail
cd "$(dirname "$0")/../../.."
root=$PWD
out=$root/build/clang/ports
[[ ! -L $out ]]
mkdir -p "$out"
work=$(mktemp -d "$root/build/vim.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
archive=$root/build/win-tools-src/vim_9.1.1230.orig.tar.xz
echo "203640cca8fa97603868ef42f34eeb723803ab15fd141b68b1cba54b7993b2bf  $archive" | sha256sum -c -
tar xf "$archive" -C "$work" vim-9.1.1230/{src,runtime}
cd "$work/vim-9.1.1230/src"
make -f Make_ming.mak -j"${NUMBER_OF_PROCESSORS:-2}" CC=clang CXX=clang++ WINDRES=llvm-windres ARCH=x86-64 \
    GUI=no VIMDLL=no HAS_GCC_EH=no FEATURES=HUGE TERMINAL=yes STATIC_STDCPLUS=yes STATIC_WINPTHREAD=yes \
    GETTEXT= ICONV= IME=no vim.exe
llvm-readobj --coff-imports vim.exe | grep "Name:"
./vim.exe --version
cp --remove-destination vim.exe "$out/"
cp --remove-destination ../runtime/doc/uganda.txt "$out/vim-LICENSE"
