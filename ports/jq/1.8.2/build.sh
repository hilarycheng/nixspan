#!/usr/bin/env bash
# Release parser, bytecode interpreter, decimal numbers and bundled Oniguruma.
set -euo pipefail
cd "$(dirname "$0")/../../.."
root=$PWD
out=$root/build/jq
math=$root/build/libm
[[ ! -L $out && -f $NIXSPAN_LIBDIR/probe.exe && -f $math/m.lib ]]
mkdir -p "$out"
work=$(mktemp -d "$out/work.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
archive=$root/build/win-tools-src/jq_1.8.2.orig.tar.gz
echo "71b8d6e8f5fe81f6c6d0d110e3892251f6ce76ed095abd315e26e6e1193af3af  $archive" | sha256sum -c -
tar -xf "$archive" -C "$work" jq-1.8.2/{COPYING,src,vendor}
cd "$work/jq-1.8.2"
cc=$root/tools/cross/nixspan-cc
onig=vendor/oniguruma/src
cat > "$onig/config.h" <<'CONF'
#pragma once
#define SIZEOF_INT 4
#define SIZEOF_LONG 4
#define SIZEOF_LONG_LONG 8
#define SIZEOF_VOIDP 8
#define HAVE_ALLOCA 1
#define HAVE_STDINT_H 1
#define HAVE_STRING_H 1
#define HAVE_STRINGS_H 1
#define HAVE_SYS_TYPES_H 1
#define HAVE_SYS_STAT_H 1
#define HAVE_UNISTD_H 1
#define STDC_HEADERS 1
CONF
flags=(-O2 -std=gnu17 -U_MSC_VER -fgnuc-version=4.2.1 -I. -I"$root/include/single" -I"$math/include" -I"$PWD/$onig" -Dalloca=__builtin_alloca)
(
    cd "$onig"
    "$cc" "${flags[@]}" -c reg{parse,comp,exec,enc,error,ext,syntax,trav,version,gnu}.c st.c unicode.c \
        unicode_{unfold,fold1,fold2,fold3}_key.c ascii.c utf8.c utf{16,32}_{be,le}.c \
        euc_{jp,jp_prop,tw,kr}.c sjis{,_prop}.c iso8859_{{1..11},{13..16}}.c \
        big5.c gb18030.c koi8_r.c cp1251.c onig_init.c
    llvm-ar rcs ../../../onig.lib ./*.o
)
echo '#define JQ_CONFIG "Nixspan SDK, Oniguruma, decimal numbers"' >src/config_opts.inc
od -v -A n -t u1 src/builtin.jq | awk '{for(i=1;i<=NF;i++) printf "%s,",$i; print ""}' >src/builtin.inc
{
    for capability in PTHREAD_KEY_CREATE PTHREAD_ONCE ATEXIT LIBONIG ISATTY GETTIMEOFDAY GMTIME GMTIME_R \
        LOCALTIME_R SETENV SETLOCALE STRFTIME STRPTIME TIMEGM ALLOCA; do
        echo "#define HAVE_$capability 1"
    done
    grep '^#ifdef HAVE_' src/libm.h | grep -vE 'HAVE_(GAMMA|__EXP10)$' | sed -e 's/ifdef/define/' -e 's/$/ 1/'
    printf "%s\n" "#include <float.h>" "#undef NAN" "#undef INFINITY"
} >features-jq.h
flags+=(-Ivendor -Ivendor/decNumber -DIEEE_8087 -D_GNU_SOURCE -DUSE_DECNUM -include features-jq.h)
# COFF drops the only out-of-line copy of the inline dtoa accessor.
"$cc" "${flags[@]}" -Dinline= -c src/jv_dtoa_tsd.c -o jv_dtoa_tsd.o
llvm-nm jv_dtoa_tsd.o | grep tsd_dtoa_context_get
"$cc" "${flags[@]}" -c "$root/src/single.c" vendor/decNumber/{decContext,decNumber}.c \
    src/{builtin,bytecode,compile,execute,jq_test,jv,jv_alloc,jv_aux,jv_dtoa,jv_file,jv_parse,jv_print,jv_unicode,linker,locfile,util,parser,lexer}.c
llvm-ar rcs jq.lib ./*.o
NIXSPAN_TOOL_MODULES=1 "$cc" "${flags[@]}" src/main.c jq.lib onig.lib "$math/m.lib" -o jq.exe
python3 -B "$root/tools/cross/pair.py" --verify jq.exe jq.nx.dll
cp jq.exe jq.nx.dll COPYING "$out/"
cp vendor/oniguruma/COPYING "$out/onig-COPYING"
