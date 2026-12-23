# Single package list for the Native build and the standalone Bash installation.
sbase_programs=(true false echo cat pwd wc mkdir rm ls cp mv touch rmdir
                basename dirname unlink head tail rev uniq printenv sleep
                paste cut tr expand unexpand fold comm join cmp split strings tsort pathchk sort find grep uname sed
                date hostname whoami ps reset clear tty stty kill pgrep pkill top
                which env printf xargs yes seq tee time timeout watch nohup
                ln readlink realpath stat du df tree file mktemp chmod chown
                diff patch less more column nl tac xxd od base64 rg
                id groups uptime free nproc lsof curl wget ping nc
                tar gzip gunzip zip unzip xz md5sum sha256sum)

source ports/coreutils/9.7/build.sh
source ports/procps-ng/4.0.4/build.sh

# Nixspan-specific tools share the Native ABI, packaging and loader checks.
local_source(){
    if [[ " ${gnu_programs[*]} " == *" $1 "* ]]; then echo gnu; return; fi
    case $1 in
        ps|top) echo procps ;;
        kill|pgrep|pkill|lsof) echo ps ;;
        clear) echo terminal ;;
        reset) echo reset ;;
        tar|gzip|gunzip|zip|unzip|xz) echo console ;;
        id|uptime|free) echo system ;;
        curl|wget|ping|nc) echo console ;;
        diff|patch|less|more|rg) echo console ;;
        column|nl|tac|xxd|od|base64) echo text ;;
        ln|readlink|realpath|stat|du|df|tree|file|mktemp) echo files ;;
        which|env|xargs|time|timeout|watch|nohup) echo run ;;
        printf|seq) echo output ;;
        *) return 1 ;;
    esac
}

compile_local(){
    local source_name
    source_name=$(local_source "$1") || return 1
    if [[ $source_name == gnu || $source_name == procps ]]; then
        if [[ $obj != "$2" ]]; then cp "$obj/$1.o" "$2/$1.o"; fi
        return 0
    fi
    "${cc[@]}" "${platform[@]}" /DNX_NAME=\"$1\" /Fo"$2/$1.o" "ports/sbase/0.1/$source_name.c"
}

port_libs(){
    libs=()
    case $(local_source "$1" || true) in
        procps)
            if [[ $1 == top ]]; then libs+=("$obj/top.lib"); fi
            libs+=("$obj/procps.lib" "$obj/gnu.lib") ;;
        gnu) libs=("$obj/gnu.lib") ;;
    esac
}

utils()(
    local native=$out/sbase obj=$out/obj/utils name
    mkdir -p "$obj" "$native"
    gnu_prepare
    if [[ -z ${NX_UTILS:-} || " $NX_UTILS " == *" ps "* || " $NX_UTILS " == *" top "* ]]; then procps_prepare; fi
    for name in "${sbase_programs[@]}"; do
        local_source "$name" >/dev/null || continue
        [[ " ${NX_UTILS:-} " == *" $name "* || -z ${NX_UTILS:-} ]] || continue
        compile_local "$name" "$obj"
        local libs
        port_libs "$name"
        NIXSPAN_TOOL_MODULES=1 link_native "$name" "$obj/$name.o" "${libs[@]}"
        echo "$name OK"
    done
)

