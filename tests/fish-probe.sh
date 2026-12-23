set -euo pipefail
cd "$1"
tmp=$(mktemp -d fish-test.XXXXXXXX)
trap 'rm -rf -- "$tmp"' EXIT
mkdir -p "$tmp/香港 path/bin"
cp utils/{tty-test,fish-probe,echo,false,grep,pwd}.exe "$tmp/香港 path/bin/"
(
    cd "$tmp/香港 path"
    bin=$(cygpath -am bin)
    check(){
        local status=0 actual
        ../../nsh.exe --path "$bin" -c "$1" > out 2> err || status=$?
        if IFS= read -r -d '' actual < out || [[ -s err || $status != "$2" || $actual != "${3-}" ]]; then
            echo "FAIL $1 (status $status, expected $2)" >&2
            cat out err >&2
            exit 1
        fi
        echo "PASS $1"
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
    check 'fish-probe --width 香港A' 0 $'5\r\n'
    check 'fish-probe --width ""' 0 $'0\r\n'
    check 'fish-probe --wid 香港A' 2
    check 'fish-probe --exec' 2
    check 'fish-probe --exec echo.exe "香港 測試"' 0 $'香港 測試\r\n'
    check 'fish-probe --exec false.exe' 1
    check 'fish-probe --exec missing-fish-test.exe' 126
    check 'fish-probe --exec echo.exe "香港 fish" | grep fish' 0 $'香港 fish\r\n'
)
