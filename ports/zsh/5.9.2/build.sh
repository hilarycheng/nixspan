#!/usr/bin/env bash
if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../../tools/quiet-build.sh" "$0" "$@"
fi
# Build the upstream shell with static modules and its matching completion tree.
set -euo pipefail
cd "$(dirname "$0")/../../.."
root=$PWD
out=$root/build/zsh
[[ ! -L $out && -f $NIXSPAN_LIBDIR/probe.exe ]]
mkdir -p "$out"
work=$(mktemp -d "$out/work.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
archive=$root/build/win-tools-src/zsh_5.9.2.orig.tar.xz
echo "bc6737138e68aba0647b4f776a8e2785c750fb545af6e6a7d6d554e72d1b4c37  $archive" | sha256sum -c -
tar -xf "$archive" -C "$work"
cd "$work/zsh-5.9.2"
export CC="$root/tools/cross/nixspan-cc" AR=llvm-ar RANLIB=llvm-ranlib NM=llvm-nm
export CFLAGS="-O2 -std=gnu17 -U_MSC_VER -fgnuc-version=4.2.1"
export CPPFLAGS="-D_GNU_SOURCE -I$root/build/ncurses/include -I$root/build/libm/include"
export LDFLAGS="-L$root/build/ncurses -L$root/build/libm" LIBS="-lm"
# The SDK exposes a fixed descriptor count. It cannot set Unix resource limits.
# Select the upstream O_EXCL history lock. A /pid-*/host-* symlink points
# outside the mounted namespace. No change to filesystem permissions is needed.
# Keep getpwuid for %n and USERNAME. The SDK supplies a static display identity.
ac_cv_func_getrlimit=no zsh_cv_sys_link=no \
    sh configure --prefix=/usr --bindir=/bin --enable-etcdir=/etc \
    --build=x86_64-pc-msys --host=x86_64-unknown-none --enable-multibyte \
    --disable-dynamic --disable-gdbm --disable-cap --disable-pcre \
    --with-term-lib=ncursesw --disable-zsh-mem
if grep -q "^#define HAVE_LINK 1" config.h; then exit 1; fi
# Select modules through the standard post-configure config.modules file.
sed -i '/^name=zsh\/rlimits /{s/link=static/link=no/; s/load=yes/load=no/;}' config.modules
for mod in stat regex mathfunc system zselect nearcolor zprof param/private; do
    sed -i "\\|^name=zsh/$mod |s/link=no/link=static/" config.modules
    grep -q "^name=zsh/$mod .*link=static" config.modules
done
NIXSPAN_TOOL_MODULES=1 make -j"${NUMBER_OF_PROCESSORS:-2}" -C Src EXEEXT=.exe bin
python3 -B "$root/tools/cross/pair.py" --verify Src/zsh.exe Src/zsh.nx.dll
make install.fns DESTDIR="$work/share"
functions=$work/share/usr/share/zsh/5.9.2/functions
for fn in compinit compaudit _main_complete _git _ls; do test -s "$functions/$fn"; done
[[ ! -L $out/share ]]
rm -rf -- "$out/share"
mv "$work/share/usr/share/zsh" "$out/share"
cp Src/zsh.exe Src/zsh.nx.dll LICENCE config.modules "$out/"
