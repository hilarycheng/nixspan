#!/usr/bin/env bash
if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../../tools/quiet-build.sh" "$0" "$@"
fi
# GNU make with either Windows Clang64 or a MinGW-w64 cross toolchain.
set -euo pipefail
repo=$PWD
recipe=$repo/ports/htop/3.5.3
out=$repo/build/clang/ports
mkdir -p "$out"
[[ ! -L $out ]]
work=$(mktemp -d "$repo/build/htop.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
cd "$work"
fetch() {
    if [[ -f $repo/build/upstream/$2 ]]; then
        cp "$repo/build/upstream/$2" "$2"
    else
        curl -q -fsSL --proto '=https' --retry 2 "$1" -o "$2"
    fi
    echo "$3  $2" | sha256sum -c -
    # These documentation links require symlink privileges on Windows.
    tar --exclude='*/CLAUDE.md' --exclude='*/README' -xf "$2"
}
fetch https://github.com/htop-dev/htop/releases/download/3.5.3/htop-3.5.3.tar.xz htop-3.5.3.tar.xz \
    a8b164386494cb85bb255a415a3f5f80afe7a0c4491da5d113b3a0f951087e65
fetch https://codeload.github.com/wmcbrine/PDCurses/tar.gz/refs/tags/3.9 PDCurses-3.9.tar.gz \
    590dbe0f5835f66992df096d3602d0271103f90cf8557a5d124f693c2b40d7ec
T=x86_64-w64-mingw32
host=()
if [[ $(uname -s) == MSYS_NT* ]]; then
    export CC=clang AR=llvm-ar RANLIB=llvm-ranlib
    export ac_cv_type_uid_t=yes
    bin=llvm
    host=(--build=x86_64-pc-msys)
else
    export CC=$T-gcc AR=$T-ar RANLIB=$T-ranlib
    bin=$T
fi
P=$work/PDCurses-3.9
make -C "$P/wincon" -j"${NUMBER_OF_PROCESSORS:-2}" CC="$CC" AR="$AR" pdcurses.a
source_dir=$work/htop-3.5.3
mkdir target
cd target
mkdir -p inc/sys
touch inc/{term,langinfo,pwd,grp}.h inc/sys/{utsname,resource,select,wait}.h
CPPFLAGS="-I$PWD/inc" CURSES_CFLAGS="-I$P" \
    CURSES_LIBS="$P/wincon/pdcurses.a -luser32 -ladvapi32" \
    "$source_dir/configure" "${host[@]}" --host=$T --disable-unicode --disable-hwloc --disable-affinity --disable-dependency-tracking

# Use the release's own object list and platform ABI. Replace the sample
# providers at link time, keeping upstream sources untouched.
echo 'nxobjects: $(htop_OBJECTS)' > platform.mk
# Keep upstream Process.h out of <process.h> lookups on case-insensitive volumes.
includes="-iquote $recipe/include -iquote . -iquote $source_dir"
make -j"${NUMBER_OF_PROCESSORS:-2}" -f Makefile -f platform.mk nxobjects DEFAULT_INCLUDES="$includes" \
    CFLAGS="-O1 -Dwgetch=nx_wgetch"
"$CC" -iquote "$recipe/include" -iquote . -iquote "$source_dir" -Iinc -I"$source_dir/unsupported" -I"$P" -DNDEBUG -O2 \
    -c "$recipe/windows.c" -o windows.o
rename=()
while read -r sym; do
    rename+=(--redefine-sym "$sym=stub_$sym")
done < <($bin-nm windows.o | awk '$2=="T" {print $3}')
for obj in unsupported/{Platform,UnsupportedMachine,UnsupportedProcessTable}.o; do
    $bin-objcopy "${rename[@]}" "$obj"
done
"$CC" -static -s -o htop.exe *.o generic/*.o unsupported/*.o "$P/wincon/pdcurses.a" \
    -luser32 -ladvapi32 -lpsapi -lntdll -lws2_32
cp --remove-destination htop.exe "$out/htop.exe"
cp --remove-destination "$source_dir/COPYING" "$out/htop-LICENSE"
