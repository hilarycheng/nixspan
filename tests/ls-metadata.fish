# The Windows runner creates the restricted and locked files in a new tree.
set -gx PATH /bin
cd (pwd); or exit 10
printf 'seven77' >? work/.hidden; or exit 11
printf 'ok' >? work/after; or exit 12
set plain (ls work 2>&1)
test $status -eq 0; and test (string join , $plain) = after,denied,locked; or exit 13
for flags in -l -la -lat -laS
    set rows (ls $flags work 2> diagnostic)
    test $status -eq 1; or exit 14
    string match -qr '^-{10} +1 +nixspan +nixspan +2 .* after$' -- $rows; or exit 15
    string match -qr '^\?{10} [ ?]+ denied$' -- $rows; or exit 16
    string match -qr '^\?{10} [ ?]+ locked$' -- $rows; or exit 17
    if test "$flags" = -l
        test (count $rows) -eq 3; or exit 18
    else
        test (count $rows) -eq 6; or exit 19
        string match -qr '^-{10} .* +7 .* \.hidden$' -- $rows; or exit 20
        string match -qr '^d-{9} .* \.\.$' -- $rows; or exit 21
    end
    set errors (sort diagnostic)
    test (count $errors) -eq 2; or exit 22
    test "$errors[1]" = 'ls: lstat denied: Permission denied'; or exit 23
    test "$errors[2]" = 'ls: lstat locked: Device or resource busy'; or exit 24
end
set explicit (ls -ld work/denied work/missing work/after 2> diagnostic)
test $status -eq 1; and test (count $explicit) -eq 1; or exit 25
string match -qr ' after$| work/after$' -- $explicit; or exit 26
set errors (cat diagnostic)
test (count $errors) -eq 2; or exit 27
test "$errors[1]" = 'ls: lstat work/denied: Permission denied'; or exit 28
test "$errors[2]" = 'ls: lstat work/missing: No such file or directory'; or exit 29
exit 0
