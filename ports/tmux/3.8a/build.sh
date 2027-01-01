#!/usr/bin/env bash
if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../../tools/quiet-build.sh" "$0" "$@"
fi
# Build the release tarball with the SDK, static libevent and wide ncurses.
set -euo pipefail
cd "$(dirname "$0")/../../.."
root=$PWD
port=$root/ports/tmux/3.8a
out=$root/build/tmux
[[ ! -L $out && -f $NIXSPAN_LIBDIR/probe.exe ]]
mkdir -p "$out"
work=$(mktemp -d "$out/work.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
archive=$root/build/win-tools-src/tmux-3.8a.tar.gz
echo "fabf29af2d69e2760f3d07aed912f281907290a25ec4459e31e4b8cff154d0c9  $archive" | sha256sum -c -
tar -xf "$archive" -C "$work"
cd "$work/tmux-3.8a"
export CC="$root/tools/cross/nixspan-cc" AR=llvm-ar RANLIB=llvm-ranlib NM=llvm-nm
export CFLAGS="-O2 -std=gnu17 -U_MSC_VER -fgnuc-version=4.2.1"
export CPPFLAGS="-D_GNU_SOURCE -I$port/include -I$root/build/libevent/include -I$root/build/ncurses/include -I$root/build/libm/include"
export LDFLAGS="-L$root/build/libevent -L$root/build/ncurses -L$root/build/libm"
export LIBS="-lm" YACC="bison -y"
export LIBEVENT_CORE_CFLAGS="-I$root/build/libevent/include" LIBEVENT_CORE_LIBS="-levent_core"
export LIBNCURSESW_CFLAGS="-I$root/build/ncurses/include" LIBNCURSESW_LIBS="-lncursesw"
ac_cv_func_daemon=yes ac_cv_have_decl_daemon=yes ac_cv_search_forkpty="none required" \
    sh configure --build=x86_64-pc-msys --host=x86_64-unknown-none --prefix=/usr --bindir=/bin \
    --sysconfdir=/etc --disable-utf8proc --disable-jemalloc --disable-systemd --disable-utempter \
    --with-TERM=tmux-256color

# Use 64-bit enum values for tmux key codes. Build the bindings without
# redirecting their own SDK calls. Only proc.c needs a tagged socket pair.
flags=($CFLAGS --target=x86_64-windows-itanium -mlong-double-64)
for name in stream service pane; do
    "$CC" "${flags[@]}" -I"$port/include" -I"$root/build/libevent/include" \
        -c "$port/$name.c" -o "nx-$name.o"
done
cat > nx.mk <<'MAKE'
LIBOBJS := $(filter-out %reallocarray.o %daemon.o,$(LIBOBJS))
proc.o: CPPFLAGS += -Dsocketpair=nx_control_pair
tmux_LDADD += nx-stream.o nx-pane.o nx-service.o
MAKE
flags+=(-Disatty=nx_isatty -Dnx_tcgetattr=nx_service_get
    -Dnx_tcsetattr=nx_service_set -Dtcflush=nx_service_flush -Dioctl=nx_service_ioctl
    -Dclose=nx_service_close -Dexecvp=nx_service_execvp -Dexecl=nx_service_execl)
NIXSPAN_TOOL_MODULES=1 make -j"${NUMBER_OF_PROCESSORS:-2}" -f Makefile -f nx.mk \
    CFLAGS="${flags[*]}" EXEEXT=.exe tmux.exe
python.exe -B "$root/tools/cross/pair.py" --verify tmux.exe tmux.nx.dll
cp tmux.exe tmux.nx.dll COPYING tmux.1 example_tmux.conf "$out/"
