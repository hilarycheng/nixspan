# Run with Bash --noprofile --norc in a fresh disposable directory.
case "$BASH_VERSION" in 5.3.20\(*\)-release) ;; *) exit 10 ;; esac
case "$MACHTYPE" in x86_64-pc-windows-msvc) ;; *) exit 11 ;; esac
case "$PWD" in /[a-z]/*) ;; *) exit 12 ;; esac
printf 'Bash %s %s\n' "$BASH_VERSION" "$MACHTYPE"
printf '%s\n' ''$'\xe9\xa6\x99\xe6\xb8\xaf'' '$'\xe7\x9b\xae\xe9\x8c\x84''' | (IFS= read -r text && test "$text" = ''$'\xe9\xa6\x99\xe6\xb8\xaf'' '$'\xe7\x9b\xae\xe9\x8c\x84''') || exit 13
printf '%s\n' first | (IFS= read -r text && test "$text" = first && exit 37)
test "$?" = 37 || exit 14
set -C
printf '%s\n' ''$'\xe9\xa6\x99\xe6\xb8\xaf'' '$'\xe7\x9b\xae\xe9\x8c\x84''' > core-roundtrip.txt || exit 15
IFS= read -r result < core-roundtrip.txt || exit 16
test "$result" = ''$'\xe9\xa6\x99\xe6\xb8\xaf'' '$'\xe7\x9b\xae\xe9\x8c\x84''' || exit 17
(printf bad > core-roundtrip.txt) 2>&1 && exit 18
IFS= read -r result < core-roundtrip.txt || exit 19
test "$result" = ''$'\xe9\xa6\x99\xe6\xb8\xaf'' '$'\xe7\x9b\xae\xe9\x8c\x84''' || exit 20
false
test "$?" = 1 || exit 21
printf 'PASS Bash script, builtins, pipe status and noclobber\n'
exit 37
