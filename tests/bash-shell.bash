# The standalone console starts GNU Bash in a fresh working directory.
case "$BASH_VERSION" in 5.3.20\(*\)-release) ;; *) exit 30 ;; esac
test "$PATH" = /bin && test "$PWD" = "$HOME" && test -z "$HISTFILE" || exit 31
test "$(command -v cat)" = /bin/cat || exit 32
test "$(command pwd)" = "$PWD" || exit 33
test "$(printf '%s\n' skip '"$'\xe9\xa6\x99\xe6\xb8\xaf'" test' | cat | grep "$'\xe9\xa6\x99\xe6\xb8\xaf'")" = ''$'\xe9\xa6\x99\xe6\xb8\xaf'' test' || exit 34
printf '%s\n' first | grep missing
test "$?" = 1 || exit 35
test "$(bash -c 'echo NESTED | grep NES | cat')" = NESTED || exit 36
test "$(command echo 'a b' '' 'c"d' 'e\')" = 'a b  c"d e\' || exit 37
export NIXSPAN_VALUE=''$'\xe6\x9c\x89'' '$'\xe7\xa9\xba\xe6\xa0\xbc'''
test "$(printenv NIXSPAN_VALUE)" = "$NIXSPAN_VALUE" || exit 38
test -x /bin/ls && test -x /bin/ls.exe || exit 39
test -r /bin/ls && exit 40
test -w /bin/ls && exit 41
test -x /bin/../ls && exit 42
test -x /bin/cat:other && exit 43
# Even the process performing lookup cannot read or change an installed command.
denied=$( (IFS= read -r value < /bin/ls) 2>&1 ) && exit 44
case "$denied" in *'/bin/ls: Permission denied') ;; *) exit 51 ;; esac
denied=$(cd .. 2>&1) && exit 45
case "$denied" in *'..: Permission denied') ;; *) exit 52 ;; esac
mkdir ''$'\xe9\xa6\x99\xe6\xb8\xaf'' '$'\xe7\x9b\xae\xe9\x8c\x84''' || exit 46
cd ''$'\xe9\xa6\x99\xe6\xb8\xaf'' '$'\xe7\x9b\xae\xe9\x8c\x84''' && test "$(command pwd)" = "$PWD" && cd .. && test "$PWD" = "$HOME" || exit 47
# PATH points at the locked installation. An identically named data file is inert.
set -C
printf 'text\n' > cat.exe || exit 48
test "$(cat cat.exe)" = text || exit 49
printf 'PASS GNU Bash console, nested shell, argv, cwd, pipelines and command boundary\n'
exit 0
