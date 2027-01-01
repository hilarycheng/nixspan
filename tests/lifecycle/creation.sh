if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../tools/quiet-build.sh" "$0" "$@"
fi
set -eu
lab=$(mktemp -d build/creation.XXXXXXXX)
echo "LAB=$lab"
mkdir -p "$lab"/slot{0,1,2,3} "$lab"/{home,tmp}
stage_native_fish "$lab"
host=("$tools/lld-link.exe" /nologo /wx /incremental:no /dynamicbase /highentropyva /nxcompat
    /guard:cf /cetcompat /subsystem:console /opt:ref /stack:8388608)
for variant in outer inner; do
    extra=()
    if [[ $variant == inner ]]; then extra+=(/DNX_LIFE_HOST); fi
    "${cc[@]}" /UNATIVE /MD /Gy /Isrc /Itests "${extra[@]}" /Fo"$lab/$variant.obj" tests/lifecycle/creation.c
    "${host[@]}" /out:"$lab/$variant.exe" "$lab/$variant.obj" bcrypt.lib advapi32.lib kernel32.lib ntdll.lib msvcrt.lib
done
for dest in "$lab"/slot{0,1,2,3}; do
    cp "$lab"/bin/git.{exe,nx.dll} "$dest/"
done
echo "READY=$lab"
