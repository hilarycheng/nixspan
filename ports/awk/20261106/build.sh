# Sourced by tools/llvm.sh after preparing the parser on the build host.
awk_port()(
    local version=20261106 commit=72e9b56caddb4a6f8d1405315a5183c26b8650a4
    local hash=b59f2ec3f40e7446d2ca3793c829800834faf95d929eafb623c5331238eb8c9e
    local src=build/awk work source port
    local archive=$src/awk-$version.tar.gz
    [[ -f $archive && ! -L $archive ]]
    echo "$hash  $archive" | sha256sum -c -
    (cd "$src"; sha256sum -c generated.sha256)
    mkdir -p "$out/ports"
    work=$(mktemp -d "$obj/awk.XXXXXXXX")
    trap 'rm -rf -- "$work"' EXIT
    source tools/host/make-patch.sh
    bsdtar -xf "$archive" -C "$work"
    source="$work/awk-$commit"
    cp "$src"/{awkgram.tab.c,awkgram.tab.h,proctab.c} "$source"
    local recipe=ports/awk/$version
    "$work/usr/bin/patch.exe" --batch --forward --fuzz=0 -p1 -d "$source" < "$recipe/parse-win64.patch"
    port=$(cygpath -am "$recipe")
    "$work/usr/bin/make.exe" -j1 -s -C "$source" -f "$port/nixspan.mk" \
        -o proctab.c -o awkgram.tab.c -o awkgram.tab.h NX_PORT="$port" \
        NX_SRC="$(cygpath -am src)" NX_SDK="$(cygpath -am include)" nixspan-objs
    "${cc[@]}" /UNATIVE /MD /Gy /DNIXSPAN_HOSTED_FILES /Isrc /Iinclude /Fo"$work/" src/fs.c src/hosted-fs.c
    "${cc[@]}" /UNATIVE /MD /Gy /DNIXSPAN_HOSTED_FILES /Isrc /Iinclude /Iinclude/libc /Fo"$work/identity.obj" src/identity.c
    "${cc[@]}" /UNATIVE /MD /Gy /Fo"$work/hosted.obj" src/hosted.c
    "$tools/lld-link.exe" /nologo /wx /incremental:no /dynamicbase /highentropyva /nxcompat \
        /guard:cf /cetcompat /subsystem:console /stack:8388608 /include:main /opt:ref /threads:1 \
        /manifest:embed /manifestinput:tools/utf8.manifest /out:"$out/ports/awk.exe" \
        /map:"$obj/awk.map" "$source"/*.o "$work"/{hosted,hosted-fs,identity,fs}.obj kernel32.lib ntdll.lib msvcrt.lib
    cp "$source/LICENSE" "$out/ports/awk-LICENSE"
    "$tools/llvm-readobj.exe" --coff-imports --file-headers --coff-load-config "$out/ports/awk.exe" |
        awk '$1=="Name:" { print $2; count++; if(tolower($2) ~ /^(msys-2.0|cygwin1)\.dll$/) bad=1 }
             $1=="Subsystem:" && $2=="IMAGE_SUBSYSTEM_WINDOWS_CUI" { win=1 }
             $1=="GuardCFCheckDispatch:" && $2 ~ /^0x[1-9a-fA-F]/ { cfg=1 }
             END {exit bad || !count || !win || !cfg}'
    "$out/ports/awk.exe" --version
)
awk_check()(
    local tmp exe script
    [[ -f $out/fish.exe && -f $out/ports/awk.exe ]]
    tmp=$(mktemp -d "$out/awk-test.XXXXXXXX")
    trap 'rm -rf -- "$tmp"' EXIT
    exe=$PWD/$out/fish.exe
    script=$(cygpath -am tests/awk.fish)
    mkdir -p "$tmp/home" "$tmp/"$'\xe9\xa6\x99\xe6\xb8\xaf'" awk"
    printf 'private fixture\n' > "$tmp/sibling"
    # MSYS ln may be configured to copy. Require an actual NTFS hard link.
    fsutil.exe hardlink create "$(cygpath -aw "$tmp/$'\xe9\xa6\x99\xe6\xb8\xaf' awk/linked-file")" "$(cygpath -aw "$tmp/sibling")"
    [[ "$tmp/"$'\xe9\xa6\x99\xe6\xb8\xaf'" awk/linked-file" -ef "$tmp/sibling" ]]
    export MSYS2_ENV_CONV_EXCL='PATH;HOME'
    HOME=$(cygpath -au "$tmp/home")
    export HOME TERM=xterm-256color LANG=C.UTF-8
    (cd "$tmp/"$'\xe9\xa6\x99\xe6\xb8\xaf'" awk"; PATH=/bin "$exe" -N -P "$script")
    [[ $(cat "$tmp/sibling") == 'private fixture' && ! -e "$tmp/unwanted" ]]
)
if [[ $1 == awk ]]; then awk_port; else awk_check; fi
