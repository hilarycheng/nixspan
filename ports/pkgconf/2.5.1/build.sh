#!/usr/bin/env bash
# Static CLI and libpkgconf with Unix paths in the mounted Nixspan prefix.
set -euo pipefail
cd "$(dirname "$0")/../../.."
root=$PWD
out=$root/build/pkgconf
[[ ! -L $out && -f $NIXSPAN_LIBDIR/probe.exe ]]
mkdir -p "$out"
work=$(mktemp -d "$out/work.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
archive=$root/build/win-tools-src/pkgconf_2.5.1.orig.tar.xz
echo "cd05c9589b9f86ecf044c10a2269822bc9eb001eced2582cfffd658b0a50c243  $archive" | sha256sum -c -
tar xf "$archive" -C "$work"
cd "$work/pkgconf-2.5.1"
cat >libpkgconf/config.h <<'CONF'
#pragma once
#define HAVE_DECL_PLEDGE 0
#define HAVE_DECL_UNVEIL 0
#define HAVE_DECL_STRNDUP 1
#define HAVE_DECL_STRLCAT 0
#define HAVE_DECL_STRLCPY 0
#define HAVE_DECL_REALLOCARRAY 1
#define HAVE_UNISTD_H 1
#define HAVE_STRINGS_H 1
#define HAVE_SYS_STAT_H 1
#define HAVE_SYS_TYPES_H 1
#define HAVE_STDINT_H 1
#define HAVE_INTTYPES_H 1
#define PACKAGE "pkgconf"
#define PACKAGE_NAME PACKAGE
#define PACKAGE_BUGREPORT "https://github.com/pkgconf/pkgconf/issues/new"
#define PACKAGE_VERSION "2.5.1"
#define VERSION PACKAGE_VERSION
#define PERSONALITY_PATH "/usr/share/pkgconfig/personality.d"
#define PKG_DEFAULT_PATH "/usr/lib/pkgconfig:/usr/share/pkgconfig"
#define SYSTEM_INCLUDEDIR "/usr/include"
#define SYSTEM_LIBDIR "/usr/lib"
CONF
cc=$root/tools/cross/nixspan-cc
flags=(-std=gnu17 -U_MSC_VER -fgnuc-version=4.2.1 -O2 -I. -Ilibpkgconf -Icli)
"$cc" "${flags[@]}" -c libpkgconf/*.c
llvm-ar rcs pkgconf.lib ./*.o
NIXSPAN_TOOL_MODULES=1 "$cc" "${flags[@]}" cli/*.c pkgconf.lib -o pkgconf.exe
python3 -B "$root/tools/cross/pair.py" --verify pkgconf.exe pkgconf.nx.dll
cp pkgconf.exe pkgconf.nx.dll COPYING "$out/"
for ext in exe nx.dll; do cp "pkgconf.$ext" "$out/pkg-config.$ext"; done
