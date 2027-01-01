#!/usr/bin/env bash
if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../../tools/quiet-build.sh" "$0" "$@"
fi
# Release parser, bytecode interpreter, decimal numbers and bundled Oniguruma.
set -euo pipefail
cd "$(dirname "$0")/../../.."
root=$PWD
port=$root/ports/jq/1.8.2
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
flags=(-O2 -std=gnu17 -U_MSC_VER -fgnuc-version=4.2.1 -I"$port" -I. -I"$root/include/single" -I"$math/include" -I"$PWD/$onig" -Dalloca=__builtin_alloca)
(
    cd "$onig"
    "$cc" "${flags[@]}" -c reg{parse,comp,exec,enc,error,ext,syntax,trav,version,gnu}.c st.c unicode.c \
        unicode_{unfold,fold1,fold2,fold3}_key.c ascii.c utf8.c utf{16,32}_{be,le}.c \
        euc_{jp,jp_prop,tw,kr}.c sjis{,_prop}.c iso8859_{{1..11},{13..16}}.c \
        big5.c gb18030.c koi8_r.c cp1251.c onig_init.c
    llvm-ar rcs ../../../onig.lib ./*.o
)
[[ ! -L $out/include && ! -L $out/include/src ]]
mkdir -p "$out/include/src"
od -v -A n -t u1 src/builtin.jq | awk '{for(i=1;i<=NF;i++) printf "%s,",$i; print ""}' >"$out/include/src/builtin.inc"
flags+=(-I"$out/include" -Ivendor -Ivendor/decNumber -DIEEE_8087 -D_GNU_SOURCE -DUSE_DECNUM)
for capability in PTHREAD_KEY_CREATE PTHREAD_ONCE ATEXIT LIBONIG ISATTY GETTIMEOFDAY GMTIME GMTIME_R \
    LOCALTIME_R SETENV SETLOCALE STRFTIME STRPTIME TIMEGM ALLOCA; do
    flags+=("-DHAVE_$capability=1")
done
while read -r directive feature; do
    [[ $directive == '#ifdef' && $feature =~ ^HAVE_[A-Z_0-9]+$ ]] || continue
    case $feature in HAVE_GAMMA|HAVE___EXP10) continue ;; esac
    flags+=("-D$feature=1")
done <src/libm.h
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
