#!/usr/bin/env bash
if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../../tools/quiet-build.sh" "$0" "$@"
fi
# A terminal Vim for native command pipelines, Git and tmux.
set -euo pipefail
cd "$(dirname "$0")/../../.."
root=$PWD
out=$root/build/vim-native
[[ ! -L $out && -f $NIXSPAN_LIBDIR/probe.exe ]]
mkdir -p "$out"
work=$(mktemp -d "$out/work.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
archive=$root/build/win-tools-src/vim_9.1.1230.orig.tar.xz
echo "203640cca8fa97603868ef42f34eeb723803ab15fd141b68b1cba54b7993b2bf  $archive" | sha256sum -c -
tar xf "$archive" -C "$work" vim-9.1.1230/src
cd "$work/vim-9.1.1230/src"

# Vim saves the compiler and flags in :version. Use paths relative to src.
export PATH="$root/tools/cross:$PATH"
export CC=nixspan-cc AR=llvm-ar RANLIB=llvm-ranlib NM=llvm-nm
export CFLAGS="-O2 -std=gnu17 -U_MSC_VER -fgnuc-version=4.2.1"
# Vim uses _WIN64 for pointer-sized option storage on LLP64. Keep the
# Unix terminal implementation. Console output has ONLCR clear.
export CPPFLAGS="-D_GNU_SOURCE -D_WIN64=1 -D__int64=__INT64_TYPE__ -DNCURSES_STATIC -DONLCR=4"
CPPFLAGS+=" -I../../../../ncurses/include -isystem../../../../libm/include"
export LDFLAGS="-L../../../../ncurses -L../../../../libm" LIBS="-lm"
# The target uses the POSIX console and monotonic SIGEV_THREAD timers.
export vim_cv_uname_output=Nixspan
export vim_cv_stat_ignores_slash=no vim_cv_getcwd_broken=no
sh auto/configure --srcdir=. --prefix=/usr --bindir=/bin --build=x86_64-pc-msys --host=x86_64-unknown-none \
    --enable-gui=no --with-features=normal --without-x --disable-nls --disable-gpm --disable-selinux \
    --disable-canberra --disable-sysmouse --disable-acl --disable-libsodium --disable-netbeans \
    --disable-channel --disable-terminal --disable-xsmp --with-tlib=ncursesw \
    --disable-pythoninterp --disable-python3interp --disable-perlinterp --disable-rubyinterp \
    --disable-luainterp --disable-tclinterp --with-compiledby=Nixspan
for feature in GETTIMEOFDAY CLOCK_GETTIME TIMER_CREATE; do
    grep -qx "#define HAVE_$feature 1" auto/config.h
done
# Let osdef.sh see SDK macros as well as declarations. Clear LINK for lld.
NIXSPAN_TOOL_MODULES=1 make -j"${NUMBER_OF_PROCESSORS:-2}" CClink="env -u LINK nixspan-cc" LINK_AS_NEEDED=yes \
    CFLAGS="$CFLAGS" \
    OSDEF_CFLAGS='$(PRE_DEFS) $(POST_DEFS) -dD' \
    VIMRUNTIMEDIR=/ports/vim91 EXEEXT=.exe vim.exe
python3 -B "$root/tools/cross/pair.py" --verify vim.exe vim.nx.dll
for ext in exe nx.dll; do cp "vim.$ext" "$out/vi.$ext"; done
