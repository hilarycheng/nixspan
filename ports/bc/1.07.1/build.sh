#!/usr/bin/env bash
# Compile libmath.b with the upstream bootstrap compiler on the build host.
set -euo pipefail
cd "$(dirname "$0")/../../.."
root=$PWD
out=$root/build/bc
[[ ! -L $out && -f $NIXSPAN_LIBDIR/probe.exe ]]
mkdir -p "$out"
work=$(mktemp -d "$out/work.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
archive=$root/build/win-tools-src/bc_1.07.1.orig.tar.gz
echo "62adfca89b0a1c0164c2cdca59ca210c1d44c3ffc46daf9931cf4942664cb02a  $archive" | sha256sum -c -
tar xf "$archive" -C "$work"
cd "$work/bc-1.07.1"
cat >config.h <<'CONF'
#pragma once
#define PACKAGE "bc"
#define VERSION "1.07.1"
#define DC_VERSION "1.4.1"
#define STDC_HEADERS 1
#define YYTEXT_POINTER 1
CONF
sed -n 's/^.*"#define \([BD]C_COPYRIGHT\) \\"\(Copyright [^\\]*\)\\"".*$/#define \1 "\2"/p' configure >>config.h
for cap in ERRNO_H FSTAT INTTYPES_H ISGRAPH LIMITS_H SETVBUF STDARG_H STDDEF_H STDINT_H \
        STDLIB_H STRINGS_H STRING_H STRTOL SYS_STAT_H SYS_TYPES_H UNISTD_H VPRINTF; do
    echo "#define HAVE_$cap 1" >>config.h
done
calc=(bc/{main,bc,scan,execute,load,storage,util,warranty,global}.c)
common=(lib/{getopt,getopt1,number}.c)
echo '{0}' >bc/libmath.h
gcc -O2 -std=gnu17 -I. -Ih "${calc[@]}" "${common[@]}" -o "$work/fbc.exe"
"$work/fbc.exe" -c bc/libmath.b </dev/null >"$work/code"
# fix-libmath_h quotes the bytecode and drops the last empty program.
[[ $(tail -n 1 "$work/code") == @i ]]
sed '$d' "$work/code" | sed 's/^/"/;s/$/",/;1s/^/{/;$s/$/0}/' >bc/libmath.h
cc=$root/tools/cross/nixspan-cc
flags=(-O2 -std=gnu17 -U_MSC_VER -fgnuc-version=4.2.1 -I. -Ih)
"$cc" "${flags[@]}" -c "${common[@]}"
llvm-ar rcs libbc.lib getopt.o getopt1.o number.o
NIXSPAN_TOOL_MODULES=1 "$cc" "${flags[@]}" "${calc[@]}" libbc.lib -o bc.exe
NIXSPAN_TOOL_MODULES=1 "$cc" "${flags[@]}" dc/{dc,misc,eval,stack,array,numeric,string}.c libbc.lib -o dc.exe
for name in bc dc; do
    python3 -B "$root/tools/cross/pair.py" --verify "$name.exe" "$name.nx.dll"
    cp "$name.exe" "$name.nx.dll" "$out/"
done
cp COPYING COPYING.LIB "$out/"
