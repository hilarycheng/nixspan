if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../tools/quiet-build.sh" "$0" "$@"
fi
# Run via llvm.cmd profile-libc after a clean Fish, utilities and Git build.
lab=build/trace7
if [[ ${NX_TEST_VARIANT:-} =~ ^[pt]([ABCEFGHIJKLM]|D0?)$ ]]; then lab=build/abc-$NX_TEST_VARIANT; fi
[[ -d build/newinstall/bin && -f build/git/git-2.56.1/libgit.a && ! -L $lab ]]
python.exe -B tests/profile-libc/prepare.py
out=$lab
obj=$out/obj
sys=$out/sysroot
native=$out/bin
sdk=(/I"$sys/include" /Itests)
mkdir -p "$obj/utils" "$sys" "$out/extra"
cp -r build/clang/sysroot/. "$sys/"
cp -r build/clang/obj/utils/. "$obj/utils/"
runtime "$out/src"
export NIXSPAN_LIBDIR="$PWD/$sys/lib" NIXSPAN_CLANG=clang
export PATH="$PWD/build/private/usr/bin:$PWD/$tools:$PATH"
export NIXSPAN_RESOURCE_DIR=$(clang -print-resource-dir)
compiler=$PWD/tools/cross/nixspan-cc
# Use the same freestanding headers and flags as the cross SDK.
(
    export MSYS2_ARG_CONV_EXCL='-Wl,;/subsystem:;/nologo;/dll;/noentry;/nodefaultlib;/guard:;/entry:;/out:;-D'
    python.exe tools/cross/unicode.py > "$out/extra/unicode.inc"
    for f in "$out"/src/posix/*.c; do
        name=${f##*/}
        "$compiler" -Os -I"$out/src" -I"$out/extra" -c "$f" -o "$out/extra/${name%.c}.o"
    done
    llvm-ar rcs "$sys/lib/posix.lib" "$out"/extra/*.o
    for unit in checked clock process scan signals termios utf8; do
        cp "$out/extra/$unit.o" "$out/extra/$unit.c.obj"
    done
    "$compiler" -O2 -std=gnu23 -DNX_STB_FLOAT -Ibuild/upstream -c "$out/src/format.c" -o "$out/extra/format.c.obj"
    llvm-ar rcs "$obj/utils/gnu.lib" "$out"/extra/*.c.obj
    dest="$PWD/$native"
    cd build/git/git-2.56.1
    NIXSPAN_TOOL_MODULES=1 "$compiler" -o "$dest/git.exe" git.o builtin/*.o common-main.o libgit.a ../zlib.lib
)
export NIXSPAN_TOOL_MODULES=1
for name in ls date; do
    link_native "$name" "$obj/utils/$name.o" "$obj/utils/gnu.lib"
done
