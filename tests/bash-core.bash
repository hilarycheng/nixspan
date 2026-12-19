# Run with Bash --noprofile --norc in a fresh disposable directory.
case "$BASH_VERSION" in 5.3.20\(*\)-release) ;; *) exit 10 ;; esac
case "$MACHTYPE" in x86_64-pc-windows-msvc) ;; *) exit 11 ;; esac
case "$PWD" in /[a-z]/*) ;; *) exit 12 ;; esac
printf 'Bash %s %s\n' "$BASH_VERSION" "$MACHTYPE"
printf '%s\n' '香港 目錄' | (IFS= read -r text && test "$text" = '香港 目錄') || exit 13
printf '%s\n' first | (IFS= read -r text && test "$text" = first && exit 37)
test "$?" = 37 || exit 14
# Keep the status of every stage even with pipefail disabled.
false | true
[[ $? == 0 && ${PIPESTATUS[*]} == "1 0" ]] || exit 22
set -o pipefail || exit 23
(exit 17) | (exit 23) | true
[[ $? == 23 && ${PIPESTATUS[*]} == "17 23 0" ]] || exit 24
set +o pipefail
printf 'PASS Bash builtin PIPESTATUS and rightmost failing stage\n'
set -C
printf '%s\n' '香港 目錄' > core-roundtrip.txt || exit 15
IFS= read -r result < core-roundtrip.txt || exit 16
test "$result" = '香港 目錄' || exit 17
(printf bad > core-roundtrip.txt) 2>&1 && exit 18
IFS= read -r result < core-roundtrip.txt || exit 19
test "$result" = '香港 目錄' || exit 20
false
test "$?" = 1 || exit 21
printf 'PASS Bash script, builtins, pipe status and noclobber\n'
exit 37
