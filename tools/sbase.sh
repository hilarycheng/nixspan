# Sourced by tools/llvm.sh after building the sysroot and nsh.
sbase(){
    local src=build/upstream/sbase-0.1
    local archive=$src.tar.gz
    local hash=86f6bb67bcc7df3ba7a3f11da72eaeb2cf58c23e9a35a7dbcd316395d934c634
    # Keep upstream true.exe and its object separate from the nsh helper.
    local obj=$out/obj/sbase native=$out/sbase
    local dir name
    for dir in build/upstream "$src" "$obj" "$native"; do
        [[ ! -L $dir ]]
        mkdir -p "$dir"
    done
    [[ ! -L $archive ]]
    if [[ ! -f $archive ]]; then
        curl -fsSL --proto '=https' --retry 2 --remove-on-error "https://dl.suckless.org/sbase/${archive##*/}" -o "$archive"
    fi
    echo "$hash  $archive" | sha256sum -c -
    bsdtar -xf "$archive" -C build/upstream
    cp "$src/LICENSE" "$native/LICENSE"

    local programs=(true false echo cat pwd wc mkdir rm ls cp mv touch rmdir
                    basename dirname unlink head tail rev uniq printenv sleep
                    paste cut tr expand unexpand fold comm join cmp split strings tsort pathchk sort find grep)
    local helpers=(libutil/{eprintf,fshut,putword,concat,writeall,mkdirp,strlcpy,ealloc,recurse}
                   libutil/{strtonum,strlcat,strsep,memmem,linecmp,getlines,parseoffset,eregcomp,strcasestr}
                   libutf/{rune,runetype,fgetrune,fputrune,utf,utftorunestr,lowerrune,upperrune}
                   libutf/is{space,print,cntrl,alnum,alpha,blank,digit,graph,punct,xdigit}rune)
    local sources=() members=() mixed_sign=("$src/libutil/enmasse.c")
    # Compile every command directly from the verified archive.
    sources+=(tools/sbase/{copy-check,find-nt,ls-nt,rm-nt,util-nt}.c)
    members+=("$obj"/{find-nt,ls-nt,util-nt,remove}.obj)
    members+=("$obj/copy-check.obj" "$obj/fnck.obj" "$obj/copy.obj" "$obj/enmasse.obj" "$obj/unescape.obj")
    for name in "${programs[@]}"; do
        case $name in
            find|rm|ls) continue ;;
            tail|paste|sort) mixed_sign+=("$src/$name.c") ;;
            *) sources+=("$src/$name.c") ;;
        esac
    done
    for name in "${helpers[@]}"; do
        sources+=("$src/$name.c")
        members+=("$obj/${name##*/}.obj")
    done
    # getcwd converts up to 4096 UTF-16 units to UTF-8.
    # Upstream echo decrements argc and walks argv to its NULL terminator.
    # libutil/eprintf.c always exits. Tell Clang about it before parsing touch.c.
    printf '%s\n' '_Noreturn void eprintf(const char *,...);' > "$obj/fatal.h"
    local compile=("${cc[@]}" /I"$sys/include" /Itools/sbase /I"$src" /I"$src/libutil"
                   /FI"$obj/fatal.h" /DPATH_MAX=12288 /DNAME_MAX=255 /DSSIZE_MAX=LLONG_MAX
                   /D_POSIX_NAME_MAX=14 /D_POSIX_PATH_MAX=256)
    "${compile[@]}" /clang:-Wno-unused-but-set-parameter /Fo"$obj/" "${sources[@]}"
    # Keep operand validation outside the upstream rm parser.
    "${compile[@]}" /Dmain=upstream_rm /Fo"$obj/rm.obj" "$src/rm.c"
    "${compile[@]}" /clang:-Wno-sign-compare /clang:-Wno-unused-but-set-global /Dreaddir=ls_readdir \
        /Dgetcwd=ls_getcwd /Dchdir=ls_chdir /Fo"$obj/ls.obj" "$src/ls.c"
    "${compile[@]}" /clang:-Wno-unused-parameter /Fo"$obj/remove.obj" "$src/libutil/rm.c"
    "${compile[@]}" /Fo"$obj/copy.obj" "$src/libutil/cp.c"
    "${compile[@]}" /clang:-Wno-sign-compare /Fo"$obj/" "${mixed_sign[@]}"
    # Octal escape 377 emits the full byte 0xff.
    "${compile[@]}" /J /Fo"$obj/unescape.obj" "$src/libutil/unescape.c"
    "${compile[@]}" /Dfnck=upstream_fnck /Fo"$obj/fnck.obj" "$src/libutil/fnck.c"
    # Stop on traversal errors instead of silently returning partial success.
    "${compile[@]}" /clang:-Wno-unused-parameter /Dopendir=find_opendir /Dclosedir=find_closedir \
        /Dweprintf=eprintf /Fo"$obj/find.obj" "$src/find.c"
    "$tools/llvm-lib.exe" /out:"$obj/libutil.lib" "${members[@]}"
    for name in "${programs[@]}"; do
        # Recursive cp keeps three PATH_MAX buffers per level. Reserve stack on demand.
        local extra=()
        if [[ $name == rm ]]; then extra+=("$obj/rm-nt.obj"); fi
        if [[ $name == cp || $name == mv || $name == ls ]]; then extra+=(/stack:8388608); fi
        link_native "$name" "$obj/$name.obj" "$obj/libutil.lib" "${extra[@]}"
        awk -v program="$name" '
            BEGIN {
                want["entry"]="crt0.obj"
                want["main"]=program ".obj"
                if (program=="rm") {
                    want["main"]="rm-nt.obj"
                    want["upstream_rm"]="rm.obj"
                }
                if (program=="ls" || program=="find") {
                    want["getpwuid"]=want["getgrgid"]="libc:identity.obj"
                    want["reallocarray"]="libc:heap.obj"
                }
                if (program=="echo") want["fputs"]="libc:stream.obj"
                if (program=="cat") {
                    want["open"]="libc:fs.obj"
                    want["read"]=want["write"]="libc:io.obj"
                    want["perror"]="libc:stream.obj"
                    want["strerror"]="libc:string.obj"
                }
                if (program=="pwd") want["getcwd"]="libc:fs.obj"
                if (program=="mkdir") {want["mkdir"]="libc:fs.obj";want["umask"]="libc:identity.obj"}
                if (program=="find") {
                    want["fnmatch"]="libc:fnmatch.obj"
                    want["clock_gettime"]="libc:calendar.obj"
                    want["opendir"]=want["lstat"]="libc:fs.obj"
                }
                if (program=="cp") want["creat"]="libc:fs.obj"
                if (program=="mv") want["rename"]="libc:fs.obj"
                if (program=="touch") {
                    want["futimens"]=want["utimensat"]="libc:fs.obj"
                    want["strptime"]="libc:calendar.obj"
                }
                if (program=="rmdir" || program=="unlink") want[program]="libc:fs.obj"
                if (program=="basename" || program=="dirname") want[program]="libc:string.obj"
                if (program=="head" || program=="rev" || program=="uniq") want["getline"]="libc:stream.obj"
                if (program=="sleep" || program=="tail") want["sleep"]="libc:calendar.obj"
                if (program=="printenv") want["getenv"]="libc:env.obj"
                if (program=="sort") want["strtod"]=want["qsort"]="libc:convert.obj"
                if (program=="grep") {
                    want["regcomp"]=want["regexec"]="libc:regex.obj"
                    want["getline"]=want["fmemopen"]="libc:stream.obj"
                    want["strcasecmp"]="libc:string.obj"
                }
                if (program=="cmp" || program=="split") want["getc"]="libc:stream.obj"
                if (program=="split") want["putc"]="libc:stream.obj"
                if (program=="expand" || program=="unexpand") want["strcspn"]="libc:string.obj"
                if (program=="join") want["strpbrk"]="libc:string.obj"
                if (program=="pathchk") want["strspn"]="libc:string.obj"
                if (program=="rm") {
                    want["openat"]=want["unlinkat"]=want["fstatat"]="libc:fs.obj"
                    want["fdopendir"]="libc:fs.obj"
                }
                if (program=="ls") {
                    want["opendir"]=want["readdir"]="libc:fs.obj"
                    want["strftime"]="libc:calendar.obj"
                    want["qsort"]="libc:convert.obj"
                }
                if (program=="wc") {
                    want["bsearch"]="libc:convert.obj"
                    want["printf"]="libc:format.obj"
                }
            }
            $2 in want && $4==want[$2] { delete want[$2] }
            END {
                for (symbol in want) {
                    print program, "expected", symbol, "from", want[symbol] > "/dev/stderr"
                    failed=1
                }
                exit failed
            }
        ' "$obj/$name.map"
        echo "$name.exe imports ntdll.dll"
    done
}
sbase
bash tests/sbase.sh "$out"
