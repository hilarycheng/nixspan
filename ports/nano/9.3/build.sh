#!/usr/bin/env bash
# GNU nano with native wide ncurses and the bundled GNU option parser.
set -euo pipefail
cd "$(dirname "$0")/../../.."
root=$PWD
out=$root/build/nano
nc=$root/build/ncurses
[[ ! -L $out && -f $NIXSPAN_LIBDIR/probe.exe && -f $nc/ncursesw.lib ]]
mkdir -p "$out"
work=$(mktemp -d "$out/work.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
archive=$root/build/win-tools-src/nano_9.3.orig.tar.xz
echo "a9affc52c9596ee0682bcdd4ceb3c0b235eb221d83d733dfd9b0dff45897cb0d  $archive" | sha256sum -c -
tar xf "$archive" -C "$work" nano-9.3/{COPYING,src,lib}
cd "$work/nano-9.3"
cat >config.h <<'CONF'
#pragma once
#define PACKAGE "nano"
#define PACKAGE_NAME "GNU nano"
#define PACKAGE_STRING "GNU nano 9.3"
#define VERSION "9.3"
#define PACKAGE_VERSION VERSION
#define LOCALEDIR "/usr/share/locale"
#define SYSCONFDIR "/etc"
#define NANO_REG_EXTENDED REG_EXTENDED
#define _GL_CONFIG_H_INCLUDED 1
#define _GL_UNUSED __attribute__((unused))
#define GNULIB_TEXT_DOMAIN "nano"
#define alloca __builtin_alloca
CONF
for cap in DEFINE_KEY GETOPT_H KEY_DEFINED LIMITS_H SET_ESCDELAY SYS_PARAM_H \
        TERMIOS_H TERM_H WAITPID WCHAR_H WCRTOMB WCSLEN WCTOMB WCTYPE_H WCWIDTH WINT_T; do
    echo "#define HAVE_$cap 1" >>config.h
done
for feature in BROWSER COMMENT EXTRA HELP HISTORIES JUSTIFY LINENUMBERS MOUSE MULTIBUFFER \
        OPERATINGDIR TABCOMP UTF8 WORDCOMPLETION WRAPPING; do
    echo "#define ENABLE_$feature 1" >>config.h
done
: >revision.h
sed -e 's/@GUARD_PREFIX@/NIXSPAN/g;s/@PRAGMA_SYSTEM_HEADER@//;s/@PRAGMA_COLUMNS@//;s/@HAVE_GETOPT_H@/0/g' \
    -e '/definition of _GL_ARG_NONNULL/r lib/arg-nonnull.h' lib/getopt.in.h >getopt.h
sed 's/@HAVE_SYS_CDEFS_H@/0/g' lib/getopt-cdefs.in.h >getopt-cdefs.h
cc=$root/tools/cross/nixspan-cc
flags=(-O2 -std=gnu17 -U_MSC_VER -fgnuc-version=4.2.1 -D_GNU_SOURCE -DHAVE_CONFIG_H -DNCURSES_STATIC \
       -I. -Isrc -I"$nc/include" -Ilib)
"$cc" "${flags[@]}" -c lib/getopt{,1}.c src/*.c
NIXSPAN_TOOL_MODULES=1 "$cc" ./*.o "$nc/ncursesw.lib" -o nano.exe
python3 -B "$root/tools/cross/pair.py" --verify nano.exe nano.nx.dll
cp nano.exe nano.nx.dll COPYING "$out/"
