set -euo pipefail
cd "$1"
bin=$(cygpath -am utils)
tmp=$(mktemp -d utils-test.XXXXXXXX)
trap 'rm -rf -- "$tmp"' EXIT
# The minimal MSYS2 host provides coreutils without diffutils.
same(){
    local a b
    a=$(sha256sum < "$1") || return 1
    b=$(sha256sum < "$2") || return 1
    [[ $a == "$b" ]]
}
text_matches(){
    local actual expected=$2
    # read through EOF to retain trailing newlines. Text must not contain NUL.
    if IFS= read -r -d '' actual < "$1"; then return 1; fi
    [[ $actual == "${expected//$'\n'/$'\r\n'}" ]]
}
check(){
    local line=$1 expected=$2 status=0
    ./nsh.exe --path "$bin" -c "$line" > "$tmp/out" 2> "$tmp/err" || status=$?
    # The Win32 broker writes text in CRT text mode.
    if [[ $status != "$expected" ]] ||
       ! text_matches "$tmp/out" "${3-}" ||
       ! text_matches "$tmp/err" "${4-}"; then
        echo "FAIL $line (status $status, expected $expected)" >&2
        cat "$tmp/out" "$tmp/err" >&2
        exit 1
    fi
    echo "PASS $line"
}
if [[ -z ${2-} || ${2-} == uname ]]; then
    check "uname" 0 $'Windows_NT\n'
    check "uname -m" 0 $'x86_64\n'
    check "uname -rv | grep -Eq '^[0-9]+[.][0-9]+ [0-9]+$'" 0
    if [[ ${2-} == uname ]]; then exit 0; fi
fi
if [[ -z ${2-} || ${2-} == prompt ]]; then
    check "date -u -d @0" 0 $'Thu Jan  1 00:00:00 UTC 1970\n'
    check "date -u -d @1709210096 '+%F %T %z %s'" 0 $'2024-02-29 12:34:56 +0000 1709210096\n'
    check "date -d @0 +%Q" 0 $'%Q\n'
    check "date -d invalid-date" 1 '' $'date: invalid date ‘invalid-date’\n'
    check "whoami" 0 $'nixspan\n'
    check "hostname | grep -Eq '^[^.]+$'" 0
    check "hostname --invalid" 1 '' $'hostname: unrecognized option \'--invalid\'\nTry \'hostname --help\' for more information.\n'
    if [[ ${2-} == prompt ]]; then exit 0; fi
fi
if [[ -z ${2-} || ${2-} == sed ]]; then
    lines=$tmp/sed-lines
    printf 'first\n'$'\xe9\xa6\x99\xe6\xb8\xaf'' 12\nlast 345\n' > "$lines"
    check "sed -n '2p' $lines" 0 $'\u9999\u6e2f 12\n'
    check "sed -n '\$p' $lines" 0 $'last 345\n'
    check "sed -n '/^"$'\xe9\xa6\x99\xe6\xb8\xaf'"/,/last/p' $lines" 0 $'\u9999\u6e2f 12\nlast 345\n'
    check "sed 's/[0-9][0-9]*/(&)/g' $lines" 0 $'first\n\u9999\u6e2f (12)\nlast (345)\n'
    check "sed -En 's/^(.+) ([0-9]+)$/\\2:\\1/p' $lines" 0 $'12:\u9999\u6e2f\n345:last\n'
    check "echo.exe ababab | sed 's/\\(ab\\)/[\\1]/g'" 0 $'[ab][ab][ab]\n'
    check "echo.exe ab | sed -E 's/(a|ab)/[&]/'" 0 $'[ab]\n'
    check "echo.exe ac | sed -E 's/a(b)?c/X\\1Y/'" 0 $'XY\n'
    check "echo.exe abc | sed 's/^/first-/g'" 0 $'first-abc\n'
    check "echo.exe "$'\xe9\xa6\x99\xe6\xb8\xaf'" | sed 'y/"$'\xe9\xa6\x99\xe6\xb8\xaf'"/"$'\xe4\xb8\xad\xe6\x96\x87'"/'" 0 $'\u4e2d\u6587\n'
    printf '#n\n1p\n3p\n' > "$tmp/script"
    check "sed -f $tmp/script $lines" 0 $'first\nlast 345\n'
    check "sed -n 'p' $lines | grep "$'\xe9\xa6\x99\xe6\xb8\xaf'"" 0 $'\u9999\u6e2f 12\n'
    check "sed -E 's/a{256}/bad/' $lines" 0 $'first\n\u9999\u6e2f 12\nlast 345\n'
    if [[ ${2-} == sed ]]; then exit 0; fi
