# Run from an empty test directory using the optional client package.
test "$(command -v nc)" = /bin/nc || exit 10
test "$(command -v telnet)" = /bin/telnet || exit 11
test "$(command -v curl)" = /bin/curl || exit 12
printf unused > curl.exe && printf unused > nc.exe && printf unused > telnet.exe || exit 13
curl -q --version | grep -E '^curl [0-9.]+ \(Windows\) libcurl/' || exit 14
nc -l invalid 2>/dev/null
test "$?" = 1 || exit 15
telnet -a 2>/dev/null
test "$?" = 1 || exit 16
curl -q --version <&-
test "$?" = 126 || exit 17
read -r url <url || exit 18
curl -q -fsS --proto =file --max-time 15 "$url/payload" </dev/null 2>diagnostic | cat >received
test "${PIPESTATUS[*]}" = "0 0" && test ! -s diagnostic || exit 19
cmp payload received || exit 20
curl -q -fsS --proto =file --max-time 15 "$url/absent" 2>diagnostic | cat | grep . >empty
test "${PIPESTATUS[*]}" = "37 0 1" && test -s diagnostic && test ! -s empty || exit 21
mkdir ""$'\xe9\xa6\x99\xe6\xb8\xaf'" child" && cd ""$'\xe9\xa6\x99\xe6\xb8\xaf'" child" || exit 22
bash -c 'curl -q --version >version' && grep -q Windows version || exit 23
printf '%s\n' 'PASS Bash client bindings, disabled options, closed input and nested shell'
printf '%s\n' 'PASS Windows curl through Native Bash, binary file, error stream and PIPESTATUS'
