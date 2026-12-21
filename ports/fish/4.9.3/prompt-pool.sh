set -eu
lab=$(mktemp -d build/prompt.XXXXXXXX)
echo "LAB=$lab"
mkdir -p "$lab"/{bin,etc/fish,home,tmp,usr/share/nixspan}
git_image=${NIXSPAN_PROMPT_GIT:-build/git/nxgit.exe}
[[ -f $git_image && ! -L $git_image ]]
cp -- "$git_image" "$lab/bin/nxgit.exe"
check_native "$lab/bin/nxgit.exe"
daemon_image=${NIXSPAN_DAEMON_IMAGE:-${git_image%/*}/nxgitd.exe}
if [[ -e $daemon_image ]]; then
    [[ -f $daemon_image && ! -L $daemon_image ]]
    cp -- "$daemon_image" "$lab/bin/nxgitd.exe"
    check_native "$lab/bin/nxgitd.exe"
fi
for name in fish fish-prompt; do
    options=()
    if [[ $name == fish-prompt ]]; then options+=(/DNX_PROMPT_POOL /DNX_FISH_PREWARM /DNX_FISH_DAEMON); fi
    "${cc[@]}" /UNATIVE /MD /Isrc "${options[@]}" /Fo"$lab/$name.obj" src/win32-launch.c
    "$tools/lld-link.exe" /nologo /wx /incremental:no /dynamicbase /highentropyva /nxcompat \
        /guard:cf /cetcompat /subsystem:console /stack:8388608 /include:main /out:"$lab/bin/$name.exe" \
        build/fish/{fish-shell,pcre2-32}.lib "$lab/$name.obj" bcrypt.lib advapi32.lib \
        kernel32.lib ole32.lib oleaut32.lib legacy_stdio_definitions.lib ntdll.lib userenv.lib \
        ws2_32.lib dbghelp.lib msvcrt.lib
done
cp ports/fish/4.9.3/precreate.fish "$lab/etc/fish/precreate.fish"
mkdir "$lab/shell"
"${cc[@]}" /UNATIVE /Isrc /Fo"$lab/shell/" src/bash-console.c src/win32-launch.c
"$tools/lld-link.exe" /nologo /wx /incremental:no /dynamicbase /highentropyva /nxcompat \
    /guard:cf /cetcompat /subsystem:console /threads:1 /manifest:embed /manifestinput:tools/utf8.manifest \
    /out:"$lab/bin/bash.exe" "$lab/shell/bash-console.obj" "$lab/shell/win32-launch.obj" \
    advapi32.lib bcrypt.lib ntdll.lib kernel32.lib
if [[ $1 == prompt-paths ]]; then
    printf '[user]\nhome = /home\n[performance]\ngit_precreate = 1\n' > "$lab/etc/nixspan.conf"
    : > "$lab/etc/fstab"
    mkdir -p "$lab/interop/git/ucrt64/bin"
    : > "$lab/interop/git/ucrt64/bin/git.exe"
    obj="$lab/obj"
    sys="$lab/sysroot"
    native="$lab/bin"
    mkdir -p "$obj" "$sys/include" "$sys/lib"
    runtime
    "${cc[@]}" /I"$sys/include" /Fo"$obj/path-cost.obj" tests/lifecycle/path-cost.c
    link_native path-cost "$obj/path-cost.obj"
fi
echo "READY=$lab"
