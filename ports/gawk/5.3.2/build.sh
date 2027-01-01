#!/usr/bin/env bash
if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../../tools/quiet-build.sh" "$0" "$@"
fi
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
cc=$root/tools/cross/nixspan-cc
flags=(-O2 -std=gnu17 -U_MSC_VER -fgnuc-version=4.2.1 -D_GNU_SOURCE -DGAWK -DHAVE_CONFIG_H -I. -Isupport -I"$port" -I"$math/include")
"$cc" "${flags[@]}" -c support/{getopt,getopt1,dfa,random,localeinfo,regex}.c support/malloc/dynarray_*.c
"$cc" "${flags[@]}" -c {array,awkgram,builtin,eval,field,floatcomp,gawkmisc,io,main,ext,msg,node,profile,re,replace,version,symbol,debug,cint_array,int_array,mpfr,str_array,command,gawkapi,printf}.c
NIXSPAN_TOOL_MODULES=1 "$cc" ./*.o "$math/m.lib" -o gawk.exe
python3 -B "$root/tools/cross/pair.py" --verify gawk.exe gawk.nx.dll
cp gawk.exe gawk.nx.dll COPYING "$out/"
