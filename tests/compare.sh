set -euo pipefail
cd -P "$(dirname "$0")/.."
if [[ ${NX_BENCH_STREAM:-} != 1 ]]; then
    log=$(mktemp)
    trap 'rm -f -- "$log"' EXIT
    NX_BENCH_STREAM=1 bash tests/compare.sh "$@" > "$log" 2>&1 || {
        rc=$?
        printf 'ERROR compare %s exit %d %s\n' "${1:-check}" "$rc" "$(tail -1 "$log" | cut -c1-160)" >&2
        exit "$rc"
    }
    if [[ ${1:-check} != check ]]; then
        python=python3
        if [[ $OSTYPE == msys* ]]; then python=python.exe; fi
        "$python" -B tests/native-report.py "$OSTYPE $1" < "$log"
    fi
    exit 0
fi
export PATH=/usr/bin:/bin
if [[ $EUID == 0 || $(id -u) == 0 ]]; then exit 3; fi
mode=${1:-check}
case "$mode" in check|bench|alloc|fs|process|fd|libc) ;; *) exit 2 ;; esac
flags=(-std=c17 -D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=200809L -O2 -Wall -Wextra -Werror -fstack-protector-strong)
case "$OSTYPE" in
    linux*)
        dest=$(mktemp -d /tmp/renew.XXXXXXXX)
        ;;
    msys*|cygwin*)
        mkdir -p build
        dest=$(mktemp -d build/msys.XXXXXXXX)
        dest=$(cd "$dest" && pwd -P)
        sdk="$(pwd -P)/build/msys-sdk/usr"
        if [[ -x "$sdk/bin/gcc.exe" ]]; then
            export PATH="$sdk/bin:/usr/bin"
            flags+=("-B$sdk/bin/" "-B$sdk/lib/" -isystem "$sdk/include" -isystem "$sdk/include/w32api" "-L$sdk/lib" "-L$sdk/lib/w32api")
        fi
        ;;
    *) exit 2 ;;
esac
trap 'rm -rf -- "$dest"' EXIT
printf '%s uid=%s gcc=%s dir=%s\n' "$(uname -sr)" "$(id -u)" "$(gcc -dumpfullversion)" "$dest"
if [[ $mode == libc ]]; then
    gcc "${flags[@]}" -fno-builtin -DLIBC_BENCH tests/libc-test.c tests/metrics-posix.c -o "$dest/libc-test.exe"
    cd "$dest"
    ./libc-test.exe
    exit 0
fi
if [[ $mode == fd ]]; then
    gcc "${flags[@]}" -DFD_BENCH tests/fd-test.c tests/nsh/jobs.c tests/metrics-posix.c -o "$dest/fd-test.exe"
    cd "$dest"
    mkdir bin
    cp -- fd-test.exe bin/target.exe
    ./fd-test.exe
    exit 0
fi
if [[ $mode == process ]]; then
    gcc "${flags[@]}" -DPROCESS_BENCH tests/process-test.c tests/metrics-posix.c -o "$dest/process-test.exe"
    cd "$dest"
    mkdir bin
    cp -- process-test.exe bin/target.exe
    ./process-test.exe "two words" "" 'a"b' 'end\' ''$'\xe6\xb8\xac\xe8\xa9\xa6'''
    exit 0
fi
if [[ $mode == fs ]]; then
    gcc "${flags[@]}" -DFS_BENCH tests/fs-test.c tests/metrics-posix.c -o "$dest/fs-test.exe"
    mkdir "$dest/work"
    cd "$dest"
    ./fs-test.exe
    exit 0
fi
gcc "${flags[@]}" tests/fork.c -o "$dest/fork.exe"
gcc "${flags[@]}" tests/check-main.c tests/check.c -o "$dest/check.exe"
gcc "${flags[@]}" tests/bench.c tests/metrics-posix.c -o "$dest/bench.exe"
"$dest/fork.exe"
"$dest/check.exe"
gcc "${flags[@]}" tests/alloc.c -o "$dest/alloc.exe"
"$dest/alloc.exe"
if [[ $mode == alloc ]]; then
    gcc "${flags[@]}" -DALLOC_BENCH tests/bench.c tests/metrics-posix.c -o "$dest/alloc-bench.exe"
    "$dest/alloc-bench.exe"
fi
if [[ $mode == bench ]]; then
    "$dest/bench.exe"
fi
