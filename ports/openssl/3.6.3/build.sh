#!/usr/bin/env bash
# Run after tools/cross/bootstrap.sh. Use memory BIOs with SDK descriptors.
set -euo pipefail
cd "$(dirname "$0")/../../.."
root=$PWD
: "${NIXSPAN_LIBDIR:?set the absolute bootstrapped SDK path}"
mkdir -p build/openssl
cd build/openssl
export CC="$root/tools/cross/nixspan-cc" AR=llvm-ar RANLIB=llvm-ranlib
fetch() {
    local file=${1##*/}
    test -f "$file" || curl -q -fsSL --proto '=https' --retry 2 -o "$file" "$1"
    echo "$2  $file" | sha256sum -c -
}
fetch https://github.com/openssl/openssl/releases/download/openssl-3.6.3/openssl-3.6.3.tar.gz \
    243a86649cf6f23eeb6a2ff2456e09e5d77dd9018a54d3d96b0c6bdd6ba6c7f1

work=$(mktemp -d "$PWD/work.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
tar xf openssl-3.6.3.tar.gz -C "$work"
cd "$work/openssl-3.6.3"
perl Configure linux-generic32 no-shared no-threads no-asm no-tests no-module \
    no-engine no-legacy no-apps no-docs no-dso no-async no-ui-console no-sock \
    no-dgram no-posix-io no-secure-memory no-afalgeng no-comp no-filenames \
    --prefix=/usr --openssldir=/etc/ssl --with-rand-seed=devrandom
make -j4 LIB_CFLAGS="-O2 -DNO_SYSLOG -include poll.h -U_MSC_VER -fgnuc-version=4.2.1" build_libs
"$CC" -U_MSC_VER -fgnuc-version=4.2.1 -Iinclude -O2 -c "$root/tests/ssl-probe.c" -o ssl-probe.o
"$CC" ssl-probe.o libssl.a libcrypto.a -o ssl-probe.exe
out=$root/build/openssl
mkdir -p "$out/include"
cp -r include/openssl "$out/include/"
cp libssl.a libcrypto.a LICENSE.txt ssl-probe.exe "$out/"
