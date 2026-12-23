# Run with Bash on the build host. Use disposable marker files for every image.
set -euo pipefail
cd "$(dirname "$0")/.."
source ports/bash/5.3.20/publish.sh
utility_programs=(cat grep)
utility_licenses=(COPYING.coreutils COPYING.binutils)
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
slot="$work/installed "$'\xe9\xa6\x99\xe6\xb8\xaf'" & test"
stage="$work/stage space"
manifest=$work/checks
prepare(){
    mkdir -p "$stage/bin"
    for file in "${utility_licenses[@]}" bash.exe bin/{cat,grep,bash}.exe bin/{cat,grep}.nx.dll; do
        printf '%s\n' "$1" > "$stage/$file"
    done
}
verify(){
    local f
    for f in "${utility_licenses[@]}" bash.exe bin/{cat,grep,bash}.exe bin/{cat,grep}.nx.dll; do
        [[ $(<"$1/$f") == "$2" ]]
    done
}
publish(){ publish_bash "$stage" "$slot" "$manifest"; }
reject(){
    if publish > "$work/result" 2>&1; then echo "Unexpected success at line ${BASH_LINENO[0]}" >&2; exit 1; fi
    verify "$slot" old
    verify "$stage" new
}
prepare old
publish
verify "$slot" old
prepare old
publish
verify "$stage" old
ln "$slot/bin/bash.exe" "$work/alias.exe"
if publish > "$work/result" 2>&1; then exit 1; fi
rm -- "$work/alias.exe"
verify "$slot" old
verify "$stage" old
echo "PASS identical package hashes do not hide a hard link"
prepare new
(
    stat(){ return 1; }
    reject
)
for entry in bash.exe bin/bash.exe bin/cat.exe; do
    ln "$stage/$entry" "$work/alias.exe"
    reject
    rm -- "$work/alias.exe"
done
echo "PASS hard-linked launchers and Native commands are rejected"
for entry in gr_console.exe gr_data.exe gr.dot.exe .extra.exe; do
    printf unexpected > "$slot/bin/$entry"
    reject
    [[ $(<"$slot/bin/$entry") == unexpected ]]
    rm -- "$slot/bin/$entry"
done
mkdir "$slot/bin/gr_directory.exe"
reject
rmdir "$slot/bin/gr_directory.exe"
printf unexpected > "$stage/bin/gr_console.exe"
reject
rm -- "$stage/bin/gr_console.exe"
if MSYS=winsymlinks:nativestrict ln -s "$stage/bin/cat.exe" "$slot/bin/link.exe" 2>/dev/null; then
    reject
    rm -- "$slot/bin/link.exe"
fi
echo "PASS unrelated entries and completion fixtures stay out of Bash packages"

# Inject rename failures on each side of the directory exchange.
for blocked in "$slot" "$stage"; do
    (
        rename_bash_package(){
            if [[ $1 == "$blocked" ]]; then return 1; fi
            command mv -T -- "$1" "$2"
        }
        reject
    )
done
echo "PASS failed directory renames preserve the earlier Bash package"
publish
verify "$slot" new
verify "$slot".previous.*/package old
echo "PASS complete Bash package replacement and retained prior version"

# A separate package opts into a fixed adapter set and two console images.
slot="$work/clients"
prepare_clients(){
    prepare "$1"
    mkdir -p "$stage/ports"
    for file in bin/{nc,telnet,curl}.{exe,nx.dll} ports/{nc.exe,telnet.exe,busybox-LICENSE}; do
        printf '%s\n' "$1" > "$stage/$file"
    done
}
prepare_clients old
if publish > "$work/result" 2>&1; then exit 1; fi
publish(){ publish_bash "$stage" "$slot" "$manifest" 1; }
publish
prepare_clients new
for entry in bin/curl.exe ports/nc.exe ports/telnet.exe; do
    for dir in "$stage" "$slot"; do
        ln "$dir/$entry" "$work/alias.exe"
        reject
        [[ $(<"$slot/$entry") == old && $(<"$stage/$entry") == new ]]
        rm -- "$work/alias.exe"
    done
done
echo "PASS hard links in either client package prevent replacement"
for entry in ports/curl.exe ports/.other bin/other.exe; do
    printf unexpected > "$stage/$entry"
    reject
    rm -- "$stage/$entry"
done
mv "$stage/ports/nc.exe" "$work/nc.exe"
reject
mv "$work/nc.exe" "$stage/ports/nc.exe"
mv "$stage/ports" "$work/real"
if MSYS=winsymlinks:nativestrict ln -s "$work/real" "$stage/ports" 2>/dev/null; then
    reject
    rm -- "$stage/ports"
fi
mv "$work/real" "$stage/ports"
publish
verify "$slot" new
[[ $(<"$slot/ports/nc.exe") == new && $(<"$slot/bin/curl.exe") == new ]]
echo "PASS opt-in client package checks missing, extra and redirected entries"
