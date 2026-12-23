#!/usr/bin/env bash
# Linux/WSL with GNU make and the x86_64 MinGW-w64 cross toolchain.
set -euo pipefail
repo=$PWD
recipe=$repo/ports/htop/3.5.3
out=$repo/build/clang/ports
mkdir -p "$out"
[[ ! -L $out ]]
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
cd "$work"
fetch() {
    curl -q -fsSL --proto '=https' --retry 2 "$1" -o "$2"
    echo "$3  $2" | sha256sum -c -
    tar xf "$2"
}
fetch https://github.com/htop-dev/htop/releases/download/3.5.3/htop-3.5.3.tar.xz h.tar.xz \
    a8b164386494cb85bb255a415a3f5f80afe7a0c4491da5d113b3a0f951087e65
fetch https://codeload.github.com/wmcbrine/PDCurses/tar.gz/refs/tags/3.9 p.tgz \
    590dbe0f5835f66992df096d3602d0271103f90cf8557a5d124f693c2b40d7ec
T=x86_64-w64-mingw32
P=$work/PDCurses-3.9
make -C "$P/wincon" -j2 CC=$T-gcc AR=$T-ar pdcurses.a
cd htop-3.5.3
mkdir -p inc/sys
touch inc/{term,langinfo,pwd,grp}.h inc/sys/{utsname,resource,select,wait}.h
cp "$recipe/compat.h" inc/
CPPFLAGS="-I$PWD/inc" CURSES_CFLAGS="-I$P" \
    CURSES_LIBS="$P/wincon/pdcurses.a -luser32 -ladvapi32" \
    ./configure --host=$T --disable-unicode --disable-hwloc --disable-affinity --disable-dependency-tracking

# Use the release's own object list and platform ABI. Replace the sample
# providers at link time, keeping upstream sources untouched.
echo 'nxobjects: $(htop_OBJECTS)' > platform.mk
make -j2 -f Makefile -f platform.mk nxobjects CFLAGS="-O1 -include $PWD/inc/compat.h"
$T-gcc -I. -Iinc -Iunsupported -I"$P" -include inc/compat.h -DNDEBUG -O2 \
    -c "$recipe/windows.c" -o windows.o
rename=()
while read -r sym; do
    rename+=(--redefine-sym "$sym=stub_$sym")
done < <($T-nm windows.o | awk '$2=="T" {print $3}')
for obj in unsupported/{Platform,UnsupportedMachine,UnsupportedProcessTable}.o; do
    $T-objcopy "${rename[@]}" "$obj"
done
$T-gcc -static -s -o htop.exe *.o generic/*.o unsupported/*.o "$P/wincon/pdcurses.a" \
    -luser32 -ladvapi32 -lpsapi -lntdll -lws2_32
cp --remove-destination htop.exe "$out/htop.exe"
cp --remove-destination COPYING "$out/htop-LICENSE"
