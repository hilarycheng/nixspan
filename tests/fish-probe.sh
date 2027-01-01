if [[ ${NX_TEST_STREAM:-} != 1 ]]; then
    export NX_TEST_STREAM=1
    exec bash "$(dirname "$0")/../tools/quiet-build.sh" "$0" "$@"
fi
set -euo pipefail
cd "$1"
tmp=$(mktemp -d fish-test.XXXXXXXX)
trap 'rm -rf -- "$tmp"' EXIT
mkdir -p "$tmp/"$'\xe9\xa6\x99\xe6\xb8\xaf'" path/bin"
cp utils/{tty-test,fish-probe,echo,false,grep,pwd}.exe "$tmp/"$'\xe9\xa6\x99\xe6\xb8\xaf'" path/bin/"
(
    cd "$tmp/"$'\xe9\xa6\x99\xe6\xb8\xaf'" path"
    bin=$(cygpath -am bin)
    check(){
        local status=0 actual
        ../../nsh.exe --path "$bin" -c "$1" > out 2> err || status=$?
        if IFS= read -r -d '' actual < out || [[ -s err || $status != "$2" || $actual != "${3-}" ]]; then
            echo "FAIL $1 (status $status, expected $2)" >&2
            cat out err >&2
            exit 1
        fi
        :
    }
    check 'tty-test pipe' 0
    check 'tty-test poll' 0
    check 'echo.exe abc | fish-probe --poll' 0 $'Native Fish FdReadableSet OK\r\n'
    check 'echo.exe xyz | fish-probe --poll' 12
    check 'echo.exe a | fish-probe --poll' 11
    check 'fish-probe --tty' 1
    check 'echo bytes | fish-probe --tty' 1
    check 'tty-run fish-probe --tty' 126
    check 'tty-run fish-probe --tty | cat' 2
    check 'tty-run fish-probe --tty > target' 2
    [[ ! -e target ]]
    check 'tty-run fish-probe --tty &' 2
    check 'tty-run fish-probe --tty; echo bad' 2
    check 'fish-probe --check' 0 $'fish components OK\r\n'
    check 'pwd.exe -P' 0 "$PWD"$'\r\n'
    check 'fish-probe --cwd' 0 "$PWD"$'\r\n'
    check 'fish-probe --width '$'\xe9\xa6\x99\xe6\xb8\xaf''A' 0 $'5\r\n'
    check 'fish-probe --width ""' 0 $'0\r\n'
    check 'fish-probe --wid '$'\xe9\xa6\x99\xe6\xb8\xaf''A' 2
    check 'fish-probe --exec' 2
    check 'fish-probe --exec echo.exe "'$'\xe9\xa6\x99\xe6\xb8\xaf'' '$'\xe6\xb8\xac\xe8\xa9\xa6''"' 0 $'\u9999\u6e2f \u6e2c\u8a66\r\n'
    check 'fish-probe --exec false.exe' 1
    check 'fish-probe --exec missing-fish-test.exe' 126
    check 'fish-probe --exec echo.exe "'$'\xe9\xa6\x99\xe6\xb8\xaf'' fish" | grep fish' 0 $'\u9999\u6e2f fish\r\n'
)
