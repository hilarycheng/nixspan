if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../../tools/quiet-build.sh" "$0" "$@"
fi
gnu_programs=(true false echo cat pwd wc rmdir basename dirname unlink head printenv paste cut tr expand unexpand fold comm join uname hostname whoami tty stty yes tee chmod chown groups nproc
    pathchk readlink realpath id base64 md5sum sha256sum nohup uniq tsort mktemp uptime touch mkdir rm date kill env sleep tail ls nl tac od du sort split printf seq cp mv ln df stat
    arch b2sum base32 basenc cksum csplit dd dir dircolors fmt install logname numfmt pr sha1sum sha224sum sha384sum sha512sum shuf sum test truncate vdir)
external_programs=(cmp rev grep sed find strings xxd tree which column file more)

# Use the Native linker and PE checks shared by the other utilities.
gnu_prepare()(
    if declare -F sdk_component >/dev/null; then sdk_component coreutils; fi
    local recipe=ports/coreutils/9.7 archive=build/upstream/coreutils_9.7.orig.tar.xz
    local digest=e8bb26ad0293f9b5a1fc43fb42ba970e312c66ce92c1b0b16713d7500db251bf
    local work src resource unit
    [[ ! -L $archive ]]
    if [[ ! -f $archive ]]; then
        curl -fsSL --proto '=https' --retry 2 --remove-on-error \
            "https://deb.debian.org/debian/pool/main/c/coreutils/coreutils_9.7.orig.tar.xz" -o "$archive"
    fi
    echo "$digest  $archive" | sha256sum -c -
    work=$(mktemp -d "$obj/gnu.XXXXXXXX")
    trap 'rm -rf -- "$work"' EXIT
    bsdtar -xf "$archive" -C "$work" coreutils-9.7/{lib,src,COPYING}
    src=$work/coreutils-9.7
    local original
    original=$(sha256sum "$src/src/stty.c")
    python.exe -B "$recipe/headers.py" "$src" "$work/include"
    cp "$work/include"/getopt*.h "$src/lib"/getopt*.h "$obj/"
    python.exe -B tools/cross/unicode.py > "$work/include/unicode.inc"
    source tools/host/stb-sprintf.sh
    cp "$fmt" "$work/include/"
    resource=$("$tools/clang.exe" -print-resource-dir)
    local compiler=("$tools/clang.exe" --target=x86_64-pc-windows-msvc -std=gnu23 -O2
        -ffreestanding -fno-ms-compatibility -fno-short-wchar -U_WIN32 -U_WIN64 -D__NIXSPAN__ -DNATIVE
        -nostdinc -fno-builtin -funwind-tables -fstack-protector-strong -Xclang -cfguard
        -ffunction-sections -fdata-sections -c -I"$recipe" -I"$work/include" -I"$src/lib" -I"$src/src"
        -Iinclude/posix -Iinclude/libc -Iinclude -I"$resource/include" -Iinclude/freestanding)
    local lib=(alignalloc argmatch argv-iter basename-lgpl basename c-ctype c-strcasecmp chownat
        close-stream closeout cycle-check dirname-lgpl dirname dup-safer-flag dup-safer error
        exitfail fadvise fd-reopen fd-safer-flag fd-safer filemode fopen-safer fts full-read full-write getndelim2
        getopt getopt1 getugroups hard-locale hash i-ring ialloc imaxtostr isapipe linebuffer
        long-options memcasecmp memchr2 memcmp2 memcoll memrchr mgetgroups modechange nproc
        obstack open-safer opendirat physmem progname propername-lite quotearg rawmemchr readtokens0
        root-dev-ino safe-read safe-write stripslash umaxtostr userspec version-etc-fsf
        version-etc xalignalloc xalloc-die xdectoimax xdectoumax xfts xgetcwd xgetgroups
        xgethostname xmalloc xmemcoll xstrtoimax xstrtol xstrtoul xstrtoumax
        areadlink-with-size base64 canonicalize closein fdutimensat file-set filenamecat
        filenamecat-lgpl fprintftime gettime gettime-res hash-pjw hash-triple-simple
        malloc/scratch_buffer_grow malloc/scratch_buffer_grow_preserve md5 md5-stream
        parse-datetime posixtm posixver readtokens settime sha256 sha256-stream tempname time_rz
        c-file-type dirchownmod file-type mkancesdirs mkdir-p savewd write-any-file yesno
        acl-errno-valid c-strncasecmp c-strtod cl-strtod dtoastr dtotimespec file-has-acl
        filevercmp ftoastr human idcache ldtoastr malloc/dynarray_resize mbswidth mkstemp-safer
        mpsort nstrftime regex sig2str strsignal tmpdir xnanosleep xprintf xstrtol-error
        acl-internal copy-acl di-set exclude get-permissions ino-map mountlist openat-safer qcopy-acl set-permissions
        allocator areadlink areadlinkat careadlinkat chdir-long cloexec openat-die openat-proc
        save-cwd selinux-at xstrtod
        c-strtold cl-strtold heap mkostemp pthread-cond pthread-mutex pthread-thread rand-isaac randread
        strnumcmp unicodeio unistr/u8-uctomb xstrtold
        areadlinkat-with-size backup-find backup-rename backupfile buffer-lcm hash-triple
        qset-acl renameatu same savedir set-acl targetdir unlinkdir utimecmp fsusage xasprintf xvasprintf
        base32 chmodat crc gethrxtime randint randperm read-file sha1 sha1-stream sha512 sha512-stream
        skipchars sm3 sm3-stream strintcmp)
    local units=(src/format.c ports/procps-ng/4.0.4/term/float.c "$recipe/platform.c" "$recipe/runtime.c" "$recipe/traversal.c" src/posix/{checked,clock,locale,process,scan,select,session,signals,strcasestr,strings,termios,utf8,wcstok,wide_io}.c
        "$src/src"/{blake2/blake2b-ref,blake2/b2sum,cksum,crctab,sum}.c
        "$src/src"/{chown-chown,chown-core,copy,cp-hash,force-link,find-mount-point,expand-common,group-list,iopoll,ls-ls,operand2sig,temp-stream,prog-fprintf,relpath,remove,show-date,set-fields,uname-uname}.c)
    for unit in "${lib[@]}"; do units+=("$src/lib/$unit.c"); done
    # Keep main objects out of the archive even when a gnulib file shares a name.
    local jobs=() members=() flags=() dest pid
    for unit in "${units[@]}" "${gnu_programs[@]}"; do
        flags=()
        if [[ $unit == *.c ]]; then
            if [[ $unit == src/format.c ]]; then flags=(-DNX_STB_FLOAT); fi
            if [[ $unit == */fts.c ]]; then flags=(-Dfts_open=nx_gnulib_fts_open); fi
            if [[ $unit == */savewd.c ]]; then flags=(-DNX_SAVEWD); fi
            if [[ $unit == */exclude.c ]]; then flags=(-DGNULIB_MCEL_PREFER=1); fi
            if [[ $unit == */blake2/*.c ]]; then flags=(-DHAVE_CONFIG_H); fi
            dest="$work/${unit##*/}.obj"
            members+=("$dest")
        else
            dest="$obj/$unit.o"
            case $unit in
                kill) flags=(-Dkill=nx_utility_kill); unit="$src/src/kill.c" ;;
                arch) unit="$src/src/uname-arch.c" ;;
                dir|vdir) unit="$src/src/ls-$unit.c" ;;
                base32|base64) flags=(-DBASE_TYPE="${unit#base}"); unit="$src/src/basenc.c" ;;
                basenc) flags=(-DBASE_TYPE=42); unit="$src/src/basenc.c" ;;
                md5sum|sha*sum|sum|cksum|b2sum)
                    local hash=${unit%sum}
                    case $unit in
                        b2sum) hash=blake2 ;;
                        sum|cksum) hash=$unit ;;
                    esac
                    flags=(-DHASH_ALGO_${hash^^}=1 -DHAVE_CONFIG_H)
                    unit="$src/src/digest.c" ;;
                dd)
                    # GNU dd rejects unsupported open flags when their value is zero.
                    flags=(-DO_DIRECT=0 -DO_DSYNC=0 -DO_NOATIME=0 -DO_NOLINKS=0 -DO_RSYNC=0 -DO_SYNC=0 -DO_TEXT=0)
                    unit="$src/src/dd.c" ;;
                *) unit="$src/src/$unit.c" ;;
            esac
        fi
        "${compiler[@]}" "${flags[@]}" "$unit" -o "$dest" &
        jobs+=("$!")
        if (( ${#jobs[@]} >= ${NIXSPAN_JOBS:-6} )); then
            for pid in "${jobs[@]}"; do wait "$pid" || exit 1; done
            jobs=()
        fi
    done
    for pid in "${jobs[@]}"; do wait "$pid" || exit 1; done
    "$tools/llvm-lib.exe" /out:"$obj/gnu.lib" "${members[@]}"
    source ports/upstream/build.sh
    if [[ -z ${NX_UTILS:-} || " $NX_UTILS " == *" strings "* ]]; then
        source ports/upstream/binutils/build.sh
        prepare_binutils
    fi
    if [[ -z ${NX_UTILS:-} || " $NX_UTILS " =~ [[:space:]](tree|xxd|which)[[:space:]] ]]; then
        prepare_inspection
    fi
    if [[ -z ${NX_UTILS:-} || " $NX_UTILS " == *" column "* ]]; then
        prepare_column
    fi
    if [[ -z ${NX_UTILS:-} || " $NX_UTILS " == *" file "* ]]; then
        source ports/upstream/file/build.sh
        prepare_file
    fi
    if [[ -z ${NX_UTILS:-} || " $NX_UTILS " == *" more "* ]]; then
        source ports/upstream/more/build.sh
        prepare_more
    fi
    for unit in cmp rev grep sed find; do
        if [[ -z ${NX_UTILS:-} || " $NX_UTILS " == *" $unit "* ]]; then
            prepare_external
            break
        fi
    done
    echo "$original" | sha256sum -c -
    cp "$src/COPYING" "$native/COPYING.coreutils"
)
