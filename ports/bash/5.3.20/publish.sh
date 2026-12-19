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
    local dir=$1 file name
    shopt -s dotglob nullglob
    [[ -d $dir && ! -L $dir && -d $dir/bin && ! -L $dir/bin ]] || return 1
    for file in "$dir"/*; do
        case ${file##*/} in
            bin) continue ;;
            bash.exe|sbase-LICENSE) [[ -f $file && ! -L $file ]] || return 1 ;;
            *) return 1 ;;
        esac
    done
    for file in "$dir"/bin/*; do
        [[ -f $file && ! -L $file ]] || return 1
        for name in bash "${sbase_programs[@]}"; do
            [[ ${file##*/} == "$name.exe" ]] && continue 2
        done
        return 1
    done
)

publish_bash()(
    local package=$1 shell=$2 manifest=$3 previous= name
    local -a files=(sbase-LICENSE bash.exe bin/bash.exe)
    for name in "${sbase_programs[@]}"; do files+=("bin/$name.exe"); done
    bash_package_entries "$package" || { echo "Unexpected staged Bash entry" >&2; exit 1; }
    (cd "$package" && sha256sum -b -- "${files[@]}") > "$manifest" || exit 1
    if [[ -e $shell || -L $shell ]]; then
        bash_package_entries "$shell" || { echo "Unexpected installed Bash entry" >&2; exit 1; }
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