fi
if [[ -z ${2-} || ${2-} == ls ]]; then
    # A 79-year difference overflows a signed 32-bit seconds comparison.
    mkdir "$tmp/dates"
    check "touch -d 1971-01-01T00:00:00Z $tmp/dates/early" 0
    check "touch -d 2050-01-01T00:00:00Z $tmp/dates/late" 0
    check "ls -t $tmp/dates" 0 $'late\nearly\n'
    check "ls -tr $tmp/dates" 0 $'early\nlate\n'
    check "ls -d $tmp/missing $tmp/dates/early $tmp/dates/late" 2 \
        "$tmp/dates/early"$'\n'"$tmp/dates/late"$'\n' \
        "ls: cannot access '$tmp/missing': No such file or directory"$'\n'
    if [[ ${2-} == ls ]]; then exit 0; fi
fi
if [[ -z ${2-} || ${2-} == grep ]]; then
    words=$tmp/words
    printf 'Alpha\nabc\nabc123\n'$'\xe9\xa6\x99\xe6\xb8\xaf''\nalpha beta\nAlpha' > "$words"
    check "grep -n '^abc' $words" 0 $'2:abc\n3:abc123\n'
    check "grep -E '^(Alpha|abc[[:digit:]]{3})$' $words" 0 $'Alpha\nabc123\nAlpha\n'
    check "grep -i -w alpha $words" 0 $'Alpha\nalpha beta\nAlpha\n'
    check "grep -Fxic alpha $words" 0 $'2\n'
    check "grep -Fi 'HA B' $words" 0 $'alpha beta\n'
    check "grep -x '..' $words" 0 $'\u9999\u6e2f\n'
    check "grep -e '^"$'\xe9\xa6\x99'"' -e '^abc$' $words" 0 $'abc\n\u9999\u6e2f\n'
    printf '^abc$\n^'$'\xe9\xa6\x99\xe6\xb8\xaf''$\n' > "$tmp/patterns"
    check "grep -f $tmp/patterns $words" 0 $'abc\n\u9999\u6e2f\n'
    check "grep -l '"$'\xe9\xa6\x99\xe6\xb8\xaf'"' $words" 0 "$words"$'\n'
    check "grep -q 'abc' $words" 0
    check "grep 'absent' $words" 1
    check "grep -s abc $tmp/missing" 2
    check "grep '[' $words" 2 '' $'grep: Invalid regular expression\n'
    check "grep -E 'a{256}' $words" 1
    check "grep -v abc $words | grep -c Alpha" 0 $'2\n'
    check "find $tmp -name words | grep '/words$'" 0 "$words"$'\n'
    printf '%032769dEND\nnext\n' 0 > "$tmp/long"
    check "grep -Ec '^0+END$|^next$' $tmp/long" 0 $'2\n'
    if [[ ${2-} == grep ]]; then exit 0; fi
