# Use a private working directory and the real Windows client. No network or user config.
set -gx PATH /bin
set -l here (pwd)
string match -qr '^/[a-z]/.*/'\u9999\u6e2f' curl$' -- "$here"; or exit 10
test (command -s curl) = /bin/curl; or exit 11
string match -qr '^curl([[:space:]]|$)' -- (complete -C cur); or exit 12
printf unused >? curl; and printf unused >? curl.exe; or exit 13
set -gx PATH "$here" /bin
test (command -s curl) = /bin/curl; or exit 14
command curl -q --version | grep -E '^curl [0-9.]+ \(Windows\) libcurl/'
test (string join , $pipestatus) = 0,0; or exit 15
set -gx PATH /bin

set -l url (string replace -r '^/([a-z])/' 'file:///$1:/' -- (string escape --style=url -- "$here"))
set -l options -q --silent --show-error --proto '=file' --max-time 10
printf '%s\n' skip ''\u9999\u6e2f' & curl' >? 'response body'; or exit 16
command curl $options "$url/response%20body" | cat | grep -Fx ''\u9999\u6e2f' & curl' >? match
test (string join , $pipestatus) = 0,0,0; or exit 17
test (cat match) = ''\u9999\u6e2f' & curl'; or exit 18
command curl $options "$url/payload" | cat >? received
test (string join , $pipestatus) = 0,0; or exit 19
command curl $options "$url/missing" 2>? diagnostic | cat | grep . >? empty
test (string join , $pipestatus) = 37,0,1; or exit 20
test -s diagnostic; and not test -s empty; or exit 21
echo PASS system curl lookup, completion, UTF-8 and independent pipeline statuses
