set -eu
lab=$(mktemp -d build/shared.XXXXXXXX)
echo "LAB=$lab"
out=$lab
obj=$lab/obj
sys=$lab/sysroot
sdk=(/I"$sys/include" /Itests)
native=$lab/bin
mkdir -p "$obj" "$sys"/{lib,include} "$native" "$lab"/{etc,home,tmp}
printf '[user]\nhome = /home\n' > "$lab/etc/nixspan.conf"
: > "$lab/etc/fstab"
export TMP=$(cygpath -aw "$lab/tmp")
export TEMP=$TMP TMPDIR=$TMP RUSTUP_NO_UPDATE_CHECK=1
runtime
source tools/pool-runtime.sh
source ports/utils/build.sh
NIXSPAN_TOOL_MODULES=1 utils
cp -- "$out/utils/"*.exe "$out/utils/"*.nx.dll "$native/"
for module in "$native/"*.nx.dll; do
    python.exe -B tools/cross/pair.py --verify "${module%.nx.dll}.exe" "$module"
done
if [[ -n "${NIXSPAN_WARM_ROOT:-}" ]]; then
    python.exe -B tests/lifecycle/link-shared.py "$lab" "$NIXSPAN_WARM_ROOT"
    link_tool git /threads:1 /opt:ref @"$obj/git.rsp"
    python.exe -B tests/lifecycle/shared-pool.py "$lab"
elif [[ -f build/git/git.nx.dll ]]; then
    [[ ! -L build/git && ! -L build/git/git.exe && ! -L build/git/git.nx.dll ]]
    cp -- build/git/git.{exe,nx.dll} "$native/"
    check_native "$native/git.exe"
    check_native "$native/git.nx.dll"
    python.exe -B tools/cross/pair.py --verify "$native/git.exe" "$native/git.nx.dll"
fi
source tools/utility-shells.sh
utility_shells
cp "$out/utility-shells/bash.exe" "$native/"
if [[ -n "${NIXSPAN_BASH_NATIVE:-}" ]]; then
    [[ -f $NIXSPAN_BASH_NATIVE && ! -L $NIXSPAN_BASH_NATIVE ]]
    check_native "$NIXSPAN_BASH_NATIVE"
    cp -- "$NIXSPAN_BASH_NATIVE" "$native/bash-native.exe"
fi
if [[ -f build/fish/fish-shell.lib && -f build/fish/pcre2-32.lib ]]; then
    mkdir -p "$lab/etc/fish"
    cp "$out/utility-shells/fish-pool.exe" "$native/"
    cp ports/fish/4.9.3/precreate.fish "$lab/etc/fish/precreate.fish"
    python.exe -B tests/lifecycle/pool-tools.py "$lab"
fi
echo "READY=$lab"
