#!/usr/bin/env bash
# Build standalone Windows clients with Clang64 or a MinGW cross compiler.
set -euo pipefail
root=$PWD
out=$root/build/clang/ports
[[ ! -L $out ]]
mkdir -p "$out"
work=$(mktemp -d "$root/build/downloads.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
cd "$work"

fetch() {
    local file=${1##*/} cache
    for cache in upstream openssl libcurl; do
        if [[ -f $root/build/$cache/$file ]]; then
            cp "$root/build/$cache/$file" "$file"
            break
        fi
    done
    [[ -f $file ]] || curl -q -fsSL --proto '=https' --retry 2 -o "$file" "$1"
    echo "$2  $file" | sha256sum -c -
}
fetch https://github.com/openssl/openssl/releases/download/openssl-3.6.3/openssl-3.6.3.tar.gz \
    243a86649cf6f23eeb6a2ff2456e09e5d77dd9018a54d3d96b0c6bdd6ba6c7f1
fetch https://ftp.gnu.org/gnu/wget/wget-1.25.0.tar.gz \
    766e48423e79359ea31e41db9e5c289675947a7fcf2efdcedb726ac9d0da3784
fetch https://curl.se/download/curl-8.24.0.tar.xz \
    fc2186817a3966cc99567da5d7284bcd5ed0538d654a634f666ebeeeebe4b174
fetch https://curl.se/ca/cacert-2026-12-03.pem \
    e356a5219f234da64b8589947e3a6f1ed9fc0906358c8d354d804bf3c0ff2f12
for file in *.tar.*; do tar xf "$file"; done
prefix=x86_64-w64-mingw32-
host_flags=()
if [[ $(uname -s) == MSYS_NT* ]]; then
    prefix=
    export CC=clang CXX=clang++ AR=llvm-ar NM=llvm-nm RANLIB=llvm-ranlib
    export WINDRES=llvm-windres RC=llvm-windres STRIP=llvm-strip OBJDUMP=llvm-objdump
    host_flags=(--build=x86_64-pc-msys)
fi
(
    cd openssl-3.6.3
    perl Configure mingw64 --cross-compile-prefix="$prefix" \
        no-shared no-tests no-module no-engine no-legacy no-apps no-docs \
        --prefix='C:/nixspan' --openssldir='C:/nixspan/ssl'
    make -j"${NUMBER_OF_PROCESSORS:-2}" build_libs
)
export PREFIX="$PWD/openssl-3.6.3" PKG_CONFIG_LIBDIR=/dev/null
export CPPFLAGS="-I$PREFIX/include" LDFLAGS="-static -L$PREFIX" LIBS="-lcrypt32 -lws2_32 -lbcrypt -ladvapi32 -luser32 -lgdi32"
export OPENSSL_CFLAGS="$CPPFLAGS" OPENSSL_LIBS="-lssl -lcrypto $LIBS" HOST=x86_64-w64-mingw32

mkdir wgetbuild curlbuild
(
    cd wgetbuild
    ../wget-1.25.0/configure "${host_flags[@]}" --host=$HOST --without-libpsl --disable-nls --disable-iri \
        --without-zlib --without-libiconv-prefix \
        --disable-rpath --with-ssl=openssl --without-metalink \
        --disable-dependency-tracking
    if [[ -z $prefix ]]; then
        # UCRT declares __daylight() before exposing the daylight variable.
        # Apply gnulib's alias after that declaration. Use its nanosleep
        # implementation instead of the inline Winpthreads wrapper.
        # Only include the UCRT header here. gnulib's generated time.h
        # imports its stdio.h too early for the orig_fopen declaration.
        cat >wget-time.h <<CONF
#include "$(cygpath -am .)/src/config.h"
#undef __daylight
#include "$(cygpath -am "$(dirname "$(command -v clang)")/../include/time.h")"
#define __daylight daylight
#define nanosleep nx_wget_nanosleep
int nanosleep(const struct timespec *, struct timespec *);
CONF
        make -j"${NUMBER_OF_PROCESSORS:-2}" CPPFLAGS="$CPPFLAGS -include $(cygpath -am wget-time.h)"
    else
        make -j"${NUMBER_OF_PROCESSORS:-2}"
    fi
)
(
    cd curlbuild
    ../curl-8.24.0/configure "${host_flags[@]}" --host=$HOST --disable-shared --enable-static --without-libpsl \
        --without-zlib --without-brotli --without-zstd --without-libidn2 --without-libssh2 \
        --without-nghttp2 --with-openssl --disable-ldap --disable-ldaps --disable-dependency-tracking \
        --without-ca-path --without-ca-bundle --disable-ca-search --disable-ca-native
    make -C lib -j"${NUMBER_OF_PROCESSORS:-2}"
    make -C src -j"${NUMBER_OF_PROCESSORS:-2}" LIBS=-liphlpapi curl.exe
)
for name in wget curl; do
    "${STRIP:-$HOST-strip}" -o "$name.exe" "${name}build/src/$name.exe"
    if [[ -z $prefix ]]; then
        # A cold launch can take several seconds on a loaded Windows VM.
        # Bound each run separately and verify the binary we actually built.
        echo "Checking $name.exe"
        timeout 45 "./$name.exe" --version > "$name.version"
        case $name in
            wget) grep -F 'GNU Wget 1.25.0 ' "$name.version" ;;
            curl) grep -F 'curl 8.24.0 ' "$name.version" ;;
        esac
    fi
    "${OBJDUMP:-$HOST-objdump}" -p "$name.exe" | awk '/DLL Name:/ {
        count++; if (tolower($3) ~ /(libcrypto|libssl|libcurl|msys-|cygwin|libgcc|libwinpthread)/) bad=1
    } END {exit !count || bad}'
done
cp wget-1.25.0/COPYING wget-LICENSE
cp curl-8.24.0/COPYING curl-LICENSE
cp openssl-3.6.3/LICENSE.txt openssl-LICENSE
cp cacert-2026-12-03.pem cacert.pem
cp --remove-destination wget.exe curl.exe cacert.pem *-LICENSE "$out/"
