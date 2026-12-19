# The standalone console starts GNU Bash in a fresh working directory.
case "$BASH_VERSION" in 5.3.20\(*\)-release) ;; *) exit 30 ;; esac
test "$PATH" = /bin && test "$PWD" = "$HOME" && test -z "$HISTFILE" || exit 31
test "$(command -v cat)" = /bin/cat || exit 32
test "$(command pwd)" = "$PWD" || exit 33
test "$(printf '%s\n' skip '"$'\xe9\xa6\x99\xe6\xb8\xaf'" test' | cat | grep "$'\xe9\xa6\x99\xe6\xb8\xaf'")" = ''$'\xe9\xa6\x99\xe6\xb8\xaf'' test' || exit 34
printf '%s\n' first | grep missing
test "$?" = 1 || exit 35
set -o pipefail || exit 69
printf '%s\n' first | grep missing | cat
[[ $? == 1 && ${PIPESTATUS[*]} == "0 1 0" ]] || exit 70
bash -c 'exit 17' | bash -c 'exit 23' | true
[[ $? == 23 && ${PIPESTATUS[*]} == "17 23 0" ]] || exit 71
printf '%s\n' first | grep first | cat >/dev/null
[[ $? == 0 && ${PIPESTATUS[*]} == "0 0 0" ]] || exit 72
set +o pipefail
(exit 28) &
bgid=$!
[[ $bgid -gt 0 ]] || exit 73
wait "$bgid"
[[ $? == 28 ]] || exit 74
printf 'PASS Bash per-stage status, pipefail and background wait\n'
test "$(bash -c 'echo NESTED | grep NES | cat')" = NESTED || exit 36
test "$(command echo 'a b' '' 'c"d' 'e\')" = 'a b  c"d e\' || exit 37
export NIXSPAN_VALUE=''$'\xe6\x9c\x89'' '$'\xe7\xa9\xba\xe6\xa0\xbc'''
test "$(printenv NIXSPAN_VALUE)" = "$NIXSPAN_VALUE" || exit 38
test -x /bin/ls && test -x /bin/ls.exe || exit 39
test -r /bin/ls && exit 40
test -w /bin/ls && exit 41
test -x /bin/../ls && exit 42
test -x /bin/cat:other && exit 43
# The private command directory lists valid Native program names only.
[[ -d /bin && -d /bin/ && -x /bin && -r /bin && ! -w /bin ]] || exit 75
[[ $(compgen -c gr) == grep ]] || exit 76
[[ $(compgen -f /bin/gr) == /bin/grep ]] || exit 77
[[ $(echo /bin/gr*) == /bin/grep ]] || exit 78
[[ $(command -v grep) == /bin/grep && -x /bin/grep ]] || exit 79
[[ ! -x /bin/gr_data && ! -x /bin/gr_console && ! -x /bin/gr_directory ]] || exit 80
[[ ! -x /bin/gr.dot && ! -d /bin/.. && ! -d /bin// ]] || exit 81
(cd /bin) 2>/dev/null && exit 82
(printf 'no' > /bin/gr_denied) 2>/dev/null && exit 83
[[ ! -e /bin/gr_denied ]] || exit 84
printf 'PASS Bash command, filename and glob discovery under /bin\n'
# Even the process performing lookup cannot read or change an installed command.
denied=$( (IFS= read -r value < /bin/ls) 2>&1 ) && exit 44
case "$denied" in *'/bin/ls: Permission denied') ;; *) exit 51 ;; esac
denied=$(cd .. 2>&1) && exit 45
case "$denied" in *'..: Permission denied') ;; *) exit 52 ;; esac
mkdir ''$'\xe9\xa6\x99\xe6\xb8\xaf'' '$'\xe7\x9b\xae\xe9\x8c\x84''' || exit 46
cd ''$'\xe9\xa6\x99\xe6\xb8\xaf'' '$'\xe7\x9b\xae\xe9\x8c\x84''' && test "$(command pwd)" = "$PWD" && cd .. && test "$PWD" = "$HOME" || exit 47
# A null redirect must actually run the command and preserve its exit status.
test -c /dev/null && test -r /dev/null && test -w /dev/null || exit 53
test -x /dev/null && exit 54
printf 'quiet\n' > /dev/null && cat < /dev/null || exit 55
command echo discarded >> /dev/null || exit 56
cat missing 2>/dev/null && exit 57
test "$?" = 1 || exit 58
test "$(bash -c 'echo hidden >/dev/null; echo visible')" = visible || exit 59
# These are upstream Bash features selected at configure time.
values=({2..6..2})
sum=0
for ((n=0; n<${#values[@]}; n++)); do ((sum+=values[n])); done
((sum==12)) || exit 60
label=build42
[[ ${label^^} == BUILD42 && $label == @(build|release)* ]] || exit 61
[[ $label =~ ^([a-z]+)([0-9]+)$ ]] || exit 62
[[ ${BASH_REMATCH[1]} == build && ${BASH_REMATCH[2]} == 42 ]] || exit 63
[[ $label =~ ^[0-9]+$ ]] && exit 64
pushd ''$'\xe9\xa6\x99\xe6\xb8\xaf'' '$'\xe7\x9b\xae\xe9\x8c\x84''' >/dev/null && [[ $PWD == "$HOME/"$'\xe9\xa6\x99\xe6\xb8\xaf'" "$'\xe7\x9b\xae\xe9\x8c\x84'"" ]] || exit 65
popd >/dev/null && [[ $PWD == "$HOME" ]] || exit 66
[[ $(compgen -W 'alpha beta' -- al) == alpha ]] || exit 67
picked=$(printf '2\n' | (select item in first ''$'\xe9\xa6\x99\xe6\xb8\xaf'' '$'\xe7\x9b\xae\xe9\x8c\x84'''; do echo "$item"; break; done) 2>/dev/null)
[[ $picked == ''$'\xe9\xa6\x99\xe6\xb8\xaf'' '$'\xe7\x9b\xae\xe9\x8c\x84''' ]] || exit 68
printf 'PASS Bash arithmetic, patterns, captures, directory stack, compgen and Unicode select\n'
# PATH points at the locked installation. An identically named data file is inert.
set -C
printf 'text\n' > cat.exe || exit 48
test "$(cat cat.exe)" = text || exit 49
printf 'PASS GNU Bash console, nested shell, argv, cwd, pipelines and command boundary\n'
exit 0
