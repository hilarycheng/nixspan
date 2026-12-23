# Run with fish.exe -N -P in a fresh directory containing a space.
set -gx PATH /bin
string match -qr '^/[a-z]/' -- (pwd); or exit 41
set data (printf '%s\n' skip \u9999\u6e2f shell | cat | grep \u9999\u6e2f)
test "$data" = \u9999\u6e2f; or exit 42
printf '%s\n' one two | cat | grep absent
set pipeline $pipestatus
test (string join , $pipeline) = 0,0,1; or exit 43
command false
test $status -eq 1; or exit 44

# Exercise both cleanup paths of the upstream file-actions owner.
for i in 1 2 3 4 5 6 7 8
    command echo $i | cat | read number
    test "$number" = "$i"; or exit 45
end
set -gx NIXSPAN_VALUE ''\u6709' '\u7a7a\u683c''
test (printenv NIXSPAN_VALUE) = "$NIXSPAN_VALUE"; or exit 46
test (command echo 'a b' '' 'c"d' 'e\\') = 'a b  c"d e\\'; or exit 47
test (command pwd) = (pwd); or exit 48

# Fish re-enters the cwd via the lowercase /c/ drive. Upstream ls restores
# the absolute path after reading each directory, including the root.
set here (pwd)
cd "$here"; or exit 63
test (command pwd) = "$here"; or exit 64
command mkdir 'ls '\u9999\u6e2f''; or exit 65
set plain (ls)
test $status -eq 0; and test "$plain" = 'ls '\u9999\u6e2f''; or exit 66
set dot (ls .)
test $status -eq 0; and test "$dot" = 'ls '\u9999\u6e2f''; or exit 67
printf 'hidden' >? .dotfile; or exit 70
printf 'visible' >? regular; or exit 71
printf 'sub' >? 'ls '\u9999\u6e2f'/.nested'; or exit 72
set details (ls -la 2>&1)
test $status -eq 0; and test (count $details) -eq 4; or exit 73
string match -qr '^drwx------ +[0-9]+ +nixspan +nixspan +[0-9]+ .* \.$' -- $details; or exit 74
string match -qr '^-rw------- +[0-9]+ +nixspan +nixspan +6 .* \.dotfile$' -- $details; or exit 75
string match -qr '^-rw------- +[0-9]+ +nixspan +nixspan +7 .* regular$' -- $details; or exit 76
string match -qr '^drwx------ .* ls '\u9999\u6e2f'$' -- $details; or exit 77
string match -qr ' \.\.$' -- $details; and exit 78
set sub (ls -la 'ls '\u9999\u6e2f'' 2>&1)
test $status -eq 0; and test (count $sub) -eq 3; or exit 79
string match -qr '^drwx------ .* \.\.$' -- $sub; or exit 80
string match -qr '^-rw------- .* +3 .* \.nested$' -- $sub; or exit 81
set denied (ls .. 2>&1)
test $status -eq 1; and test "$denied" = 'ls: lstat ..: Permission denied'; or exit 68
set absent (ls -la does-not-exist 2>&1)
test $status -eq 1; and test "$absent" = 'ls: lstat does-not-exist: No such file or directory'; or exit 82
ls -ld does-not-exist regular >? listed 2>? diagnostic
test $status -eq 1; or exit 86
string match -qr '^-rw------- .* +7 .* regular$' -- (cat listed); or exit 87
test (cat diagnostic) = 'ls: lstat does-not-exist: No such file or directory'; or exit 88
command rm listed diagnostic 'ls '\u9999\u6e2f'/.nested' .dotfile regular; or exit 83
command rmdir 'ls '\u9999\u6e2f''; or exit 69
set edited (printf '%s\n' skip ''\u9999\u6e2f' 123' | sed -En 's/^(.+) ([0-9]+)$/\2-\1/p' | grep \u9999\u6e2f)
test $status -eq 0; and test "$edited" = '123-'\u9999\u6e2f''; or exit 84
printf 'a\n' | sed -E 's/a{256}/bad/' 2>/dev/null
test (string join , $pipestatus) = 0,1; or exit 85
set sorted (printf '%s\n' second first first | sort | uniq)
test (string join , $sorted) = first,second; or exit 49
test (uname -s) = Windows_NT; or exit 50
test (date -u -d 0 +%H:%M:%S) = 00:00:00; or exit 89
test (whoami) = nixspan; or exit 90
begin
    set -lx COMPUTERNAME display.test
    test (hostname -s) = display; or exit 91
    test (hostname) = display.test; or exit 92
end
command echo quiet >/dev/null 2>&1; or exit 51
cat </dev/null; or exit 52
echo data | grep -F data >/dev/null
test (string join , $pipestatus) = 0,0; or exit 53
set bytes (string repeat -n 131072 x | cat | wc -c)
test "$bytes" = 131073; or exit 54
command echo one >? 'data '\u9999\u6e2f''; or exit 55
command echo two >> 'data '\u9999\u6e2f''; or exit 56
set contents (cat < 'data '\u9999\u6e2f'')
test (string join , $contents) = one,two; or exit 57
command rm 'data '\u9999\u6e2f''; or exit 58
set errors (command cat missing-file 2>&1)
test $status -ne 0; or exit 59
string match -q '*missing-file*' -- $errors; or exit 60

# argv and env are bounded before launch. Failure must leave the shell usable.
set too_big (string repeat -n 32767 x)
command true $too_big 2>/dev/null
test $status -ne 0; or exit 61
set -e too_big
command true; or exit 62
echo PASS fish-shell
exit 0
