set -euo pipefail
export PATH=/usr/bin:/bin:$PATH
cd "$(dirname "$0")/.."
[[ $(uname -s) == MSYS_NT* && $EUID != 0 ]]
tools=${NIXSPAN_LLVM_HOST:-build/llvm-host}/clang64/bin
export PATH="$PWD/$tools:/clang64/bin:/usr/bin:/bin:$PATH"
export MSYS2_ARG_CONV_EXCL='*'
export MSYS2_ENV_CONV_EXCL='INCLUDE;LIB;LIBPATH'
unset CL _CL_ LINK _LINK_ CPATH C_INCLUDE_PATH
out=build/clang
obj=$out/obj
sys=$out/sysroot
native=$out/native
for dir in build "$out" "$obj" "$sys" "$sys/include" "$sys/lib" "$native"; do
    [[ ! -L $dir ]]
    mkdir -p "$dir"
done
cc=("$tools/clang.exe" --driver-mode=cl --target=x86_64-pc-windows-msvc /nologo /TC /std:c17 /O2 /W4 /WX /utf-8 /GS /guard:cf /sdl /MT /clang:-fno-builtin /DNATIVE /D_WIN32_WINNT=0x0A00 /DWIN32_LEAN_AND_MEAN /DUNICODE /D_UNICODE /c)
ld=("$tools/lld-link.exe" /nologo /wx /incremental:no /dynamicbase /highentropyva /nxcompat /guard:cf /cetcompat /subsystem:native /entry:entry /nodefaultlib)
platform=(/Iinclude /Isrc /Itests)
sdk=(/I"$sys/include" /Itests)
check_native(){
    local image=$1
    "$tools/llvm-readobj.exe" --file-headers --coff-load-config --coff-imports --coff-debug-directory "$image" |
    awk -v image="$image" '
        BEGIN {
            required["IMAGE_FILE_MACHINE_AMD64"]=required["IMAGE_SUBSYSTEM_NATIVE"]=1
            split("DYNAMIC_BASE HIGH_ENTROPY_VA NX_COMPAT GUARD_CF EX_CET_COMPAT", flags)
            for (i in flags) required["IMAGE_DLL_CHARACTERISTICS_" flags[i]]=1
            required["SecurityCookie:"]=required["GuardCFCheckDispatch:"]=1
        }
        $1=="Machine:" || $1=="Subsystem:" {delete required[$2]}
        $1 ~ /^IMAGE_DLL_CHARACTERISTICS_/ {delete required[$1]}
        $2 ~ /^0x[1-9a-fA-F]/ && ($1=="SecurityCookie:" || $1=="GuardCFCheckDispatch:") {delete required[$1]}
        $1=="Name:" {imports++; dll=tolower($2)}
        END {
            if (imports!=1 || dll!="ntdll.dll") {
                print image, "expected only ntdll.dll" > "/dev/stderr"
                failed=1
            }
            for (key in required) {
                print image, "missing", key > "/dev/stderr"
                failed=1
            }
            exit failed
        }'
}
link_native(){
    local name=$1
    shift
    if [[ ${NIXSPAN_TOOL_MODULES:-0} == 1 ]]; then
        link_tool "$name" "$@" "$sys/lib/crt0.obj" "$sys/lib/libc.lib" ntdll.lib libcmt.lib libvcruntime.lib
        return
    fi
    "${ld[@]}" /map:"$obj/$name.map" /out:"$native/$name.exe" "$@" "$sys/lib/crt0.obj" "$sys/lib/libc.lib" ntdll.lib libcmt.lib libvcruntime.lib
    check_native "$native/$name.exe"
}
link_tool(){
    local name=$1
    shift
    "${ld[@]/\/entry:entry/\/dll}" /noentry /noimplib /export:nx_tool_v1 /map:"$obj/$name.map" \
        /out:"$native/$name.nx.dll" "$@"
    check_native "$native/$name.nx.dll"
    python.exe -B tools/cross/pair.py --stub "$sys/lib/tool-stub.exe" "$native/$name.exe" "$native/$name.nx.dll"
    check_native "$native/$name.exe"
}
runtime(){
    local source_dir=${1:-src}
    cp include/*.h include/libc/*.h "$sys/include/"
    mkdir -p "$sys/include/sys"
    cp include/sys/*.h "$sys/include/sys/"
    local base=(runtime io tty nxproc heap mapping fs env args exec sync)
    if [[ $source_dir != src ]]; then base+=(trace); fi
    local libc=(string convert calendar identity fnmatch regex stream format)
    local members=() unit
    local sources=()
    for unit in "${base[@]}"; do sources+=("$source_dir/$unit.c"); done
    "${cc[@]}" "${platform[@]}" /Fo"$obj/" "${sources[@]}"
    "${cc[@]}" "${platform[@]}" /Fo"$sys/lib/crt0.obj" "$source_dir/startup.c"
    "${cc[@]}" "${platform[@]}" /Fo"$obj/tool-stub.obj" src/tool-stub.c
    "${ld[@]}" /stack:8388608 /opt:ref /out:"$sys/lib/tool-stub.exe" "$obj/tool-stub.obj" ntdll.lib libcmt.lib libvcruntime.lib
    check_native "$sys/lib/tool-stub.exe"
    sources=()
    for unit in "${libc[@]}"; do sources+=("$source_dir/$unit.c"); done
    "${cc[@]}" "${sdk[@]}" /Fo"$obj/" "${sources[@]}"
    for unit in "${base[@]}" "${libc[@]}"; do members+=("$obj/$unit.obj"); done
    "$tools/llvm-lib.exe" /out:"$sys/lib/libc.lib" "${members[@]}"
    "${cc[@]}" "${platform[@]}" /Fo"$obj/" tests/metrics-nt.c
}
core(){
    "${cc[@]}" "${sdk[@]}" /Fo"$obj/" tests/fork.c tests/check.c tests/check-main.c tests/bench.c
    "${cc[@]}" "${platform[@]}" /Fo"$obj/alloc.obj" tests/alloc.c
    link_native alloc "$obj/alloc.obj"
    cp build/runner.exe "$out/runner.exe"
    link_native fork "$obj/fork.obj"
    link_native check "$obj/check-main.obj" "$obj/check.obj"
    link_native bench "$obj/bench.obj" "$obj/metrics-nt.obj"
}
memory(){
    "${cc[@]}" "${sdk[@]}" /DALLOC_BENCH /Fo"$obj/alloc-bench.obj" tests/bench.c
    link_native alloc-bench "$obj/alloc-bench.obj" "$obj/metrics-nt.obj"
}
filesystem(){
    "${cc[@]}" "${sdk[@]}" /Fo"$obj/fs-test.obj" tests/fs-test.c
    link_native fs-test "$obj/fs-test.obj" "$obj/metrics-nt.obj"
    "${cc[@]}" "${sdk[@]}" /Fo"$obj/io-bench.obj" tests/io-bench.c
    link_native io-bench "$obj/io-bench.obj" "$obj/metrics-nt.obj"
}
process(){
    "${cc[@]}" "${sdk[@]}" /Fo"$obj/process-test.obj" tests/process-test.c
    link_native process-test "$obj/process-test.obj" "$obj/metrics-nt.obj"
}
shell(){
    "${cc[@]}" "${platform[@]}" /Fo"$obj/" tests/fd-test.c tests/nsh/core.c tests/nsh/shell.c tests/nsh/launch.c
    "${cc[@]}" "${sdk[@]}" /Fo"$obj/jobs.obj" tests/nsh/jobs.c
    link_native fd-test "$obj/fd-test.obj" "$obj/jobs.obj" "$obj/metrics-nt.obj"
    link_native core "$obj/core.obj" "$obj/shell.obj" "$obj/launch.obj" "$obj/check.obj" "$obj/jobs.obj"
    local helpers=(empty true send recv) op name
    for op in "${!helpers[@]}"; do
        name=${helpers[$op]}
        "${cc[@]}" "${platform[@]}" /DOP="$op" /Fo"$obj/$name.obj" tests/nsh/helper.c
        "${ld[@]}" /out:"$native/$name.exe" "$obj/$name.obj" ntdll.lib libcmt.lib libvcruntime.lib
    done
    if [[ ${1:-} == clang-launcher ]]; then
        "${cc[@]}" /UNATIVE /Isrc /Itests /Fo"$obj/broker.obj" tests/nsh/broker.c
        "$tools/lld-link.exe" /nologo /wx /incremental:no /dynamicbase /highentropyva /nxcompat \
            /guard:cf /cetcompat /subsystem:console /out:"$out/nsh.exe" "$obj/broker.obj" \
            advapi32.lib ntdll.lib bcrypt.lib
    else
        cp build/nsh.exe "$out/nsh.exe"
    fi
}
libc(){
    "${cc[@]}" "${sdk[@]}" /Fo"$obj/libc-test.obj" tests/libc-test.c
    link_native libc-test "$obj/libc-test.obj" "$obj/metrics-nt.obj"
    awk '
        BEGIN {
            expected["entry"]="crt0.obj"
            expected["malloc"]="libc:heap.obj"
            expected["mmap"]="libc:mapping.obj"
            expected["memcpy"]="libc:string.obj"
            expected["strtol"]="libc:convert.obj"
            expected["fopen"]="libc:stream.obj"
            expected["snprintf"]="libc:format.obj"
        }
        $2 in expected && $4 == expected[$2] { delete expected[$2] }
        END {
            for (name in expected) {
                print "Expected", name, "from", expected[name] > "/dev/stderr"
                failed=1
            }
            exit failed
        }
    ' "$obj/libc-test.map"
}
tty_test(){
    "${cc[@]}" "${sdk[@]}" /Fo"$obj/tty-test.obj" tests/tty-test.c
    link_native tty-test "$obj/tty-test.obj"
}
fish_probe(){
    local native=$out/utils
    [[ -d $native && ! -L $native && -f build/fish/fish-probe.lib ]]
    tty_test
    link_native fish-probe /include:main build/fish/fish-probe.lib
    awk '
        BEGIN {
            expected["malloc"]=expected["free"]="libc:heap.obj"
            expected["getcwd"]="libc:fs.obj"
            expected["execvp"]="libc:exec.obj"
            expected["poll"]=expected["isatty"]=expected["read"]=expected["write"]="libc:io.obj"
            expected["tcgetattr"]=expected["tcsetattr"]="libc:tty.obj"
            expected["ioctl"]=expected["tcgetpgrp"]=expected["tcsetpgrp"]="libc:tty.obj"
        }
        $2=="main" && $4 ~ /^fish-probe:/ { rust=1 }
        $2 in expected && $4 == expected[$2] { delete expected[$2] }
        END {
            if (!rust) print "Missing Rust main" > "/dev/stderr"
            for (name in expected) print "Expected", name, "from", expected[name] > "/dev/stderr"
            exit (!rust || length(expected))
        }
    ' "$obj/fish-probe.map"
    bash tests/fish-probe.sh "$out"
}
fish_cargo(){
    local native=$out/utils inputs=build/fish
    [[ ! -L $native && ! -L $inputs ]]
    mkdir -p "$native"
    link_native pcre2-test /stack:8388608 "$inputs/pcre2-test.obj" "$inputs/pcre2-32.lib"
    "$out/nsh.exe" --path "$(cygpath -am "$native")" -c pcre2-test
    "${cc[@]}" "${platform[@]}" /Fo"$obj/bridge-native.obj" tests/fish-bridge.c
    (native=$out/native; link_native fish-bridge "$obj/bridge-native.obj")
    "${cc[@]}" /UNATIVE /MD /Isrc /Itests /Fo"$obj/bridge-host.obj" tests/fish-bridge.c
    # The Windows std image only starts the fixed Native test launcher.
    "$tools/lld-link.exe" /nologo /wx /incremental:no /dynamicbase /highentropyva /nxcompat \
        /guard:cf /cetcompat /subsystem:console /include:main /out:"$out/fish-cargo.exe" \
        "$inputs/fish-cargo.lib" "$obj/bridge-host.obj" bcrypt.lib advapi32.lib kernel32.lib ole32.lib oleaut32.lib \
        legacy_stdio_definitions.lib ntdll.lib userenv.lib ws2_32.lib dbghelp.lib msvcrt.lib
    "$tools/llvm-readobj.exe" --coff-imports "$out/fish-cargo.exe" |
        awk '$1=="Name:" { print $2; if(tolower($2) ~ /^(msys-2.0|cygwin1)\.dll$/) bad=1 }
             END {exit bad+0}'
    local tmp bad status=0
    tmp=$(mktemp -d "$out/cargo.XXXXXXXX")
    mkdir "$tmp/"$'\xe9\xa6\x99\xe6\xb8\xaf'" test"
    printf abc | TEMP=$(cygpath -aw "$tmp/"$'\xe9\xa6\x99\xe6\xb8\xaf'" test") TMP=$(cygpath -aw "$tmp/"$'\xe9\xa6\x99\xe6\xb8\xaf'" test") "$out/fish-cargo.exe"
    # A regular file cannot be a parent directory. Reject a false success or crash.
    bad=$(cygpath -aw "$out/fish-cargo.exe")
    printf abc | TEMP="$bad" TMP="$bad" "$out/fish-cargo.exe" 2>"$tmp/err" || status=$?
    [[ $status == 1 ]] && grep -q '^Fish Cargo check failed ' "$tmp/err" || exit 1
    echo "PASS invalid temp directory"
    rm -- "$tmp/err"
    rmdir "$tmp/"$'\xe9\xa6\x99\xe6\xb8\xaf'" test" "$tmp"
}
bash_shell()(
    local shell=$out/bash image work name
    local clients=0
    local -a host_flags=() host_objects=()
    if [[ ${1:-} == bash-clients ]]; then
        shell=$out/bash-clients
        clients=1
    fi
    source ports/utils/build.sh
    [[ -f build/bash/bash.exe && ! -L build/bash && ! -L build/bash/bash.exe ]]
    [[ ! -L $shell && ! -L $shell/bin && ! -L $out/utils ]]
    work=$(mktemp -d "$out/bash-stage.XXXXXXXX")
    trap 'rm -rf -- "$work"' EXIT
    mkdir "$work/bin"
    # Ignore build probes and stale utilities. Check exactly the images being installed.
    for name in bash "${utility_programs[@]}"; do
        image=$out/utils/$name.exe
        if [[ $name == bash ]]; then image=build/bash/bash.exe; fi
        [[ -f $image && ! -L $image ]]
        cp "$image" "$work/bin/"
        check_native "$work/bin/$name.exe"
        if [[ $name != bash ]]; then
            [[ -f $out/utils/$name.nx.dll && ! -L $out/utils/$name.nx.dll ]]
            cp "$out/utils/$name.nx.dll" "$work/bin/"
            python.exe -B tools/cross/pair.py --verify "$work/bin/$name.exe" "$work/bin/$name.nx.dll"
        fi
    done
    local license
    for license in "${utility_licenses[@]}"; do
        [[ -f $out/utils/$license && ! -L $out/utils/$license ]]
        cp "$out/utils/$license" "$work/"
    done
    if (( clients )); then
        local stage=build/clients/stage
        [[ ! -L build/clients && ! -L $stage ]]
        mkdir "$work/ports"
        for name in nc.exe telnet.exe busybox-LICENSE; do
            [[ -f $stage/$name && ! -L $stage/$name ]]
            cp "$stage/$name" "$work/ports/"
        done
        (cd "$work/ports"; sha256sum -c -) < ports/busybox-w32/FRP-6354-g5f09fb446/clients.sha256
        for name in nc telnet curl; do
            "${cc[@]}" "${platform[@]}" /DNS_CLIENT="$name" /Fo"$work/$name.obj" src/core/client-entry.c
            (native=$work/bin; NIXSPAN_TOOL_MODULES=1 link_native "$name" "$work/$name.obj")
        done
        host_flags=(/DNIXSPAN_CLIENTS src/core/client-host.c)
        host_objects=("$obj/client-host.obj")
    fi
    "${cc[@]}" /UNATIVE /Isrc /Fo"$obj/" "${host_flags[@]}" src/bash-console.c src/win32-launch.c
    if (( clients )); then
        mkdir "$work/gates"
        "${cc[@]}" /UNATIVE /Isrc /Fo"$obj/" tests/client-gates.c
        "$tools/lld-link.exe" /nologo /wx /incremental:no /dynamicbase /highentropyva /nxcompat \
            /guard:cf /cetcompat /subsystem:console /threads:1 /out:"$work/gates/client-gates.exe" \
            "$obj/client-gates.obj" "$obj/client-host.obj" "$obj/win32-launch.obj" \
            advapi32.lib bcrypt.lib ntdll.lib kernel32.lib
        (cd "$work/gates"; ./client-gates.exe)
    fi
    "$tools/lld-link.exe" /nologo /wx /incremental:no /dynamicbase /highentropyva /nxcompat \
        /guard:cf /cetcompat /subsystem:console /threads:1 /manifest:embed /manifestinput:tools/utf8.manifest \
        /out:"$work/bash.exe" "$obj/bash-console.obj" "$obj/win32-launch.obj" "${host_objects[@]}" \
        advapi32.lib bcrypt.lib ntdll.lib kernel32.lib
    "$tools/llvm-readobj.exe" --coff-imports --file-headers --coff-load-config "$work/bash.exe" |
        awk '$1=="Name:" { print $2; count++; if(tolower($2) ~ /^(msys-2.0|cygwin1)\.dll$/) bad=1 }
             $1=="Subsystem:" && $2=="IMAGE_SUBSYSTEM_WINDOWS_CUI" { win=1 }
             $1=="GuardCFCheckDispatch:" && $2 ~ /^0x[1-9a-fA-F]/ { cfg=1 }
             END {exit bad || !count || !win || !cfg}'
    # Completion must ignore a directory, invalid PE, Win32 image and
    # non-command leaf alongside the real grep. Never publish the fixtures.
    mkdir "$work/"$'\xe9\xa6\x99\xe6\xb8\xaf'" test" "$work/bin/gr_directory.exe"
    printf 'not a program\n' > "$work/bin/gr_data.exe"
    cp "$work/bash.exe" "$work/bin/gr_console.exe"
    cp "$work/bin/cat.exe" "$work/bin/gr.dot.exe"
    cp tests/bash-{core,shell}.bash "$work/"$'\xe9\xa6\x99\xe6\xb8\xaf'" test/"
    (
        cd "$work/"$'\xe9\xa6\x99\xe6\xb8\xaf'" test"
        local status=0
        ../bash.exe bash-core.bash || status=$?
        [[ $status == 37 ]]
        ../bash.exe bash-shell.bash
        [[ $(../bash.exe -c 'echo command | grep command') == command ]]
        head -c 262144 /dev/zero > expected
        cat expected | ../bash.exe -c 'cat | cat' | cat > received
        [[ $(sha256sum < expected) == "$(sha256sum < received)" ]]
        echo "PASS GNU Bash binary pipeline"
    )
    if (( clients )); then
        cp tests/bash-client-core.bash "$work/"$'\xe9\xa6\x99\xe6\xb8\xaf'" test/"
        (
            cd "$work/"$'\xe9\xa6\x99\xe6\xb8\xaf'" test"
            # Pass a literal file URL as data. The launcher ignores the host PATH.
            local here byte
            here=$(cygpath -am "$PWD")
            [[ $here == [a-zA-Z]:/* ]]
            {
                printf 'file:///%s' "${here:0:3}"
                while read -r byte; do
                    if [[ $byte == 2f ]]; then printf /; else printf '%%%s' "$byte"; fi
                done < <(printf '%s' "${here:3}" | od -An -v -tx1 | tr -s ' ' '\n' | grep .)
                printf '\n'
            } >url
            { printf '\000\032\377\r\n'; head -c 262144 /dev/zero; printf '\200\000end'; } > payload
            ../bash.exe bash-client-core.bash
        )
    fi
    # Keep all completion fixtures outside the publication unit.
    mkdir "$work/fixtures" "$work/package"
    mv -- "$work/bin/"{gr_directory,gr_data,gr_console,gr.dot}.exe "$work/fixtures/"
    mv -- "$work/bin" "$work/bash.exe" "$work"/COPYING.* "$work/package/"
    if (( clients )); then mv -- "$work/ports" "$work/package/"; fi
    # This exact interpreter already ran in another directory. Check the
    # forked child too. Parent-only lookup missed a Windows relocation bug.
    verify_location()(
        local exe=$1 found
        cd "$work/"$'\xe9\xa6\x99\xe6\xb8\xaf'" test"
        found=$("$exe" -c 'test -x /bin/cat && (test -x /bin/cat && command -v grep) &&
            echo moved | cat | grep moved && bash -c "echo nested | grep nested | cat"')
        [[ $found == $'/bin/grep\nmoved\nnested' ]]
        if (( clients )); then
            "$exe" -c 'curl -q --version | grep -q Windows'
        fi
    )
    verify_location "$PWD/$work/package/bash.exe"
    source ports/bash/5.3.20/publish.sh
    publish_bash "$work/package" "$shell" "$work/package.sha256" "$clients"
    verify_location "$PWD/$shell/bash.exe"
    echo "PASS relocated Bash parent, clone, pipeline and nested shell"
)
fish_shell(){
    local inputs=build/fish
    [[ -d $inputs && ! -L $inputs && -f $inputs/fish-shell.lib && -f $inputs/pcre2-32.lib ]]
    [[ -f $out/utils/cat.exe && -f $out/utils/grep.exe ]] || { echo "Run llvm.cmd utils first" >&2; exit 1; }
    "${cc[@]}" /UNATIVE /MD /Isrc /Fo"$obj/win32-launch.obj" src/win32-launch.c
    "$tools/lld-link.exe" /nologo /wx /incremental:no /dynamicbase /highentropyva /nxcompat \
        /guard:cf /cetcompat /subsystem:console /stack:8388608 /include:main /out:"$out/fish.exe" \
        "$inputs/fish-shell.lib" "$inputs/pcre2-32.lib" "$obj/win32-launch.obj" bcrypt.lib advapi32.lib \
        kernel32.lib ole32.lib oleaut32.lib legacy_stdio_definitions.lib ntdll.lib userenv.lib \
        ws2_32.lib dbghelp.lib msvcrt.lib
    "$tools/llvm-readobj.exe" --coff-imports --file-headers --coff-load-config "$out/fish.exe" |
        awk '$1=="Name:" { print $2; count++; if(tolower($2) ~ /^(msys-2.0|cygwin1)\.dll$/) bad=1 }
             $1=="Subsystem:" && $2=="IMAGE_SUBSYSTEM_WINDOWS_CUI" { win=1 }
             $1=="GuardCFCheckDispatch:" && $2 ~ /^0x[1-9a-fA-F]/ { cfg=1 }
             END {exit bad || !count || !win || !cfg}'

    # Optional session settings. Never source these into the build user's shell.
    [[ ! -L $out/share && ! -L $out/share/nixspan ]]
    mkdir -p "$out/share/nixspan"
    local profile
    for profile in interactive prompt session; do
        [[ ! -L $out/share/nixspan/$profile.fish ]]
        cp --remove-destination "ports/fish/4.9.3/$profile.fish" "$out/share/nixspan/$profile.fish"
    done

    # Run the actual upstream interpreter in a separate working directory.
    # Keep the MSYS2 build tools out of Fish's PATH. Exercise binary pipes
    # locally, independently of any SSH transport used to invoke this recipe.
    (
        local tmp exe script
        tmp=$(mktemp -d "$out/fish-test.XXXXXXXX")
        trap 'rm -rf -- "$tmp"' EXIT
        exe=$PWD/$out/fish.exe
        script=$(cygpath -am tests/fish-shell.fish)
        mkdir "$tmp/"$'\xe9\xa6\x99\xe6\xb8\xaf'" test" "$tmp/"$'\xe9\xa6\x99\xe6\xb8\xaf'" home"
        (
            cd "$tmp/"$'\xe9\xa6\x99\xe6\xb8\xaf'" test"
            export MSYS2_ENV_CONV_EXCL='PATH;HOME'
            HOME=$(cygpath -au "$PWD/../"$'\xe9\xa6\x99\xe6\xb8\xaf'" home")
            export HOME TERM=xterm-256color LANG=C.UTF-8
            PATH=/bin "$exe" -N -P "$script"
            head -c 262144 /dev/zero > expected
            cat expected | PATH=/bin "$exe" -N -P -c 'set -gx PATH /bin; cat | cat' | cat > received
            [[ $(sha256sum < expected) == "$(sha256sum < received)" ]]
            echo "PASS Fish binary pipeline"
        )
    )
}
fish_curl()(
    local tmp exe script
    [[ -f $out/fish.exe ]]
    tmp=$(mktemp -d "$out/curl-test.XXXXXXXX")
    trap 'rm -rf -- "$tmp"' EXIT
    "${cc[@]}" /UNATIVE /Isrc /Fo"$tmp/" tests/client-images.c src/win32-launch.c
    "$tools/lld-link.exe" /nologo /wx /incremental:no /dynamicbase /highentropyva /nxcompat \
        /guard:cf /cetcompat /subsystem:console /threads:1 /out:"$tmp/check.exe" \
        "$tmp/client-images.obj" "$tmp/win32-launch.obj" advapi32.lib bcrypt.lib ntdll.lib kernel32.lib
    (cd "$tmp"; ./check.exe)
    exe=$PWD/$out/fish.exe
    script=$(cygpath -am tests/fish-curl.fish)
    mkdir "$tmp/home" "$tmp/"$'\xe9\xa6\x99\xe6\xb8\xaf'" curl"
    export MSYS2_ENV_CONV_EXCL='PATH;HOME'
    HOME=$(cygpath -au "$tmp/home")
    export HOME TERM=xterm-256color LANG=C.UTF-8
    (
        cd "$tmp/"$'\xe9\xa6\x99\xe6\xb8\xaf'" curl"
        { printf '\000\032\377\r\n'; head -c 262144 /dev/zero; printf '\200\000end'; } > payload
        PATH=/bin "$exe" -N -P "$script"
        [[ $(sha256sum < payload) == "$(sha256sum < received)" ]]
        echo "PASS Windows curl binary stream through Native cat"
    )
)
fish_interop()(
    local tmp exe script
    [[ -f $out/interop/git/ucrt64/bin/git.exe && -f $out/interop/omf/init.fish ]] ||
        { echo 'Stage the pinned test packages with ports/fish/4.9.3/interop.py' >&2; exit 1; }
    tmp=$(mktemp -d "$out/clients.XXXXXXXX")
    trap 'rm -rf -- "$tmp"' EXIT
    exe=$PWD/$out/fish.exe
    script=$(cygpath -am tests/fish-interop.fish)
    mkdir -p "$tmp/"$'\xe9\xa6\x99\xe6\xb8\xaf'" git" "$tmp/"$'\xe9\xa6\x99\xe6\xb8\xaf'" home/.config/omf"
    export MSYS2_ENV_CONV_EXCL='PATH;HOME;OMF_PATH;OMF_CONFIG;NIXSPAN_PROMPT'
    HOME=$(cygpath -au "$tmp/"$'\xe9\xa6\x99\xe6\xb8\xaf'" home")
    OMF_PATH=$(cygpath -au "$out/interop/omf")
    NIXSPAN_PROMPT=$(cygpath -au ports/fish/4.9.3/prompt.fish)
    GIT_CEILING_DIRECTORIES=$(cygpath -aw "$out")
    export GIT_CEILING_DIRECTORIES
    export HOME OMF_PATH OMF_CONFIG="$HOME/.config/omf" NIXSPAN_PROMPT TERM=xterm-256color LANG=C.UTF-8
    (cd "$tmp/"$'\xe9\xa6\x99\xe6\xb8\xaf'" git"; PATH=/bin "$exe" -N -P "$script")
)
case ${1:-all} in
    worker-pool|pool-timing) source tests/lifecycle/worker-pool.sh ;;
    session-daemon) source tests/lifecycle/session-daemon.sh ;;
    shared-pool) source tools/shared-pool.sh ;;
    pool-runtime) source tools/package-runtime.sh pool-only ;;
    package-runtime) source tools/package-runtime.sh ;;
    packages) source tools/packages/windows.sh ;;
    profile-libc) source tests/profile-libc/build.sh ;;
    profile-abc) source tests/profile-libc/abc.sh ;;
    profile-prompt) source tests/profile-prompt/build.sh ;;
    generic-warm) source tests/lifecycle/generic-warm.sh ;;
    creation) source tests/lifecycle/creation.sh ;;
    lifecycle|prompt-timing) source tests/lifecycle/build.sh ;;
    precreate) source tests/lifecycle/precreate.sh ;;
    fish-curl) fish_curl ;;
    fish-interop) fish_interop ;;
    fish-bench) source ports/fish/4.9.3/benchmark.sh ;;
    fish-shell) fish_shell ;;
    bash|bash-clients) bash_shell "$1" ;;
    fish-cargo) unset NIXSPAN_TEST_PIPELINE; runtime; core; shell; fish_cargo ;;
    fish-pipeline)
        [[ -f $out/utils/cat.exe && -f $out/utils/grep.exe ]] || { echo "Run llvm.cmd utils first" >&2; exit 1; }
        export NIXSPAN_TEST_PIPELINE=1
        runtime; core; shell; fish_cargo ;;
    fish-probe) runtime; core; shell; fish_probe ;;
    tty) runtime; core; shell; tty_test ;;
    sdk) runtime ;;
    cross-sdk) runtime; source tools/cross/export.sh ;;
    posix-sdk) runtime; source tools/cross/windows.sh ;;
    core) core ;;
    memory) memory ;;
    filesystem) filesystem ;;
    process) process ;;
    shell) shell ;;
    libc) libc ;;
    awk|awk-check) source ports/awk/20261106/build.sh ;;
    console-ports) source tools/console-ports.sh ;;
    utility-shells) source tools/utility-shells.sh; utility_shells ;;
    slow-start)
        source tools/utility-shells.sh
        out=build/clang/slow-start
        utility_shells /FItests/lifecycle/slow-start.h
        python.exe -B tests/lifecycle/slow-start.py
        ;;
    utils) runtime; source ports/utils/build.sh; utils ;;
    all) runtime; core; memory; filesystem; process; shell; libc ;;
    *) exit 2 ;;
esac
