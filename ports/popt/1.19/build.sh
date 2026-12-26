#!/usr/bin/env bash
# Build libpopt for Native command-line clients.
set -euo pipefail
cd "$(dirname "$0")/../../.."
root=$PWD
out=$root/build/popt
[[ ! -L $out && -f $NIXSPAN_LIBDIR/probe.exe ]]
mkdir -p "$out"
work=$(mktemp -d "$out/work.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
archive=$root/build/win-tools-src/popt_1.19+dfsg.orig.tar.xz
echo "4cd0cd2963d0c4078f65949599d97135c15ee6c09cf3a36a9a1b2753025bb06b  $archive" | sha256sum -c -
tar xf "$archive" -C "$work"
cd "$work/popt-1.19"
cat >config.h <<'CONF'
#pragma once
#define PACKAGE "popt"
#define HAVE_FNMATCH_H 1
#define HAVE_LANGINFO_H 1
#define HAVE_SRANDOM 1
#define HAVE_STDALIGN_H 1
#define HAVE_STPCPY 1
#define HAVE_STRERROR 1
#define POPT_SYSCONFDIR "/etc"
#define alloca __builtin_alloca
CONF
cc=$root/tools/cross/nixspan-cc
"$cc" -O2 -std=gnu17 -U_MSC_VER -fgnuc-version=4.2.1 -D_GNU_SOURCE -DHAVE_CONFIG_H \
    -I. -Isrc -I"$root/build/libm/include" -c src/{popt,poptparse,poptconfig,popthelp,poptint}.c
llvm-ar rcs popt.lib ./*.o
cp popt.lib COPYING src/popt.h "$out/"
