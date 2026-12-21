set -eu
lab=$(mktemp -d build/creation.XXXXXXXX)
echo "LAB=$lab"
mkdir -p "$lab"/slot{0,1,2,3} "$lab"/{bin,etc,home,tmp,interop/git/ucrt64/bin}
: > "$lab/interop/git/ucrt64/bin/git.exe"
: > "$lab/etc/fstab"
printf '[user]\nhome = /home\n[performance]\ngit_precreate = 1\n' > "$lab/etc/nixspan.conf"
host=("$tools/lld-link.exe" /nologo /wx /incremental:no /dynamicbase /highentropyva /nxcompat
    /guard:cf /cetcompat /subsystem:console /opt:ref /stack:8388608)
for variant in outer inner; do
    extra=()
    if [[ $variant == inner ]]; then extra+=(/DNX_LIFE_HOST); fi
    "${cc[@]}" /UNATIVE /MD /Gy /Isrc /Itests "${extra[@]}" /Fo"$lab/$variant.obj" tests/lifecycle/creation.c
    "${host[@]}" /out:"$lab/$variant.exe" "$lab/$variant.obj" bcrypt.lib advapi32.lib kernel32.lib ntdll.lib msvcrt.lib
done
for variant in plain parent trace; do
    extra=(/DNX_PROMPT_POOL)
    if [[ $variant != plain ]]; then extra+=(/DNX_LIFE_HOST /DNX_LIFE_PARENT); fi
    if [[ $variant == trace ]]; then extra+=(/DNX_LIFE_TRACE /DNX_PROMPT_TIMING); fi
    "${cc[@]}" /UNATIVE /MD /Isrc /Itests "${extra[@]}" /Fo"$lab/$variant.obj" src/win32-launch.c
    "${host[@]}" /include:main /out:"$lab/bin/$variant.exe" build/fish/{fish-shell,pcre2-32}.lib \
        "$lab/$variant.obj" bcrypt.lib advapi32.lib kernel32.lib ole32.lib oleaut32.lib \
        legacy_stdio_definitions.lib ntdll.lib userenv.lib ws2_32.lib dbghelp.lib msvcrt.lib
done
echo "READY=$lab"
