#!/usr/bin/env bash
if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../../tools/quiet-build.sh" "$0" "$@"
fi
# Statically link the core poll and select backends into Native tools.
set -euo pipefail
cd "$(dirname "$0")/../../.."
root=$PWD
port=$root/ports/libevent/2.1.13
out=$root/build/libevent
[[ ! -L $out && -f $NIXSPAN_LIBDIR/probe.exe ]]
mkdir -p "$out"
work=$(mktemp -d "$out/core.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
archive=$root/build/win-tools-src/libevent-2.1.13-stable.tar.gz
echo "f7e9383b8c0baa81b687e5b5eecc01beefaf1b19b64151d95ed61647fe7a315c  $archive" | sha256sum -c -
tar -xf "$archive" -C "$work"
cd "$work/libevent-2.1.13-stable"
export CC="$root/tools/cross/nixspan-cc" AR=llvm-ar RANLIB=llvm-ranlib NM=llvm-nm
flags=(-O2 -std=gnu17 -U_MSC_VER -fgnuc-version=4.2.1)
export CFLAGS="${flags[*]}" CPPFLAGS="-D_GNU_SOURCE -I$port"
sh configure --prefix=/usr --build=x86_64-pc-msys --host=x86_64-unknown-none \
    --disable-shared --enable-static --disable-openssl --disable-libevent-regress \
    --disable-thread-support --disable-samples --disable-debug-mode --disable-gcc-warnings \
    --disable-dependency-tracking
make include/event2/event-config.h
objects=(buffer.o bufferevent.o bufferevent_filter.o bufferevent_pair.o bufferevent_ratelim.o
    bufferevent_sock.o event.o evmap.o evthread.o evutil.o evutil_rand.o evutil_time.o listener.o
    log.o select.o poll.o signal.o)
if ! grep -q '^#define HAVE_STRLCPY 1' config.h; then objects+=(strlcpy.o); fi
make -j"${NUMBER_OF_PROCESSORS:-2}" "${objects[@]}"
llvm-ar rcs event_core.lib "${objects[@]}"
"$CC" "${flags[@]}" -Iinclude "$port/probe.c" event_core.lib -o probe.exe
"$NIXSPAN_LIBDIR/../../nsh.exe" -c ./probe.exe
mkdir -p "$out/include/event2"
cp include/*.h "$out/include/"
cp include/event2/*.h "$out/include/event2/"
cp event_core.lib LICENSE "$out/"
