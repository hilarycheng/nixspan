#!/usr/bin/env bash
if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../../tools/quiet-build.sh" "$0" "$@"
fi
# Compile ncursesw for the SDK. Only build-time code generators use host headers.
set -euo pipefail
cd "$(dirname "$0")/../../.."
root=$PWD
out=$root/build/ncurses
[[ ! -L $out && -f $NIXSPAN_LIBDIR/probe.exe ]]
mkdir -p "$out"
work=$(mktemp -d "$out/work.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
archive=$root/build/win-tools-src/ncurses_6.6+20260608.orig.tar.gz
echo "3b91eb714ba61b9ebfcfe09cf8e7c1c45cf2e8a6282f5887fb942db514ae93bd  $archive" | sha256sum -c -
tar xf "$archive" -C "$work"
cd "$work/ncurses-6.6-20260608"
export CC="$root/tools/cross/nixspan-cc" AR=llvm-ar RANLIB=llvm-ranlib NM=llvm-nm
export CFLAGS="-O2 -std=gnu17 -U_MSC_VER -fgnuc-version=4.2.1" CPPFLAGS="-D_GNU_SOURCE"
export ac_cv_sizeof_int=4 ac_cv_sizeof_long=4 ac_cv_sizeof_void_p=8
./configure --prefix=/usr --build=x86_64-pc-msys --host=x86_64-unknown-none \
    --without-ada --without-cxx --without-cxx-binding --without-manpages --without-progs --without-tests \
    --without-debug --without-shared --without-profile --with-normal --enable-widec --enable-ext-colors \
    --disable-db-install --disable-home-terminfo --disable-stripping --disable-rpath \
    --with-fallbacks=xterm-256color,xterm,screen,screen-256color,tmux,tmux-256color,vt100,dumb \
    --with-build-cc=gcc --with-build-cflags="-O2 -DNCURSES_STATIC" --with-termlib=no
make -C include -j"${NUMBER_OF_PROCESSORS:-2}"
make -C ncurses -j"${NUMBER_OF_PROCESSORS:-2}" BUILD_CCFLAGS="-O2 -DNCURSES_STATIC"
mkdir "$work/public"
cp include/{curses,ncurses_dll,term,termcap,unctrl}.h "$work/public/"
[[ ! -L $out/include ]]
rm -rf -- "$out/include"
mv "$work/public" "$out/include"
# Publish the same generated header under both standard SDK names.
cp "$out/include/curses.h" "$out/include/ncurses.h"
cmp "$out/include/curses.h" "$out/include/ncurses.h"
cp lib/libncursesw.a "$out/ncursesw.lib"
cp COPYING "$out/"
