if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/quiet-build.sh" "$0" "$@"
fi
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
    if [[ -n ${NX_PERF_FILE:-} ]]; then
        python.exe -B tests/lifecycle/shared-pool.py "$lab"
    fi
fi
source tools/utility-shells.sh
utility_shells
if [[ -f build/bash/bash.nx.dll ]]; then
    native=$out/utility-shells shell_module bash build/bash/bash.nx.dll
    cp "$out/utility-shells/"bash.{exe,nx.dll} "$native/"
fi
if [[ -d build/fish/native ]]; then
    mkdir -p "$lab/etc/fish"
    fish_module
    cp "$out/utility-shells/"fish.{exe,nx.dll} "$native/"
    cp ports/fish/4.9.3/precreate.fish "$lab/etc/fish/precreate.fish"
    python.exe -B tests/lifecycle/pool-tools.py "$lab"
fi
echo "READY=$lab"
