#!/usr/bin/env bash
# The upstream release ships generated parsers and its own GNU regex support.
set -euo pipefail
cd "$(dirname "$0")/../../.."
root=$PWD
out=$root/build/gawk
math=$root/build/libm
port=$root/ports/gawk/5.3.2
[[ ! -L $out && -f $NIXSPAN_LIBDIR/probe.exe && -f $math/m.lib ]]
mkdir -p "$out"
work=$(mktemp -d "$out/work.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
archive=$root/build/win-tools-src/gawk_5.3.2.orig.tar.xz
echo "3b2a95bc6de68e2dc833ce547e366d62001274f8b892c6424f34f70d321cda70  $archive" | sha256sum -c -
tar xf "$archive" -C "$work" --exclude='*/test/*' --exclude='*/doc/*' --exclude='*/extension/*'
cd "$work/gawk-5.3.2"
cat >config.h <<'CONF'
#pragma once
#include <stdbool.h>
#include <float.h>
#include <sys/select.h>
#undef INFINITY
#undef NAN
#define PACKAGE "gawk"
#define PACKAGE_NAME "GNU Awk"
#define PACKAGE_STRING "GNU Awk 5.3.2"
#define VERSION "5.3.2"
#define PACKAGE_VERSION VERSION
#define DEFPATH ".:/usr/share/awk"
#define DEFLIBPATH "/usr/lib/gawk"
#define SHLIBEXT "dll"
#define LOCALEDIR "/usr/share/locale"
#define STDC_HEADERS 1
#define GETGROUPS_T gid_t
#define GETPGRP_VOID 1
#define SIZEOF_VOID_P 8
#define SIZEOF_UNSIGNED_LONG 4
#define SIZEOF_UNSIGNED_INT 4
#define alloca __builtin_alloca
CONF
for cap in ATEXIT CLOCK_GETTIME C_VARARRAYS FCNTL_H FMOD GETGRENT GETGROUPS GETTIMEOFDAY INTMAX_T INTTYPES_H \
        ISBLANK ISWCTYPE ISWLOWER ISWUPPER LC_MESSAGES LOCALE_H LONG_LONG_INT LSTAT MBRLEN MBRTOWC MEMCMP \
        MEMCPY MEMMOVE MEMSET MKSTEMP MKTIME SETENV SETLOCALE SIGPROCMASK SNPRINTF STDBOOL_H STDDEF_H STDINT_H \
        STDIO_H STDLIB_H STRCASECMP STRCHR STRCOLL STRERROR STRFTIME STRINGIZE STRINGS_H STRING_H STRNCASECMP \
        STRSIGNAL STRTOD STRTOUL STRUCT_GROUP_GR_PASSWD STRUCT_PASSWD_PW_PASSWD STRUCT_STAT_ST_BLKSIZE \
        STRUCT_TM_TM_ZONE SYSTEM SYS_IOCTL_H SYS_PARAM_H SYS_SELECT_H SYS_STAT_H SYS_TIME_H SYS_TYPES_H SYS_WAIT_H \
        TERMIOS_H TIMEGM TZSET TMPFILE TM_ZONE TOWLOWER TOWUPPER UINTMAX_T UNISTD_H UNSIGNED_LONG_LONG_INT WAITPID \
        WCHAR_H WCRTOMB WCSCOLL WCTYPE WCTYPE_H WCTYPE_T WINT_T; do
    echo "#define HAVE_$cap 1" >>config.h
done
echo '#include "custom.h"' >>config.h
cc=$root/tools/cross/nixspan-cc
flags=(-O2 -std=gnu17 -U_MSC_VER -fgnuc-version=4.2.1 -D_GNU_SOURCE -DGAWK -DHAVE_CONFIG_H -I. -Isupport -I"$port" -I"$math/include")
"$cc" "${flags[@]}" -c support/{getopt,getopt1,dfa,random,localeinfo,regex}.c support/malloc/dynarray_*.c
"$cc" "${flags[@]}" -c {array,awkgram,builtin,eval,field,floatcomp,gawkmisc,io,main,ext,msg,node,profile,re,replace,version,symbol,debug,cint_array,int_array,mpfr,str_array,command,gawkapi,printf}.c
NIXSPAN_TOOL_MODULES=1 "$cc" ./*.o "$math/m.lib" -o gawk.exe
python3 -B "$root/tools/cross/pair.py" --verify gawk.exe gawk.nx.dll
cp gawk.exe gawk.nx.dll COPYING "$out/"
