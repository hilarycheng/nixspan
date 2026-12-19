# Run with Bash on the build host. Use disposable marker files for every image.
set -euo pipefail
cd "$(dirname "$0")/.."
source ports/bash/5.3.20/publish.sh
sbase_programs=(cat grep)
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
slot="$work/installed "$'\xe9\xa6\x99\xe6\xb8\xaf'" & test"
stage="$work/stage space"
manifest=$work/checks
prepare(){
    mkdir -p "$stage/bin"
    for file in sbase-LICENSE bash.exe bin/{cat,grep,bash}.exe; do
        printf '%s\n' "$1" > "$stage/$file"
    done
}
verify(){
    local f
    for f in sbase-LICENSE bash.exe bin/{cat,grep,bash}.exe; do
        [[ $(<"$1/$f") == "$2" ]]
    done
}
publish(){ publish_bash "$stage" "$slot" "$manifest"; }
reject(){
    if publish > "$work/result" 2>&1; then echo "Unexpected success" >&2; exit 1; fi
    verify "$slot" old
    verify "$stage" new
}
prepare old
publish
verify "$slot" old
prepare old
publish
verify "$stage" old
prepare new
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
if ln -s "$stage/bin/cat.exe" "$slot/bin/link.exe" 2>/dev/null; then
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