fi
if [[ -z ${2-} || ${2-} == find ]]; then
    tree=$tmp/search
    mkdir -p "$tree/sub" "$tree/skip"
    printf 'x\n' > "$tree/a1.c"
    printf 'xyz' > "$tree/sub/"$'\xe9\xa6\x99\xe6\xb8\xaf'".c"
    touch "$tree/skip/hidden.c" "$tree/sub/two words"
    check "find $tree -name 'a[[:digit:]].c'" 0 "$tree/a1.c"$'\n'
    check "find $tree -type f -name '??.c' | sort" 0 "$tree/a1.c"$'\n'"$tree/sub/"$'\xe9\xa6\x99\xe6\xb8\xaf'".c"$'\n'
    check "find $tree -path '*/sub/*words'" 0 "$tree/sub/two words"$'\n'
    check "find $tree -type f -size +2c" 0 "$tree/sub/"$'\xe9\xa6\x99\xe6\xb8\xaf'".c"$'\n'
    check "find $tree -name skip -prune -o -type f -name '*.c' -print | sort" 0 "$tree/a1.c"$'\n'"$tree/sub/"$'\xe9\xa6\x99\xe6\xb8\xaf'".c"$'\n'
    check "find $tree/sub -depth -type d" 0 "$tree/sub"$'\n'
    check "find $tree -type f ! -name '*.c'" 0 "$tree/sub/two words"$'\n'
    check "find $tree -name missing" 0
    check "find $tree -user 0" 0
    check "find $tree -user nixspan -group 65534 -name a1.c" 0 "$tree/a1.c"$'\n'
    check "find $tree -perm 777" 0
    check "find .. -print" 1 '' $'find: ‘..’: Permission denied\n'
    deep=$tmp/deep
    for ((i=1;i<64;i++)); do deep+=/d; done
    mkdir -p "$deep"
    check "find $tmp/deep -type f" 0
    mkdir "$deep/d"
    check "find $tmp/deep -type f" 0
    if [[ ${2-} == find ]]; then exit 0; fi
