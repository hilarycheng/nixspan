# Use a disposable working directory under a fresh, non-elevated session.
set -gx PATH /bin
test (command -s awk) = /bin/awk; or exit 1
set -l awk_version (awk --version)
test $status -eq 0; and string match -q 'GNU Awk 5.3.2*' "$awk_version[1]"; or begin
    echo "Unexpected awk version: $awk_version" >&2
    exit 2
end
set -l summary (printf '%s\n' ''\u9999\u6e2f' 2' 'Test 8' ''\u9999\u6e2f' 5' | awk '$1 == "'\u9999\u6e2f'" { sum += $2 } END { print NR, sum }')
test "$summary" = '3 7'; or exit 3
printf 'one,6\ntwo,4\n' | awk -F, '{printf "%s:%.2f\n",$1,$2/4}' | sort >? joined
test (string join , $pipestatus) = 0,0,0; or exit 4
test (string join , (cat joined)) = 'one:1.50,two:1.00'; or exit 5
set -l here (pwd)
set -l file ''\u7e41\u4e2d' '\u8cc7\u6599'.txt'
printf 'alpha 1\nbeta 4\nalpha 8\n' >? "$file"; or exit 6
set -l script 'script file.awk'
printf '%s\n' 'function twice(x){return x*2}' '{ a[$1]+=$2 } END{ print twice(a["alpha"]), n }' >? "$script"; or exit 7
test (awk -v n=\u9999\u6e2f -f "$here/$script" "$here/$file") = '18 '\u9999\u6e2f''; or exit 8
test (awk 'BEGIN { print length("'\u9999\u6e2f'"), substr("'\u9999\u6e2f\u5b57'",2,1) }') = '2 '\u6e2f''; or exit 9
test (awk 'BEGIN { print ENVIRON["PATH"] }') = '/bin'; or exit 10
test (awk 'BEGIN { print ENVIRON["HOME"] }') = "$HOME"; or exit 11
awk 'BEGIN { print "ABC" > "'\u65b0' file"; close("'\u65b0' file"); print "DEF" >> "'\u65b0' file" }'; or exit 12
test (string join , (cat ''\u65b0' file')) = 'ABC,DEF'; or exit 13
awk 'BEGIN { exit 37 }'
test $status -eq 37; or exit 14
echo PASS Awk file, arithmetic and exit status
# Both paths remain inside this disposable installation's /tmp mount.
test (awk '{ print }' '../sibling') = 'private fixture'; or exit 15
awk 'BEGIN { print "ok" > "../result" }'; and test (cat ../result) = ok; or exit 16
awk '{ print }' 'missing file' 2>? absent
test $status -ne 0; and test -s absent; or exit 17
awk --sandbox 'BEGIN { print system("echo bad > shell-file") }' 2>? sandbox-error
test $status -ne 0; and test -s sandbox-error; or exit 18
awk 'BEGIN { system("echo bad > shell-file") }'
test ! -e shell-file; or exit 19
awk 'BEGIN { print "bad" | "echo bad > pipe-file" }' 2>? pipefail
test $status -ne 0; and test ! -e pipe-file; or exit 20
awk 'BEGIN {' 2>? syntax-error
test $status -ne 0; and test -s syntax-error; or exit 21
awk 'BEGIN { print "bad" > "linked-file" }' 2>? denied
test $status -ne 0; and test -s denied; or exit 22
awk 'BEGIN { print "bad" >> "linked-file" }' 2>? denied-append
test $status -ne 0; and test -s denied-append; or exit 23
test (cat linked-file) = 'private fixture'; or exit 24
echo PASS Awk reads mounted parent paths and rejects hard-link writes, embedded commands and invalid source
test (printf '%s\n' '"'\u4e2d','\u6587'","a""b",20' | awk --csv '{print NF,$1,$2,$3+1}') = '3 '\u4e2d','\u6587' a"b 21'; or exit 25
awk 'BEGIN { for(i=0;i<65537;i++) printf "'\u6e2f'"; print "" }' | awk '{print length,substr($0,65537)}' >? large
test (string join , $pipestatus) = 0,0; and test (cat large) = '65537 '\u6e2f''; or exit 26
test (printf 'abc\r\n' | awk '{print length($0)}') = 4; or exit 27
printf 'one\032two\r\n' >? with-crlf; or exit 28
test (awk '{print length($0)}' with-crlf) = 8; or exit 29
echo PASS UTF-8 CSV, long records, binary pipe and input file
echo PASS GNU Awk from Fish
exit 0
