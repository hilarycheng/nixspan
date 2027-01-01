if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../tools/quiet-build.sh" "$0" "$@"
fi
# Single package list for the Native build and the standalone Bash installation.
utility_programs=(true false echo cat pwd wc mkdir rm ls cp mv touch rmdir
                basename dirname unlink head tail rev uniq printenv sleep
                paste cut tr expand unexpand fold comm join cmp split strings tsort pathchk sort find grep uname sed
                date hostname whoami ps reset clear tty stty kill pgrep pkill top htop
                which env printf xargs yes seq tee time timeout watch nohup
                ln readlink realpath stat du df tree file mktemp chmod chown
                diff patch less more column nl tac xxd od base64 rg fd fzf vim nvim dos2unix unix2dos 7z
                id groups uptime free nproc lsof curl wget ping nc telnet
                tar gzip gunzip zip unzip xz unxz xzcat xzdec lzmadec lzmainfo brotli zstd unzstd zstdcat
                groff troff grotty tbl preconv eqn pic soelim
                md5sum sha256sum
                arch b2sum base32 basenc cksum csplit dd dir dircolors fmt install logname numfmt pr
                sha1sum sha224sum sha384sum sha512sum shuf sum test truncate vdir)

utility_licenses=(COPYING.coreutils COPYING.diffutils COPYING.find COPYING.grep COPYING.sed COPYING.rev COPYING.binutils COPYING.column COPYING.file COPYING.more COPYING.xxd COPYING.tree COPYING.which COPYING.procps COPYING.LIB.procps)

source ports/coreutils/9.7/build.sh
source ports/procps-ng/4.0.4/build.sh

# Nixspan-specific tools share the Native ABI, packaging and loader checks.
local_source(){
    if [[ " ${gnu_programs[*]} " == *" $1 "* ]]; then echo gnu; return; fi
    if [[ " ${external_programs[*]} " == *" $1 "* ]]; then echo upstream; return; fi
    case $1 in
        ps|top|free|pgrep|pkill) echo procps ;;
        lsof) echo lsof ;;
        clear) echo terminal ;;
        reset) echo reset ;;
        tar|gzip|gunzip|zip|unzip|xz|unxz|xzcat|xzdec|lzmadec|lzmainfo|brotli|zstd|unzstd|zstdcat) echo console ;;
        groff|troff|grotty|tbl|preconv|eqn|pic|soelim) echo console ;;
        curl|wget|ping|nc|telnet|htop) echo console ;;
        diff|patch|less|rg|fd|fzf|vim|nvim|dos2unix|unix2dos|7z) echo console ;;
        xargs|time|timeout|watch) echo run ;;
        *) return 1 ;;
    esac
}

compile_local(){
    local source_name
    source_name=$(local_source "$1") || return 1
    if [[ $source_name == gnu || $source_name == upstream || $source_name == procps ]]; then
        return 0
    fi
    "${cc[@]}" "${platform[@]}" /DNX_NAME=\"$1\" /Fo"$obj/$1.o" "ports/utils/$source_name.c"
}

port_libs(){
    libs=()
    case $(local_source "$1" || true) in
        procps)
            if [[ $1 == top ]]; then libs+=("$obj/top.lib"); fi
            if [[ $1 == free || $1 == pgrep || $1 == pkill ]]; then
                # Match the SDK regex_t layout used by the procps headers.
                libs+=("$obj/$1-name.obj" "$out/obj/regex.obj" "$obj/selection.lib")
            fi
            libs+=("$obj/procps.lib" "$obj/gnu.lib") ;;
        upstream)
            case $1 in
                more) libs+=("$obj/more-terminal.obj") ;;
                strings) libs+=("$obj/binutils.lib") ;;
                cmp) libs+=("$obj/diffutils.lib") ;;
                grep) libs+=("$obj/grep.lib" "$obj/diffutils.lib") ;;
                sed|find|tree|which|column|file) libs+=("$obj/$1.lib") ;;
            esac
            libs+=("$obj/gnu.lib") ;;
        gnu)
            case $1 in
                arch) libs+=("$obj/uname.o") ;;
                dir|vdir) libs+=("$obj/ls.o") ;;
            esac
            libs+=("$obj/gnu.lib") ;;
    esac
}

utils()(
    local native=$out/utils obj=$out/obj/utils name
    [[ ! -L $obj && ! -L $native && ! -L build/upstream ]]
    mkdir -p "$obj" "$native" build/upstream
    # Console adapters link directly against the SDK and need no GNU objects.
    local need_gnu=0
    for name in ${NX_UTILS:-"${utility_programs[@]}"}; do
        case $(local_source "$name") in
            gnu|upstream|procps) need_gnu=1; break ;;
        esac
    done
    if (( need_gnu )); then gnu_prepare; fi
    if [[ -z ${NX_UTILS:-} || " $NX_UTILS " =~ [[:space:]](ps|top|pgrep|pkill|free)[[:space:]] ]]; then
        procps_prepare
    fi
    if declare -F sdk_component >/dev/null; then sdk_component utilities; fi
    local jobs=() pid failed=0
    for name in "${utility_programs[@]}"; do
        local_source "$name" >/dev/null || { echo "Missing recipe for $name" >&2; exit 1; }
        [[ " ${NX_UTILS:-} " == *" $name "* || -z ${NX_UTILS:-} ]] || continue
        compile_local "$name"
        local libs
        port_libs "$name"
        (
            NIXSPAN_TOOL_MODULES=1 link_native "$name" "$obj/$name.o" "${libs[@]}" || exit 1
            echo "$name OK"
        ) &
        jobs+=("$!")
        if (( ${#jobs[@]} >= ${NIXSPAN_JOBS:-4} )); then
            for pid in "${jobs[@]}"; do wait "$pid" || failed=1; done
            (( failed == 0 )) || exit 1
            jobs=()
        fi
    done
    for pid in "${jobs[@]}"; do wait "$pid" || failed=1; done
    exit "$failed"
)
