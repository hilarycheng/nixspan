#!/usr/bin/env bash
if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../../tools/quiet-build.sh" "$0" "$@"
fi
# Keep the socket profile separate from consumers using only memory BIOs.
set -euo pipefail
cd "$(dirname "$0")/../../.."
root=$PWD
: "${NIXSPAN_LIBDIR:?set the absolute bootstrapped SDK path}"
flags="-O2 -DNO_SYSLOG -U_MSC_VER -fgnuc-version=4.2.1"
case ${1:-memory} in
    memory)
        options=(no-threads no-sock no-posix-io)
        out=$root/build/openssl
        ;;
    socket)
        options=(threads no-thread-pool no-quic)
        flags="-I$root/include/sync $flags"
        out=$root/build/openssl-socket
        ;;
    *) echo "Unknown OpenSSL profile" >&2; exit 2 ;;
esac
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
perl Configure linux-generic32 no-shared "${options[@]}" no-asm no-tests no-module \
    no-engine no-legacy no-apps no-docs no-dso no-async no-ui-console \
    no-dgram no-secure-memory no-afalgeng no-comp no-filenames \
    --prefix=/usr --openssldir=/etc/ssl --with-rand-seed=devrandom
make -j"${NIXSPAN_JOBS:-4}" LIB_CFLAGS="$flags" build_libs
"$CC" $flags -Iinclude -c "$root/tests/ssl-probe.c" -o ssl-probe.o
"$CC" ssl-probe.o libssl.a libcrypto.a -o ssl-probe.exe
mkdir -p "$out/include"
cp -r include/openssl "$out/include/"
cp libssl.a libcrypto.a LICENSE.txt ssl-probe.exe "$out/"
