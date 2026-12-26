#!/usr/bin/env bash
# GNU Make with its POSIX job launcher and archive support.
set -euo pipefail
cd "$(dirname "$0")/../../.."
root=$PWD
port=$root/ports/make/4.4.1
out=$root/build/make
[[ ! -L $out && -f $NIXSPAN_LIBDIR/probe.exe ]]
mkdir -p "$out"
work=$(mktemp -d "$out/work.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
archive=$root/build/win-tools-src/make-dfsg_4.4.1.orig.tar.xz
echo "3b16b00ea1079af9f8096bbc71ff7cc00c249fc6a862003da3c42308a0adb0fe  $archive" | sha256sum -c -
tar -xf "$archive" -C "$work" make-4.4.1/{COPYING,src,lib}
cd "$work/make-4.4.1"
cp lib/glob.in.h glob.h
cat >config.h <<'CONF'
#pragma once
#include "src/mkconfig.h"
#define MK_CONFIGURE 1
#define POSIX 1
#define NO_OUTPUT_SYNC 1
#define STDC_HEADERS 1
#define VERSION PACKAGE_VERSION
#define MAKE_HOST "x86_64-nixspan"
#define MAKE_CXX "c++"
#define SCCS_GET "get"
#define LOCALEDIR "/usr/share/locale"
#define LIBDIR "/usr/lib"
#define INCLUDEDIR "/usr/include"
#define PATH_SEPARATOR_CHAR ':'
#define FILE_TIMESTAMP_HI_RES 1
#define ST_MTIM_NSEC st_mtim.tv_nsec
#define alloca __builtin_alloca
#define vfork fork
CONF
# GNU glob allocates short dirents with d_name at the end. Our ABI keeps
# d_type after d_name. Use glob's stat fallback. Use bounded parallel slots
# without the pipe jobserver, which requires asynchronous SIGCHLD.
for cap in ALLOCA ATEXIT CASE_INSENSITIVE_FS CLOCK_GETTIME DIRENT_H DUP DUP2 FCNTL_H FDOPEN FORK GETCWD \
        GETGROUPS GETHOSTNAME GETTIMEOFDAY INTMAX_T INTTYPES_H ISATTY LIMITS_H LOCALE_H LONG_LONG_INT \
        LSTAT SA_RESTART MEMPCPY MKSTEMP REALPATH SETVBUF SIGACTION SIG_ATOMIC_T STDBOOL_H STDINT_H STDIO_H STDLIB_H STPCPY \
        STRCASECMP STRCOLL STRDUP STRERROR STRINGS_H STRING_H STRNCASECMP STRNDUP STRSIGNAL STRTOLL \
        SYS_SELECT_H SYS_STAT_H SYS_TIME_H SYS_TYPES_H SYS_WAIT_H TTYNAME \
        UINTMAX_T UMASK UNISTD_H UNSIGNED_LONG_LONG_INT WAITPID WCHAR_H WORKING_FORK; do
    echo "#define HAVE_$cap 1" >>config.h
done
cc=$root/tools/cross/nixspan-cc
flags=(-O2 -std=c17 -U_MSC_VER -fgnuc-version=4.2.1 -D_GNU_SOURCE -DHAVE_CONFIG_H -I. -Isrc -Ilib -I"$port")
"$cc" "${flags[@]}" -c lib/glob.c lib/getloadavg.c src/{ar,arscan,commands,default,dir,expand,file,function,getopt,getopt1,guile,hash,implicit,job,load,loadapi,misc,output,posixos,read,remake,remote-stub,rule,shuffle,signame,strcache,variable,version,vpath}.c
"$cc" "${flags[@]}" -Dmain=nx_main_envp -c src/main.c -o main.o
"$cc" "${flags[@]}" -c "$root/tools/cross/main-envp.c" -o envp.o
NIXSPAN_TOOL_MODULES=1 "$cc" ./*.o -o make.exe
python3 -B "$root/tools/cross/pair.py" --verify make.exe make.nx.dll
cp make.exe make.nx.dll COPYING "$out/"
