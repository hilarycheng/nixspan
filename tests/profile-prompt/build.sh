if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../tools/quiet-build.sh" "$0" "$@"
fi
lab=build/flow
if [[ ${NX_FLOW_H:-} == 1 ]]; then lab=build/flow-h; fi
[[ ! -L $lab && -d build/newinstall/bin ]]
python.exe -B tests/profile-prompt/prepare.py
out=$lab
obj=$lab/obj
sys=$lab/sysroot
native=$lab/bin
platform=(/Iinclude /I"$lab/src" /Itests)
sdk=(/I"$sys/include" /Itests)
mkdir -p "$obj" "$sys"
cp -r build/clang/sysroot/. "$sys/"
runtime "$lab/src"
# Rebuild the daemon, worker and Fish with the same private mailbox layout.
export TMP=$(cygpath -aw "$lab/tmp")
export TEMP=$TMP TMPDIR=$TMP RUSTUP_NO_UPDATE_CHECK=1
cat tools/pool-runtime.sh |
    sed "s@/Isrc@/I$lab/src@g;s@ src/@ $lab/src/@g;/^runtime$/d" > "$lab/daemon.sh"
source "$lab/daemon.sh"
export NIXSPAN_LIBDIR="$PWD/$sys/lib" NIXSPAN_CLANG=clang
export PATH="$PWD/build/private/usr/bin:$PWD/$tools:$PATH"
export NIXSPAN_RESOURCE_DIR=$(clang -print-resource-dir)
compiler=$PWD/tools/cross/nixspan-cc
(
    export MSYS2_ARG_CONV_EXCL='-Wl,;/subsystem:;/nologo;/dll;/noentry;/nodefaultlib;/guard:;/entry:;/out:;-D'
    dest="$PWD/$native"
    cd build/git/git-2.56.1
    NIXSPAN_TOOL_MODULES=1 "$compiler" -o "$dest/git.exe" git.o builtin/*.o common-main.o libgit.a ../zlib.lib
)
export NIXSPAN_TOOL_MODULES=1
for name in ls date; do
    link_native "$name" "build/clang/obj/utils/$name.o" build/clang/obj/utils/gnu.lib
done
sed "s@/Isrc@/I$lab/src@g;s@ src/@ $lab/src/@g" tools/utility-shells.sh > "$lab/shell.sh"
source "$lab/shell.sh"
[[ -f build/fish/native/fish.lib ]]
utility_shells
fish_module
cp "$out/utility-shells/"fish.{exe,nx.dll} "$native/"
