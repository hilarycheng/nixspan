# Sourced by tools/llvm.sh. The package and destination share one build volume.
rename_bash_package(){
    if [[ $OSTYPE == msys* || $OSTYPE == cygwin* ]]; then
        # Directory.Move refuses cross-volume copies. Keep paths out of the
        # PowerShell program text, including spaces and shell metacharacters.
        local src dst
        src=$(cygpath -aw "$1") || return 1
        dst=$(cygpath -aw "$2") || return 1
        NIXSPAN_BASH_FROM="$src" NIXSPAN_BASH_TO="$dst" powershell.exe -NoProfile -NonInteractive \
            -Command '$ErrorActionPreference="Stop"; [IO.Directory]::Move($env:NIXSPAN_BASH_FROM,$env:NIXSPAN_BASH_TO)'
    else
        mv -T --no-copy -- "$1" "$2"
    fi
}

# Only the pinned recipe defines which entries can appear in the command path.
bash_package_entries()(
    local dir=$1 clients=${2:-0} file name links count
    local -a programs=(bash "${utility_programs[@]}") images=()
    [[ $clients == 0 || $clients == 1 ]] || return 1
    if [[ $clients == 1 ]]; then programs+=(nc telnet curl); fi
    shopt -s dotglob nullglob
    [[ -d $dir && ! -L $dir && -d $dir/bin && ! -L $dir/bin ]] || return 1
    for file in "$dir"/*; do
        case ${file##*/} in
            bin) continue ;;
            ports)
                [[ $clients == 1 && -d $file && ! -L $file ]] || return 1
                for name in "$file"/*; do
                    [[ -f $name && ! -L $name ]] || return 1
                    case ${name##*/} in
                        nc.exe|telnet.exe) images+=("$name") ;;
                        busybox-LICENSE) ;;
                        *) return 1 ;;
                    esac
                done ;;
            COPYING.*)
                [[ -f $file && ! -L $file ]] || return 1
                [[ " ${utility_licenses[*]} " == *" ${file##*/} "* ]] || return 1 ;;
            bash.exe)
                [[ -f $file && ! -L $file ]] || return 1
                if [[ ${file##*/} == bash.exe ]]; then images+=("$file"); fi ;;
            *) return 1 ;;
        esac
    done
    for file in "$dir"/bin/*; do
        [[ -f $file && ! -L $file ]] || return 1
        images+=("$file")
        for name in "${programs[@]}"; do
            [[ ${file##*/} == "$name.exe" ]] && continue 2
            [[ $name != bash && ${file##*/} == "$name.nx.dll" ]] && continue 2
        done
        return 1
    done
    # The launcher refuses images with another link, even when hashes match.
    # Query the whole package in one host process before either rename.
    if (( ${#images[@]} )); then
        links=$(stat -c %h -- "${images[@]}") || return 1
        while IFS= read -r count; do [[ $count == 1 ]] || return 1; done <<< "$links"
    fi
)

publish_bash()(
    local package=$1 shell=$2 manifest=$3 clients=${4:-0} previous= name
    local -a files=("${utility_licenses[@]}" bash.exe bin/bash.exe)
    for name in "${utility_programs[@]}"; do files+=("bin/$name.exe" "bin/$name.nx.dll"); done
    if [[ $clients == 1 ]]; then
        files+=(bin/{nc,telnet,curl}.{exe,nx.dll} ports/nc.exe ports/telnet.exe ports/busybox-LICENSE)
    fi
    bash_package_entries "$package" "$clients" || { echo "Unexpected staged Bash entry" >&2; exit 1; }
    (cd "$package" && sha256sum -b -- "${files[@]}") > "$manifest" || exit 1
    if [[ -e $shell || -L $shell ]]; then
        bash_package_entries "$shell" "$clients" || { echo "Unexpected installed Bash entry" >&2; exit 1; }
        if (cd "$shell" && sha256sum --check --status -) < "$manifest"; then
            echo "PASS installed Bash package hashes (unchanged)"
            exit 0
        fi
        # Windows may refuse a rename while an image is in use. Do not replace
        # individual executables or copy across volumes on a failed rename.
        previous=$(mktemp -d "$shell.previous.XXXXXXXX") || exit 1
        if ! rename_bash_package "$shell" "$previous/package"; then
            rmdir "$previous"
            exit 1
        fi
        echo "Previous Bash package retained in $previous/package"
    fi
    if ! rename_bash_package "$package" "$shell"; then
        if [[ -n $previous && ! -e $shell && ! -L $shell ]]; then
            rename_bash_package "$previous/package" "$shell" || exit 1
            rmdir "$previous"
        fi
        exit 1
    fi
    (cd "$shell" && sha256sum --check --status -) < "$manifest" || exit 1
    echo "PASS installed Bash package hashes"
)
