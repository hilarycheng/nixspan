set -eu
lab=$(mktemp -d build/shared.XXXXXXXX)
echo "LAB=$lab"
out=$lab
obj=$lab/obj
sys=$lab/sysroot
sdk=(/I"$sys/include" /Itests)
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
"${cc[@]}" "${platform[@]}" /Fo"$obj/runner.obj" src/daemon/runner.c
"${ld[@]/\/entry:entry/\/entry:worker_entry}" /threads:1 /stack:8388608 /opt:ref /out:"$native/nxworker.exe" \
    "$obj/runner.obj" "$sys/lib/crt0.obj" "$sys/lib/libc.lib" ntdll.lib libcmt.lib libvcruntime.lib
check_native "$native/nxworker.exe"
source ports/sbase/0.1/build.sh
NIXSPAN_TOOL_MODULES=1 sbase
cp -- "$out/sbase/"*.exe "$out/sbase/"*.nx.dll "$native/"
for module in "$native/"*.nx.dll; do
    python.exe -B tools/cross/pair.py --verify "${module%.nx.dll}.exe" "$module"
done
if [[ -n "${NIXSPAN_WARM_ROOT:-}" ]]; then
    python.exe -B tests/lifecycle/link-shared.py "$lab" "$NIXSPAN_WARM_ROOT"
    "${ld[@]}" /threads:1 /opt:ref /stack:8388608 /out:"$native/git.exe" @"$obj/git.rsp"
    "${ld[@]/\/entry:entry/\/dll}" /noentry /noimplib /export:nx_tool_v1 /threads:1 /opt:ref \
        /out:"$native/git.nx.dll" @"$obj/git.rsp"
    check_native "$native/git.exe"
    check_native "$native/git.nx.dll"
    python.exe -B tools/cross/pair.py "$native/git.exe" "$native/git.nx.dll"
    python.exe -B tools/cross/pair.py --verify "$native/git.exe" "$native/git.nx.dll"
    python.exe -B tests/lifecycle/shared-pool.py "$lab"
fi
"${cc[@]}" /UNATIVE /MD /Isrc /DNX_POOL_CLIENT /Fo"$obj/" src/bash-console.c src/win32-launch.c
"${cc[@]}" /UNATIVE /MD /Isrc /DNX_POOL_CLIENT /Fo"$obj/fish-pipe.obj" src/daemon/transport.c
"$tools/lld-link.exe" /nologo /wx /incremental:no /dynamicbase /highentropyva /nxcompat \
    /guard:cf /cetcompat /subsystem:console /threads:1 /manifest:embed /manifestinput:tools/utf8.manifest \
    /out:"$native/bash.exe" "$obj/bash-console.obj" "$obj/win32-launch.obj" "$obj/fish-pipe.obj" \
    advapi32.lib bcrypt.lib ntdll.lib kernel32.lib msvcrt.lib
if [[ -n "${NIXSPAN_BASH_NATIVE:-}" ]]; then
    [[ -f $NIXSPAN_BASH_NATIVE && ! -L $NIXSPAN_BASH_NATIVE ]]
    check_native "$NIXSPAN_BASH_NATIVE"
    cp -- "$NIXSPAN_BASH_NATIVE" "$native/bash-native.exe"
fi
if [[ -f build/fish/fish-shell.lib && -f build/fish/pcre2-32.lib ]]; then
    mkdir -p "$lab/etc/fish"
    "${cc[@]}" /UNATIVE /MD /Isrc /DNX_POOL_CLIENT /DNX_PROMPT_POOL /DNX_FISH_PREWARM /DNX_FISH_DAEMON \
        /Fo"$obj/fish-pool.obj" src/win32-launch.c
    "$tools/lld-link.exe" /nologo /wx /incremental:no /dynamicbase /highentropyva /nxcompat \
        /guard:cf /cetcompat /subsystem:console /stack:8388608 /threads:1 /include:main /out:"$native/fish-pool.exe" \
        build/fish/{fish-shell,pcre2-32}.lib "$obj/fish-pool.obj" "$obj/fish-pipe.obj" bcrypt.lib advapi32.lib \
        kernel32.lib ole32.lib oleaut32.lib legacy_stdio_definitions.lib ntdll.lib userenv.lib \
        ws2_32.lib dbghelp.lib msvcrt.lib
    cp ports/fish/4.9.3/precreate.fish "$lab/etc/fish/precreate.fish"
    python.exe -B tests/lifecycle/pool-tools.py "$lab"
fi
echo "READY=$lab"