fi
# Exercise only jobs launched inside this shell. Never use a host PID.
./nsh.exe --path "$bin" -c 'pid; sleep 20 &; ps; kill -0 $!; echo $?; kill $!; echo $?; ps' > "$tmp/jobs" 2> "$tmp/err"
mapfile -t rows < "$tmp/jobs"
[[ ${#rows[@]} == 9 && ! -s $tmp/err ]]
shell_id=${rows[0]%$'\r'}
child_id=${rows[1]%$'\r'}
[[ $shell_id =~ ^[1-9][0-9]*$ && $child_id =~ ^[1-9][0-9]*$ && $child_id != "$shell_id" ]]
table=$'PID\tCOMMAND\n'"$shell_id"$'\tnsh\n'
text_matches "$tmp/jobs" "$shell_id"$'\n'"$child_id"$'\n'"$table$child_id"$'\tsleep\n0\n0\n'"$table"
check 'kill 0' 1 '' $'kill: no such background job\n'
check 'kill 2147483647' 1 '' $'kill: no such background job\n'
check 'kill 2147483648' 2 '' $'nsh: Command syntax error\n'
check 'kill -1' 2 '' $'nsh: Command syntax error\n'
check 'sleep 1 | cat &' 2 '' $'nsh: Command syntax error\n'
check 'sleep 1 > out &' 2 '' $'nsh: Command syntax error\n'
echo 'PASS session-local background jobs'
if [[ ${2-} == jobs ]]; then exit 0; fi

# Text and field operations run through the same Native shell as interactive use.
printf 'pear\napple\npear\nbanana\n' > "$tmp/fruit"
printf '10\n2\n-3.25\n1.5\n0\n' > "$tmp/numbers"
printf 'a\nb\nd\n' > "$tmp/left"
printf 'a\nc\nd\n' > "$tmp/right"
printf '1,red\n2,blue\n' > "$tmp/color"
printf '1,apple\n2,berry\n' > "$tmp/name"
check "sort $tmp/fruit | uniq" 0 $'apple\nbanana\npear\n'
check "sort -n $tmp/numbers" 0 $'-3.25\n0\n1.5\n2\n10\n'
check "sort -ru $tmp/fruit" 0 $'pear\nbanana\napple\n'
check "sort -C $tmp/fruit" 1
check "cut -d , -f 2 $tmp/color" 0 $'red\nblue\n'
check 'echo.exe "'$'\xe9\xa6\x99\xe6\xb8\xaf''ABC" | cut -c 4-7' 0 $'\u6e2fA\n'
check "paste -d , $tmp/left $tmp/right" 0 $'a,a\nb,c\nd,d\n'
check "paste -s -d , $tmp/left" 0 $'a,b,d\n'
check "comm -12 $tmp/left $tmp/right" 0 $'a\nd\n'
check "join -t , $tmp/color $tmp/name" 0 $'1,red,apple\n2,blue,berry\n'
check 'echo.exe "Hello '$'\xe9\xa6\x99\xe6\xb8\xaf''" | tr a-z A-Z' 0 $'HELLO \u9999\u6e2f\n'
check 'echo.exe "aaabbc" | tr -s a-z' 0 $'abc\n'
check 'echo.exe "a123b" | tr -d 0-9' 0 $'ab\n'
printf 'a\tb\n' > "$tmp/tab"
check "expand -t 4 $tmp/tab" 0 $'a   b\n'
check "expand -t 4 $tmp/tab | unexpand -t 4" 0 $'a\tb\n'
check 'echo.exe abcdefg | fold -w 3' 0 $'abc\ndef\ng\n'
check "cmp $tmp/left $tmp/left" 0
check "cmp -s $tmp/left $tmp/right" 1
check "cmp $tmp/left $tmp/right" 1 "$tmp/left $tmp/right differ: char 3, line 2"$'\n'
check "split -l 2 $tmp/fruit $tmp/part" 0
check "cat $tmp/partaa $tmp/partab | cmp - $tmp/fruit" 0
check "split -b 3 -d $tmp/left $tmp/chunk" 0
check "cat $tmp/chunk00 $tmp/chunk01 | cmp - $tmp/left" 0
printf '\001x\000Hello\000World\000' > "$tmp/raw"
check "strings $tmp/raw" 0 $'Hello\nWorld\n'
printf 'build test\ntest ship\n' > "$tmp/deps"
check "tsort $tmp/deps" 0 $'build\ntest\nship\n'
check 'pathchk -p file.txt' 0
check 'pathchk -P "docs/-file"' 1 '' $'pathchk: leading \'-\' in a component of file name \'docs/-file\'\n'

check true.exe 0
check false.exe 1
check 'echo.exe "Hello Nixspan" | cat' 0 $'Hello Nixspan\n'
check 'echo "Hello Nixspan" | cat' 0 $'Hello Nixspan\n'
check 'echo.exe -n first second | cat -u -' 0 'first second'
check 'pwd.exe -P' 0 "$PWD"$'\n'
check 'echo.exe "Hello Nixspan" | wc' 0 $'      1       2      14\n'
check 'echo.exe -n "'$'\xe9\xa6\x99\xe6\xb8\xaf''　'$'\xe6\xb8\xac\xe8\xa9\xa6''" | wc -wm' 0 $'      2       5\n'
check 'echo.exe -n "'$'\xe9\xa6\x99\xe6\xb8\xaf''　'$'\xe6\xb8\xac\xe8\xa9\xa6''" | wc -c' 0 $'15\n'
check "cat $tmp/missing" 1 '' "cat: $tmp/missing: No such file or directory"$'\n'
check 'cat -z' 1 '' $'cat: invalid option -- \'z\'\nTry \'cat --help\' for more information.\n'
printf 'one\ntwo\n' > "$tmp/two words"
check "wc -l < \"$tmp/two words\"" 0 $'2\n'
dd if=/dev/zero bs=8192 count=5 status=none > "$tmp/in"
printf '\000\r\n\032\377end' >> "$tmp/in"
check "cat $tmp/in | cat > $tmp/copy" 0
same "$tmp/in" "$tmp/copy" || { echo 'Binary copy mismatch' >&2; exit 1; }
echo 'PASS binary copy'

tree=$tmp/tree
check "mkdir -p ./$tmp/another/child/" 0
[[ -d $tmp/another/child ]]
check "mkdir $tmp/trailing/" 0
[[ -d $tmp/trailing ]]
check "mkdir -p $tree/sub/deep" 0
check "mkdir -p $tree/sub/deep" 0
[[ -d $tree/sub/deep ]]
check "mkdir $tree" 1 '' "mkdir: cannot create directory ‘$tree’: File exists"$'\n'
check "mkdir -m 700 $tree/.private" 0
[[ -d $tree/.private ]]
check "rmdir $tree/.private" 0
check "mkdir \"$tree/"$'\xe9\xa6\x99\xe6\xb8\xaf'" "$'\xe6\xb8\xac\xe8\xa9\xa6'"\" $tree/.hidden" 0
printf 'file\n' > "$tree/alpha"
printf 'nested\n' > "$tree/sub/deep/file"
printf 'keep\n' > "$tmp/keep"
check "ls $tree" 0 $'alpha\nsub\n\u9999\u6e2f \u6e2c\u8a66\n'
check "ls -Ap $tree" 0 $'.hidden/\nalpha\nsub/\n\u9999\u6e2f \u6e2c\u8a66/\n'
check "ls -r $tree" 0 $'\u9999\u6e2f \u6e2c\u8a66\nsub\nalpha\n'
check "ls -R $tree/sub" 0 "$tree/sub:"$'\ndeep\n\n'"$tree/sub/deep:"$'\nfile\n'
check "ls -l $tree/alpha > $tmp/details" 0
[[ $(<"$tmp/details") == '-rw------- 1 nixspan nixspan 5 '*" $tree/alpha"* ]]
check "ls -ln $tree/alpha > $tmp/numeric" 0
[[ $(<"$tmp/numeric") == *"65534 "*"65534 "*" $tree/alpha" ]]
printf '%01024d' 0 > "$tmp/kib"
check "ls -lh $tmp/kib > $tmp/human" 0
[[ $(<"$tmp/human") == *" 1.0K "*" $tmp/kib" ]]
check "ls -lA > $tmp/top" 0
[[ $(<"$tmp/top") == *" utils"* ]]
check "ls -a $tree" 0 $'.\n..\n.hidden\nalpha\nsub\n\u9999\u6e2f \u6e2c\u8a66\n'
check "ls $tree | wc -l" 0 $'3\n'
check "rm -rf -- $tree/alpha $tree/sub/.." 1 '' "rm: refusing to remove '.' or '..' directory: skipping '$tree/sub/..'"$'\n'
[[ ! -e "$tree/alpha" && -f "$tree/sub/deep/file" ]]
printf 'file\n' > "$tree/alpha"
check "rm $tree/alpha" 0
[[ ! -e $tree/alpha ]]
check "rm $tree/alpha" 1 '' "rm: cannot remove '$tree/alpha': No such file or directory"$'\n'
check "rm -f $tree/alpha" 0
check "rm $tree/sub" 1 '' "rm: cannot remove '$tree/sub': Is a directory"$'\n'
check "rm -r $tree/sub/." 1 '' "rm: refusing to remove '.' or '..' directory: skipping '$tree/sub/.'"$'\n'
check "rm -r $tree/sub/.." 1 '' "rm: refusing to remove '.' or '..' directory: skipping '$tree/sub/..'"$'\n'
[[ -f $tree/sub/deep/file ]]
check "rm -r $tree/sub/" 0
[[ ! -e $tree/sub && -d $tree/.hidden && -d "$tree/"$'\xe9\xa6\x99\xe6\xb8\xaf'" "$'\xe6\xb8\xac\xe8\xa9\xa6'"" ]]
check "rm -rf $tree" 0
[[ ! -e $tree && $(<"$tmp/keep") == keep ]]
echo 'PASS recursive removal preserved sibling'

# Run upstream file utilities inside a private test tree.
work=$tmp/ops
check "mkdir -p $work/src/sub $work/dest" 0
check "basename \"$work/"$'\xe9\xa6\x99\xe6\xb8\xaf'" "$'\xe5\xa0\xb1\xe5\x91\x8a'".txt\" .txt" 0 $'\u9999\u6e2f \u5831\u544a\n'
check 'basename /one/two///' 0 $'two\n'
check 'dirname /one/two///' 0 $'/one\n'
check 'dirname file' 0 $'.\n'
check "touch -c $work/missing" 0
[[ ! -e $work/missing ]]
check "touch \"$work/src/"$'\xe4\xb8\xad\xe6\x96\x87'" "$'\xe6\xaa\x94'"\" $work/src/sub/file" 0
[[ -f "$work/src/"$'\xe4\xb8\xad\xe6\x96\x87'" "$'\xe6\xaa\x94'"" && ! -s "$work/src/"$'\xe4\xb8\xad\xe6\x96\x87'" "$'\xe6\xaa\x94'"" ]]
check "touch -d 2024-02-29T12:34:56Z $work/src/sub/file" 0
[[ $(stat -c %Y "$work/src/sub/file") == 1709210096 ]]
local_epoch=$(env -u TZ date -d "2023-12-31 23:59:58" +%s)
check "touch -t 202312312359.58 $work/ref" 0
[[ $(stat -c %Y "$work/ref") == "$local_epoch" ]]
check "touch -a -d @1 $work/ref" 0
[[ $(stat -c %Y "$work/ref") == "$local_epoch" ]]
check "touch -r $work/ref $work/twin" 0
[[ $(stat -c %Y "$work/twin") == "$local_epoch" ]]
check "touch -m -d @0 $work/twin" 0
[[ $(stat -c %Y "$work/twin") == 0 ]]
check "touch -d 2023-02-29T12:34:56Z $work/bad" 1 '' $'touch: invalid date format ‘2023-02-29T12:34:56Z’\n'
[[ ! -e $work/bad ]]
check "cp $tmp/in $work/src/sub/data" 0
same "$tmp/in" "$work/src/sub/data"
check "cp $tmp/in $work/ref $work/dest" 0
same "$tmp/in" "$work/dest/in"
[[ -f $work/dest/ref ]]
check "cp -r $work/src $work/src/child" 1 '' "cp: cannot copy a directory, '$work/src', into itself, '$work/src/child'"$'\n'
[[ ! -e $work/src/child/child ]]
check "cp -r $work/src $work/clone" 0
same "$tmp/in" "$work/clone/sub/data"
[[ -f "$work/clone/"$'\xe4\xb8\xad\xe6\x96\x87'" "$'\xe6\xaa\x94'"" ]]
check "cp -p $work/ref $work/preserved" 0
[[ $(stat -c %Y "$work/preserved") == "$local_epoch" ]]
check "mv $work/clone $work/dest" 0
[[ ! -e $work/clone && -d $work/dest/clone ]]
check "mv $work/dest/clone/sub/data \"$work/"$'\xe6\x94\xb9\xe5\x90\x8d'" data\"" 0
same "$tmp/in" "$work/"$'\xe6\x94\xb9\xe5\x90\x8d'" data"
[[ ! -e $work/dest/clone/sub/data ]]
check "unlink \"$work/"$'\xe6\x94\xb9\xe5\x90\x8d'" data\"" 0
[[ ! -e "$work/"$'\xe6\x94\xb9\xe5\x90\x8d'" data" ]]
check "rmdir $work/src" 1 '' "rmdir: failed to remove '$work/src': Directory not empty"$'\n'
check "mkdir -p $work/empty/one" 0
check "rmdir $work/empty/one $work/empty" 0
[[ ! -e $work/empty ]]
check "head -n 1 \"$tmp/two words\"" 0 $'one\n'
check "cat \"$tmp/two words\" | head -1" 0 $'one\n'
check "head -n 1 $tmp/in > $work/prefix" 0
[[ $(stat -c %s "$work/prefix") == 40963 ]]
echo 'PASS upstream file utilities'
printf 'one\none\ntwo\nthree\nthree\n' > "$work/lines"
check "tail -n 2 $work/lines" 0 $'three\nthree\n'
check "tail -c 4 $work/lines" 0 $'ree\n'
check "cat $work/lines | tail -n +4" 0 $'three\nthree\n'
check "uniq $work/lines" 0 $'one\ntwo\nthree\n'
check "uniq -c $work/lines" 0 $'      2 one\n      1 two\n      2 three\n'
check "uniq -u $work/lines" 0 $'two\n'
check "uniq -d $work/lines | rev" 0 $'eno\neerht\n'
check 'echo.exe "'$'\xe9\xa6\x99\xe6\xb8\xaf'' abc" | rev' 0 $'cba \u6e2f\u9999\n'
check 'printenv PATH' 0 "$bin"$'\n'
check 'printenv NIXSPAN_UNSET' 1
check 'sleep 0' 0
check 'sleep 1' 0