sbase()(
    local src=build/upstream/sbase-0.1
    local archive=$src.tar.gz
    local hash=86f6bb67bcc7df3ba7a3f11da72eaeb2cf58c23e9a35a7dbcd316395d934c634
    # Keep upstream true.exe and its object separate from the nsh helper.
    local obj=$out/obj/sbase native=$out/sbase
    local dir name
    for dir in build/upstream "$src" "$obj" "$native"; do
        [[ ! -L $dir ]]
        mkdir -p "$dir"
    done
    [[ ! -L $archive ]]
    if [[ ! -f $archive ]]; then
        curl -fsSL --proto '=https' --retry 2 --remove-on-error "https://dl.suckless.org/sbase/${archive##*/}" -o "$archive"
    fi
    echo "$hash  $archive" | sha256sum -c -
    if [[ ${NIXSPAN_TOOL_MODULES:-0} != 1 ]]; then
        bsdtar -xf "$archive" -C build/upstream
    fi

    # Each build uses a fresh tree. The extracted reference tree stays pristine.
    local work recipe port source
    work=$(mktemp -d "$obj/work.XXXXXXXX")
    trap 'rm -rf -- "$work"' EXIT
    source tools/host/make-patch.sh
    recipe=ports/sbase/0.1
    bsdtar -xf "$archive" -C "$work"
    source=$work/sbase-0.1
    cp "$source/LICENSE" "$native/LICENSE"
    local change
    for change in ls-win64 ls-metadata ls-color sed-bounds date-format touch-utc hostname-short; do
        "$work/usr/bin/patch.exe" --batch --forward --fuzz=0 -p1 -d "$source" < "$recipe/$change.patch"
    done
    printf '%s\n' '_Noreturn void eprintf(const char *,...);' > "$work/fatal.h"
    port=$(cygpath -am "$recipe")
    # Batch independent tools so doubling the package does not serialize
    # every compiler, linker and PE check. Reap all children before cleanup.
    gnu_prepare
    procps_prepare
    local upstream=() jobs=()
    wait_tools(){
        local pid failed=0
        for pid in "${jobs[@]}"; do wait "$pid" || failed=1; done
        jobs=()
        return "$failed"
    }
    for name in "${sbase_programs[@]}"; do
        if local_source "$name" >/dev/null; then
            compile_local "$name" "$source" &
            jobs+=("$!")
            if (( ${#jobs[@]} == 4 )); then wait_tools; fi
        else
            upstream+=("$name.o")
        fi
    done
    wait_tools
    # Use the upstream compile and archive rules. Native PE linking needs
    # Nixspan's entry point, import checks and per-program linker maps.
    "$work/usr/bin/make.exe" -s -j4 -C "$source" -f "$port/nixspan.mk" \
        NX_SDK="$(cygpath -am "$sys/include")" NX_PORT="$port" NX_FATAL="$(cygpath -am "$work/fatal.h")" \
        libutf.a libutil.a "${upstream[@]}"
    "${cc[@]}" /I"$sys/include" /I"$recipe" /I"$source" /FI"$work/fatal.h" /DPATH_MAX=12288 \
        /Fo"$work/" "$recipe"/{copy-check,find-nt,ls-nt,rm-nt,util-nt}.c
    "$tools/llvm-lib.exe" /out:"$work/adapters.lib" "$work"/{copy-check,find-nt,ls-nt,util-nt}.obj
    link_program(){
        local name=$1
        # Recursive cp keeps three PATH_MAX buffers per level. Reserve stack on demand.
        local extra=() libs
        port_libs "$name"
        if [[ $name == rm ]]; then extra+=("$work/rm-nt.obj"); fi
        if [[ $name == cp || $name == mv || $name == ls ]]; then extra+=(/stack:8388608); fi
        if ! local_source "$name" >/dev/null; then
            libs+=("$source/libutil.a" "$source/libutf.a" "$work/adapters.lib")
        fi
        NIXSPAN_TOOL_MODULES=1 link_native "$name" "$source/$name.o" "${libs[@]}" "${extra[@]}"
        awk -v port="$(local_source "$name" || true)" -v program="$name" '
            BEGIN {
                want["nx_tool_v1"]="crt0.obj"
                want["main"]=program ".o"
                if (port=="gnu") {
                    want["set_program_name"]="gnu:progname.c.obj"
                    if (program=="cat") want["read"]=want["write"]="libc:io.obj"
                } else {
                if (program=="rm") {
                    want["main"]="rm-nt.obj"
                    want["upstream_rm"]="rm.o"
                }
                if (program=="ls" || program=="find") {
                    want["getpwuid"]=want["getgrgid"]="libc:identity.obj"
                    want["reallocarray"]="libc:heap.obj"
                }
                if (program=="echo") want["fputs"]="libc:stream.obj"
                if (program=="cat") {
                    want["open"]="libc:fs.obj"
                    want["read"]=want["write"]="libc:io.obj"
                    want["perror"]="libc:stream.obj"
                    want["strerror"]="libc:string.obj"
                }
                if (program=="pwd") want["getcwd"]="libc:fs.obj"
                if (program=="mkdir") {want["mkdir"]="libc:fs.obj";want["umask"]="libc:identity.obj"}
                if (program=="find") {
                    want["fnmatch"]="libc:fnmatch.obj"
                    want["clock_gettime"]="libc:calendar.obj"
                    want["opendir"]=want["lstat"]="libc:fs.obj"
                }
                if (program=="cp") want["creat"]="libc:fs.obj"
                if (program=="mv") want["rename"]="libc:fs.obj"
                if (program=="touch") {
                    want["futimens"]=want["utimensat"]="libc:fs.obj"
                    want["strptime"]="libc:calendar.obj"
                }
                if (program=="rmdir" || program=="unlink") want[program]="libc:fs.obj"
                if (program=="date") want["clock_settime"]=want["strftime"]="libc:calendar.obj"
                if (program=="hostname") want["gethostname"]=want["sethostname"]="libc:identity.obj"
                if (program=="whoami") want["getpwuid"]=want["geteuid"]="libc:identity.obj"
                if (program=="basename" || program=="dirname") want[program]="libc:string.obj"
                if (program=="head" || program=="rev" || program=="uniq") want["getline"]="libc:stream.obj"
                if (program=="sleep" || program=="tail") want["sleep"]="libc:calendar.obj"
                if (program=="printenv") want["getenv"]="libc:env.obj"
                if (program=="sort") want["strtod"]=want["qsort"]="libc:convert.obj"
                if (program=="grep") {
                    want["regcomp"]=want["regexec"]="libc:regex.obj"
                    want["getline"]=want["fmemopen"]="libc:stream.obj"
                    want["strcasecmp"]="libc:string.obj"
                }
                if (program=="sed") {
                    want["regcomp"]=want["regexec"]=want["regfree"]="libc:regex.obj"
                    want["getline"]=want["ungetc"]=want["fmemopen"]="libc:stream.obj"
                }
                if (program=="cmp" || program=="split") want["getc"]="libc:stream.obj"
                if (program=="split") want["putc"]="libc:stream.obj"
                if (program=="expand" || program=="unexpand") want["strcspn"]="libc:string.obj"
                if (program=="join") want["strpbrk"]="libc:string.obj"
                if (program=="pathchk") want["strspn"]="libc:string.obj"
                if (program=="rm") {
                    want["openat"]=want["unlinkat"]=want["fstatat"]="libc:fs.obj"
                    want["fdopendir"]="libc:fs.obj"
                }
                if (program=="ls") {
                    want["opendir"]=want["readdir"]="libc:fs.obj"
                    want["strftime"]="libc:calendar.obj"
                    want["qsort"]="libc:convert.obj"
                }
                if (program=="wc") {
                    want["bsearch"]="libc:convert.obj"
                    want["printf"]="libc:format.obj"
                }
                }
            }
            $2 in want && $4==want[$2] { delete want[$2] }
            END {
                for (symbol in want) {
                    print program, "expected", symbol, "from", want[symbol] > "/dev/stderr"
                    failed=1
                }
                exit failed
            }
        ' "$obj/$name.map"
        echo "$name.exe imports ntdll.dll"
    }
    for name in "${sbase_programs[@]}"; do
        link_program "$name" &
        jobs+=("$!")
        if (( ${#jobs[@]} == 4 )); then wait_tools; fi
    done
    wait_tools
)
