# Sourced by tools/llvm.sh. Build and measure from a non-elevated Windows session.
# Use the installed MSYS2 runtime with a private copy of the same upstream Fish.
set -euo pipefail
runs=${NIXSPAN_BENCH_RUNS:-99}
repeat=${NIXSPAN_BENCH_REPEAT:-1}
[[ $runs =~ ^[1-9][0-9]?$ && $repeat =~ ^[1-9][0-9]?$ ]] || exit 2
exe=$(fish_test_image)
[[ -f $exe && -f $out/interop/omf/init.fish && -f $out/interop/git/ucrt64/bin/git.exe ]]
"${cc[@]}" /UNATIVE /MD /Fo"$obj/fish-bench.obj" tests/fish-bench.c
"$tools/lld-link.exe" /nologo /wx /incremental:no /dynamicbase /highentropyva /nxcompat \
    /guard:cf /cetcompat /subsystem:console /include:wmain /out:"$out/fish-bench.exe" \
    "$obj/fish-bench.obj" kernel32.lib psapi.lib msvcrt.lib
work=$(mktemp -d "$out/prompt.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
mkdir -p "$work"/{reference,home/.config/omf,'plain/'$'\xe9\xa6\x99\xe6\xb8\xaf'' git'} build/upstream
reference(){
    local file=$1 digest=$2 member=$3 cache=build/upstream/$1
    [[ ! -L $cache ]]
    if [[ ! -f $cache ]]; then
        curl -fsSL --proto '=https' --proto-redir '=https' --retry 2 --remove-on-error \
            "https://repo.msys2.org/msys/x86_64/$file" -o "$cache"
    fi
    echo "$digest  $cache" | sha256sum -c -
    bsdtar -xf "$cache" -C "$work/reference" "$member"
}
reference fish-4.9.3-1-x86_64.pkg.tar.zst \
    0e209f9ad7edf5f4d1cc325142add7eb5ff94e8b13c6745438276e320bf297e5 usr/bin/fish.exe
reference libpcre2_32-10.49-1-x86_64.pkg.tar.zst \
    0de7784c615309bf05565c5963741cee43ba440187871bb29c88ca4e26000fb4 usr/bin/msys-pcre2-32-0.dll

runner=$PWD/$out/fish-bench.exe
git_dir=$PWD/$out/interop/git/ucrt64/bin
msys_path="$(cygpath -aw "$git_dir");$(cygpath -aw /usr/bin);$SYSTEMROOT\\System32"
declare -A engines
engines[nixspan]=$(cygpath -aw "$exe")
engines[msys2]=$(cygpath -aw "$work/reference/usr/bin/fish.exe")
sha256sum "$exe" "$work/reference/usr/bin/fish.exe" /usr/bin/msys-2.0.dll "$git_dir/git.exe"
(
    unset SSH_CLIENT SSH_TTY GIT_DIR GIT_WORK_TREE GIT_INDEX_FILE GIT_COMMON_DIR
    export MSYS2_ENV_CONV_EXCL='PATH;HOME;OMF_PATH;OMF_CONFIG;NIXSPAN_PROMPT;BENCH_GIT_BIN'
    export BENCH_GIT_BIN=$git_dir
    HOME=$(cygpath -au "$work/home")
    OMF_PATH=$(cygpath -au "$out/interop/omf")
    NIXSPAN_PROMPT=$(cygpath -au ports/fish/4.9.3/prompt.fish)
    GIT_CEILING_DIRECTORIES=$(cygpath -aw "$work")
    export HOME OMF_PATH OMF_CONFIG="$HOME/.config/omf" NIXSPAN_PROMPT GIT_CEILING_DIRECTORIES
    export NIXSPAN_GIT_PROMPT=1
    export TERM=xterm-256color LANG=C.UTF-8 GIT_CONFIG_NOSYSTEM=1 GIT_CONFIG_GLOBAL=NUL GIT_TERMINAL_PROMPT=0
    cd "$work/plain"
    (
        cd ''$'\xe9\xa6\x99\xe6\xb8\xaf'' git'
        "$git_dir/git.exe" init -q -b bench-branch
        echo base > tracked.txt
        for i in {1..100}; do echo "$i" > "file $i"; done
        "$git_dir/git.exe" add -- .
        "$git_dir/git.exe" -c user.name=Nixspan -c user.email=test@example.invalid commit -qm base
    )
    for ((i=-9; i<=runs; i++)); do
        order=(nixspan msys2)
        if ((i%2==0)); then order=(msys2 nixspan); fi
        for theme in omf light; do
            for engine in "${order[@]}"; do
                child_path=/bin
                if [[ $engine == msys2 ]]; then child_path=$msys_path; fi
                "$git_dir/git.exe" -C ''$'\xe9\xa6\x99\xe6\xb8\xaf'' git' update-index --refresh
                if (( i <= 0 )); then
                    PATH=$child_path "$runner" "$engine" "$theme" 1 "$repeat" "${engines[$engine]}" >/dev/null
                else
                    PATH=$child_path "$runner" "$engine" "$theme" "$i" "$repeat" "${engines[$engine]}"
                fi
            done
        done
    done
) | python.exe -B tests/fish-bench.py --runs "$runs" --repeat "$repeat"
