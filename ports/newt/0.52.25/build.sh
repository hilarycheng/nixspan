#!/usr/bin/env bash
if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../../tools/quiet-build.sh" "$0" "$@"
fi
set -euo pipefail
cd "$(dirname "$0")/../../.."
root=$PWD
port=$root/ports/newt/0.52.25
out=$root/build/newt
[[ ! -L $out && -f $NIXSPAN_LIBDIR/probe.exe && -f $root/build/slang/slang.lib ]]
mkdir -p "$out"
work=$(mktemp -d "$out/work.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
archive=$root/build/win-tools-src/newt_0.52.25.orig.tar.xz
echo "93221ec1f76c824eef797f396559d70655a5f9ed9aa57166a906857789c62bd2  $archive" | sha256sum -c -
tar -xf "$archive" --strip-components=1 -C "$work"
cd "$work"
export CC=$root/tools/cross/nixspan-cc
export CFLAGS="-O2 -std=gnu17 -U_MSC_VER -fgnuc-version=4.2.1 -D_GNU_SOURCE -D__unix__ -I$port -I$root/build/slang"
objects=(newt.o button.o form.o checkbox.o entry.o label.o listbox.o scrollbar.o
         textbox.o scale.o grid.o windows.o buttonbar.o checkboxtree.o)
"$CC" $CFLAGS -I. -c "$port/console.c" -o console.o
export CFLAGS="$CFLAGS -DSLang_init_tty=nx_newt_init_tty"
"$CC" $CFLAGS -DnewtGetKey=nx_newt_form_key -c form.c -o form.o
make -f /dev/null -j"${NUMBER_OF_PROCESSORS:-2}" "${objects[@]}"
llvm-ar rcs newt.lib console.o "${objects[@]}"
"$CC" $CFLAGS -I. "$port/probe.c" newt.lib "$root/build/slang/slang.lib" \
    "$root/build/ncurses/ncursesw.lib" -L"$root/build/libm" -lm -o probe.exe
cp newt.lib newt.h newt_pr.h nls.h snack.c snack.py COPYING "$out/"
