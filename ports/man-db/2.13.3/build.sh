#!/usr/bin/env bash
if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../../tools/quiet-build.sh" "$0" "$@"
fi
# Native manual database and lookup tools. The console pager runs in the shell.
set -euo pipefail
cd "$(dirname "$0")/../../.."
root=$PWD
out=$root/build/man-db
[[ ! -L $out && ! -L $out/stage && -f $NIXSPAN_LIBDIR/probe.exe ]]
mkdir -p "$out"
work=$(mktemp -d "$out/work.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
archive=$root/build/win-tools-src/man-db_2.13.3.orig.tar.xz
echo "7c10ac705433c740af91264fc29eee471090ead63a408541ab9736284a8c9deb  $archive" | sha256sum -c -
tar -xf "$archive" --strip-components=1 -C "$work"
cd "$work"
pkg=$root/build/win-tools-src/pkgconf-3.0.11-1-x86_64.pkg.tar.zst
echo "7a0ab528bac969e66d65f3a0a510cbc85dad3d8a201b421aab94c485a8eb9022  $pkg" | sha256sum -c -
mkdir host
bsdtar -xf "$pkg" -C host usr/bin
export CC=$root/tools/cross/nixspan-cc AR=llvm-ar RANLIB=llvm-ranlib NM=llvm-nm
export CFLAGS="-O2 -std=gnu17 -U_MSC_VER -fgnuc-version=4.2.1"
unset LIBS NIXSPAN_TOOL_MODULES
# The SDK exposes isblank as an inline function. A linker symbol check misses it.
export ac_cv_func_isblank=yes gl_cv_func_strerror_0_works=yes gl_cv_func_working_strerror=yes
export CPPFLAGS="-I$root/build/gdbm" LDFLAGS="-L$root/build/gdbm"
export libpipeline_CFLAGS="-I$root/build/libpipeline" libpipeline_LIBS="$root/build/libpipeline/pipeline.lib"
# Use the packaged GNU driver directly, without the Unix nroff script.
roff=$root/build/groff/stage
export PATH="$work/host/usr/bin:$roff/ports:$PATH"
export GROFF_BIN_PATH=$(cygpath -aw "$roff/ports") GROFF_FONT_PATH=$(cygpath -aw "$roff/usr/share/groff/font")
export GROFF_TMAC_PATH=$(cygpath -aw "$roff/usr/share/groff/tmac") GROFF_TYPESETTER=utf8
export man_cv_prog_gnu_nroff=yes man_cv_prog_nroff_macro=-mandoc
sh configure --prefix=/usr --bindir=/bin --sbindir=/bin --sysconfdir=/etc \
    --host=x86_64-unknown-none --build=x86_64-pc-msys \
    --disable-shared --enable-static --disable-dependency-tracking --disable-threads --disable-nls --disable-rpath \
    --disable-setuid --disable-cache-owner --disable-cats --disable-manual --disable-automatic-update \
    --with-db=gdbm --with-device=utf8 --with-pager=/bin/less --with-nroff=groff \
    --with-tbl=/bin/tbl --with-pic=/bin/pic --with-eqn=/bin/eqn --with-neqn=/bin/eqn \
    --with-gzip=/bin/gzip --with-systemdsystemunitdir=no --with-systemdtmpfilesdir=no
jobs=${NUMBER_OF_PROCESSORS:-2}
make -j"$jobs" -C man all-am
for dir in gl/lib lib libdb; do
    make -j"$jobs" -C "$dir"
done
programs=(man manpath mandb whatis lexgrog accessdb)
NIXSPAN_TOOL_MODULES=1 make -j"$jobs" -C src pkglibexecdir=/bin \
    "${programs[@]/%/.exe}"
mkdir -p stage/bin stage/usr/share/licenses/man-db stage/usr/share/man/{man1,man5,man8}
for name in "${programs[@]}" apropos; do
    old=$name
    if [[ $name == apropos ]]; then old=whatis; fi
    if [[ $name == man ]]; then name=man-db; fi
    for ext in exe nx.dll; do
        cp "src/$old.$ext" "stage/bin/$name.$ext"
    done
    python3 -B "$root/tools/cross/pair.py" --verify "stage/bin/$name.exe" "stage/bin/$name.nx.dll"
done
cp man/man1/{man,manpath,whatis,apropos,lexgrog}.1 stage/usr/share/man/man1/
cp man/man5/manpath.5 stage/usr/share/man/man5/
cp man/man8/{mandb,accessdb}.8 stage/usr/share/man/man8/
cp COPYING stage/usr/share/licenses/man-db/
for dep in gdbm libpipeline; do
    cp "$root/build/$dep/COPYING" "stage/usr/share/licenses/man-db/$dep"
done
rm -rf -- "$out/stage"
mv stage "$out/stage"
