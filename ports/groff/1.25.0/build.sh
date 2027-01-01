#!/usr/bin/env bash
if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../../tools/quiet-build.sh" "$0" "$@"
fi
# Terminal devices and manual-page preprocessors, built on Windows.
set -euo pipefail
root=$PWD
port=$root/ports/groff/1.25.0
out=$root/build/groff
archive=$root/build/win-tools-src/groff_1.25.0.orig.tar.gz
echo "24d103a07eb79e418963bce206c8771b649871f83bda2fd4c2e65529c1c56921  $archive" | sha256sum -c -
[[ ! -L $out && ! -L $out/stage ]]
mkdir -p "$out"
work=$(mktemp -d "$out/work.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
tar -xf "$archive" --strip-components=1 -C "$work"
cd "$work"
unset NIXSPAN_TOOL_MODULES
export LC_ALL=C MSYS2_ARG_CONV_EXCL='-Wl,;-D'
export CC=clang CXX=clang++ AR=llvm-ar RANLIB=llvm-ranlib NM=llvm-nm
export CFLAGS="-O2" CXXFLAGS="-O2 -std=gnu++17" LDFLAGS="-static"
sh configure --prefix=/usr --build=x86_64-pc-msys --host=x86_64-w64-mingw32 \
    --disable-dependency-tracking --without-x --without-uchardet --disable-nls
build=(make -j"${NUMBER_OF_PROCESSORS:-2}" -f Makefile -f "$port/data.mk")
"${build[@]}" nx-headers
clang++ $CXXFLAGS -Isrc/include -Ilib -I. -c "$port/compat.cpp" -o nxcompat.o
clang++ $CXXFLAGS -Isrc/include -Ilib -I. -c "$port/lex.cpp" -o nxlex.o
clang $CFLAGS -Isrc/roff/groff -Wall -Wextra -Werror -c "$port/pipeline.c" -o nxpipeline.o
llvm-ar rcs nxcompat.a nxcompat.o nxlex.o
cp "$root/tools/utf8.manifest" utf8.manifest
echo '1 24 "utf8.manifest"' > utf8.rc
llvm-windres -i utf8.rc -o utf8.o
programs=(groff troff grotty tbl preconv eqn pic soelim)
"${build[@]}" DEFAULT_INCLUDES="-I$port/include -I. -Isrc/include" LIBS="nxcompat.a utf8.o" \
    groff_OBJECTS="src/roff/groff/groff.o nxpipeline.o" "${programs[@]/%/.exe}" \
    NX_DATA="$work/stage/usr/share/groff" nx-data nx-man
mkdir -p stage/ports stage/usr/share/licenses/groff stage/usr/share/man/man1
for name in "${programs[@]}"; do
    llvm-strip -o "stage/ports/$name.exe" "$name.exe"
    cp src/*/"$name/$name.1" stage/usr/share/man/man1/
done
cp COPYING stage/usr/share/licenses/groff/
rm -rf -- "$out/stage"
mv stage "$out/stage"
