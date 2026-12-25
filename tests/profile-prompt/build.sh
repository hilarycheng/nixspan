lab=build/flow
archives=flowwork
if [[ ${NX_FLOW_H:-} == 1 ]]; then lab=build/flow-h; archives=hflowwork; fi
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
sed -n '/^export TMP=/,/^check_native .*nxworker.exe/p' tools/shared-pool.sh |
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
    NIXSPAN_TOOL_MODULES=1 "$compiler" -o "$dest/git.exe" git.o builtin/*.o common-main.o libgit.a ../zlib.lib ../local.obj
)
export NIXSPAN_TOOL_MODULES=1
for name in ls date; do
    link_native "$name" "build/clang/obj/utils/$name.o" build/clang/obj/utils/gnu.lib
done
sed "s@/Isrc@/I$lab/src@g;s@ src/@ $lab/src/@g;s@build/fish/@build/fish/$archives/@g" tools/utility-shells.sh > "$lab/shell.sh"
source "$lab/shell.sh"
[[ -f build/fish/$archives/fish-shell.lib ]]
utility_shells
cp "$out/utility-shells/fish-pool.exe" "$native/"
