set -eu
lab=$(mktemp -d build/shared.XXXXXXXX)
echo "LAB=$lab"
out=$lab
obj=$lab/obj
sys=$lab/sysroot
native=$lab/bin
mkdir -p "$obj" "$sys"/{lib,include} "$native" "$lab"/{etc,home,tmp}
printf '[user]\nhome = /home\n\n[performance]\ngit_precreate = 2\ngit_prewarm = 1\n' > "$lab/etc/nixspan.conf"
: > "$lab/etc/fstab"
export TMP=$(cygpath -aw "$lab/tmp")
export TEMP=$TMP TMPDIR=$TMP RUSTUP_NO_UPDATE_CHECK=1
runtime
"${cc[@]}" /UNATIVE /MD /Isrc /Fo"$obj/" src/daemon/native.c src/daemon/transport.c
rustc=$(cygpath -u "$(rustup.exe which rustc)")
args=(--edition=2024 -Copt-level=3 -Cpanic=abort -Coverflow-checks=yes -Ccontrol-flow-guard=yes
      -Clinker="$tools/lld-link.exe" -Clink-arg=/CETCOMPAT -Clink-arg=/DYNAMICBASE -Clink-arg=/NXCOMPAT
      -Clink-arg=/HIGHENTROPYVA -Clink-arg=/threads:1 -Clink-arg="$obj/native.obj" -Clink-arg="$obj/transport.obj"
      -ladvapi32 -lbcrypt -lkernel32 -lntdll -lmsvcrt)
"$rustc" "${args[@]}" -o "$native/nxpool.exe" src/daemon/shared.rs
"$rustc" "${args[@]}" -Cpanic=unwind --test -o "$obj/shared-tests.exe" src/daemon/shared.rs
"$obj/shared-tests.exe" --test-threads=1
if [[ -n "${NIXSPAN_WARM_ROOT:-}" ]]; then
    python.exe -B tests/lifecycle/link-shared.py "$lab" "$NIXSPAN_WARM_ROOT"
    "${ld[@]}" /threads:1 /opt:ref /stack:8388608 /out:"$native/nxpool-git.exe" @"$obj/git.rsp"
elif [[ -n "${NIXSPAN_WARM_GIT:-}" ]]; then
    image=$NIXSPAN_WARM_GIT
    [[ $image == build/*/bin/nxgit.exe && $image != *..* && -f $image && ! -L $image ]]
    cp -- "$image" "$native/nxpool-git.exe"
fi
if [[ -e $native/nxpool-git.exe ]]; then
    check_native "$native/nxpool-git.exe"
    python.exe -B tests/lifecycle/shared-pool.py "$lab"
fi
if [[ -f build/fish/fish-shell.lib && -f build/fish/pcre2-32.lib ]]; then
    mkdir -p "$lab/etc/fish"
    "${cc[@]}" /UNATIVE /MD /Isrc /DNX_POOL_CLIENT /DNX_PROMPT_POOL /DNX_FISH_PREWARM /DNX_FISH_DAEMON \
        /Fo"$obj/fish-pool.obj" src/win32-launch.c
    "${cc[@]}" /UNATIVE /MD /Isrc /DNX_POOL_CLIENT /Fo"$obj/fish-pipe.obj" src/daemon/transport.c
    "$tools/lld-link.exe" /nologo /wx /incremental:no /dynamicbase /highentropyva /nxcompat \
        /guard:cf /cetcompat /subsystem:console /stack:8388608 /threads:1 /include:main /out:"$native/fish-pool.exe" \
        build/fish/{fish-shell,pcre2-32}.lib "$obj/fish-pool.obj" "$obj/fish-pipe.obj" bcrypt.lib advapi32.lib \
        kernel32.lib ole32.lib oleaut32.lib legacy_stdio_definitions.lib ntdll.lib userenv.lib \
        ws2_32.lib dbghelp.lib msvcrt.lib
    cp ports/fish/4.9.3/precreate.fish "$lab/etc/fish/precreate.fish"
fi
echo "READY=$lab"
