if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../tools/quiet-build.sh" "$0" "$@"
fi
set -eu
lab=$(mktemp -d build/precreate.XXXXXXXX)
echo "LAB=$lab"
out=$lab
obj=$out/obj
native=$out/bin
sys=$out/sysroot
mkdir -p "$out"/{bin,etc,tmp,home,obj} "$sys"/{lib,include}
printf '# isolated\n' > "$out/etc/fstab"
printf '[user]\nhome = /home\n' > "$out/etc/nixspan.conf"
runtime
"${cc[@]}" "${sdk[@]}" /Fo"$obj/empty.obj" tests/lifecycle/empty.c
link_native nxempty "$obj/empty.obj"
[[ -f build/git/git.exe && ! -L build/git/git.exe && ! -L build/git/git.nx.dll ]]
cp build/git/git.exe "$native/git.exe"
cp build/git/git.nx.dll "$native/git.nx.dll"
check_native "$native/git.exe"
"${cc[@]}" /UNATIVE /MD /Gy /Isrc /Itests /Fo"$obj/precreate.obj" tests/lifecycle/precreate.c
"$tools/lld-link.exe" /nologo /wx /incremental:no /dynamicbase /highentropyva /nxcompat \
    /guard:cf /cetcompat /subsystem:console /opt:ref /stack:8388608 \
    /out:"$native/precreate.exe" "$obj/precreate.obj" bcrypt.lib advapi32.lib kernel32.lib ntdll.lib psapi.lib msvcrt.lib
echo "READY=$lab"
