#!/usr/bin/env bash
if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../../tools/quiet-build.sh" "$0" "$@"
fi
# Run after tools/cross/bootstrap.sh. Requires the native OpenSSL archives.
set -euo pipefail
cd "$(dirname "$0")/../../.."
root=$PWD
: "${NIXSPAN_LIBDIR:?set the absolute bootstrapped SDK path}"
mkdir -p build/libcurl
cd build/libcurl
export CC="$root/tools/cross/nixspan-cc" AR=llvm-ar RANLIB=llvm-ranlib
fetch() {
    local file=${1##*/}
    test -f "$file" || curl -q -fsSL --proto '=https' --retry 2 -o "$file" "$1"
    echo "$2  $file" | sha256sum -c -
}
fetch https://curl.se/download/curl-8.24.0.tar.xz \
    fc2186817a3966cc99567da5d7284bcd5ed0538d654a634f666ebeeeebe4b174
out=$PWD
work=$(mktemp -d "$out/work.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
tar xf curl-8.24.0.tar.xz -C "$work"
cd "$work/curl-8.24.0"
mkdir http
cd http
ln -sf "$root/build/openssl/libcrypto.a" crypto.lib
ln -sf "$root/build/openssl/libssl.a" ssl.lib
export CPPFLAGS="-I$root/build/openssl/include -U_MSC_VER -fgnuc-version=4.2.1" CFLAGS="-O1"
export PKG_CONFIG_LIBDIR=/nonexistent
../configure --build=x86_64-linux-gnu --host=x86_64-unknown-none --disable-shared \
    --enable-static --disable-dependency-tracking --without-libpsl --without-zlib \
    --without-brotli --without-zstd --without-libidn2 \
    --without-nghttp2 --without-libssh2 --without-librtmp \
    --disable-socketpair --disable-threaded-resolver --disable-unix-sockets --disable-ftp \
    --disable-tftp --disable-smtp --disable-imap \
    --disable-pop3 --disable-rtsp --disable-telnet \
    --disable-gopher --disable-mqtt --disable-smb \
    --disable-dict --disable-ldap --disable-ldaps \
    --disable-manual --disable-docs --disable-libcurl-option \
    --with-openssl="$root/build/openssl" --with-ca-bundle=/etc/ssl/cacert.pem --without-ca-path
make -C lib -j"${NIXSPAN_JOBS:-4}" libcurl.la
cp -r ../include ../COPYING lib/.libs/libcurl.a "$out/"
