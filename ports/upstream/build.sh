# Other upstream commands use the same freestanding target and gnulib ABI.
upstream_source(){
    local package=$1 version=$2 digest=$3 compression=xz
    case $package in tree|gnu-which) compression=gz ;; esac
    shift 3
    local file=${package}_$version.orig.tar.$compression
    local archive=build/upstream/$file
    [[ ! -L $archive ]]
    if [[ ! -f $archive ]]; then
        curl -fsSL --proto '=https' --retry 2 --remove-on-error \
            "https://deb.debian.org/debian/pool/main/${package:0:1}/$package/$file" -o "$archive"
    fi
    echo "$digest  $archive" | sha256sum -c -
    bsdtar -xf "$archive" -C "$work" "$@"
}

prepare_external(){
    local dir=$work/diffutils-3.12 name
    upstream_source diffutils 3.12 7c8b7f9fc8609141fdea9cece85249d308624391ff61dedaf528fcb337727dfd \
        diffutils-3.12/{COPYING,src,lib}
    local flags=(-Iports/upstream/diffutils)
    local support=()
    for name in "$dir/src/system.c" "$dir/lib"/{cmpbuf,c-stack,xstdopen,stdopen,diagnose}.c; do
        "${compiler[0]}" "${flags[@]}" "${compiler[@]:1}" -I"$dir/lib" -I"$dir/src" "$name" -o "$work/${name##*/}.obj"
        support+=("$work/${name##*/}.obj")
    done
    "$tools/llvm-lib.exe" /out:"$obj/diffutils.lib" "${support[@]}"
    "${compiler[0]}" "${flags[@]}" "${compiler[@]:1}" -I"$dir/lib" -I"$dir/src" "$dir/src/cmp.c" -o "$obj/cmp.o"
    cp "$dir/COPYING" "$native/COPYING.diffutils"

    dir=$work/util-linux-2.42.4
    util_linux_source text-utils/rev.c COPYING
    "${compiler[0]}" -I"$dir/include" -include ports/upstream/rev.h \
        "${compiler[@]:1}" "$dir/text-utils/rev.c" -o "$obj/rev.o"
    sed -n '1,/\*\//p' "$dir/text-utils/rev.c" > "$native/COPYING.rev"

    upstream_source grep 3.12 2649b27c0e90e632eadcd757be06c6e9a4f48d941de51e7c0f83ff76408a07b9 \
        grep-3.12/{COPYING,src,lib}
    upstream_source sed 4.9 6e226b732e1cd739464ad6862bd1a1aba42d7982922da7a53519631d24975181 \
        sed-4.9/{COPYING,basicdefs.h,sed,lib}
    upstream_source findutils 4.11.0 bfd19cb06cc71f3352d567e90284d8cdac02ac89774bbeadf0b533b0c11432fd \
        findutils-4.11.0/{COPYING,find,lib,gl/lib}
    local program units=() target private=()
    for program in grep sed find; do
        support=()
        private=()
        if [[ $program == grep ]]; then
            dir=$work/grep-3.12
            # grep's own search.h must precede the POSIX search tree API.
            private=(-I"$dir/src")
            units=(src/grep src/{dfasearch,kwsearch,kwset,searchutils} lib/{colorize-posix,dfa,localeinfo})
        elif [[ $program == sed ]]; then
            dir=$work/sed-4.9
            units=(sed/sed sed/{compile,debug,execute,mbcs,regexp,utils} lib/{dfa,localeinfo,mkostemp,strverscmp})
        else
            dir=$work/findutils-4.11.0
            units=(find/{ftsfind,exec,finddata,fstype,parser,pred,print,sharefile,tree,util}
                lib/{bugreports,buildcmd,dircallback,extendbuf,fdleak,findutils-version,listfile,printquoted,qmark,regextype,safe-atoi,splitstring}
                gl/lib/{modf,opendir-safer,timespec-sub,trunc})
        fi
        for name in "${units[@]}"; do
            target="$work/$program-${name##*/}.obj"
            if [[ ${name##*/} == "$program" || $name == find/ftsfind ]]; then
                target="$obj/$program.o"
            else
                support+=("$target")
            fi
            "${compiler[0]}" -I"ports/upstream/$program" "${private[@]}" "${compiler[@]:1}" \
                -I"$dir" -I"$dir/lib" -I"$dir/src" -I"$dir/sed" -I"$dir/find" -I"$dir/gl/lib" "$dir/$name.c" -o "$target"
        done
        "$tools/llvm-lib.exe" /out:"$obj/$program.lib" "${support[@]}"
        cp "$dir/COPYING" "$native/COPYING.$program"
    done
}

prepare_inspection(){
    local dir name
    local compat=("${compiler[@]}" -std=gnu17)
    upstream_source vim 9.1.1230 203640cca8fa97603868ef42f34eeb723803ab15fd141b68b1cba54b7993b2bf \
        vim-9.1.1230/src/xxd/xxd.c
    dir=$work/vim-9.1.1230/src/xxd
    "${compat[@]}" "$dir/xxd.c" -o "$obj/xxd.o"
    sed -n '1,/\*\//p' "$dir/xxd.c" > "$native/COPYING.xxd"

    upstream_source tree 2.2.1 68ac45dc78c0c311ada06200ffc3c285e74223ba208061f8d15ffac25e44b2ec tree-2.2.1
    dir=$work/tree-2.2.1
    # LLP64: ssize_t is 64-bit but long is 32-bit in the filelimit diagnostics.
    sed -i 's/%ld entries exceeds filelimit/%zd entries exceeds filelimit/' "$dir"/{list,tree}.c
    local support=()
    for name in list hash color file filter info unix xml json html strverscmp; do
        "${compat[@]}" -include ports/upstream/tree.h "$dir/$name.c" -o "$work/tree-$name.obj"
        support+=("$work/tree-$name.obj")
    done
    "${compat[@]}" -include ports/upstream/tree.h "$dir/tree.c" -o "$obj/tree.o"
    "$tools/llvm-lib.exe" /out:"$obj/tree.lib" "${support[@]}"
    cp "$dir/LICENSE" "$native/COPYING.tree"

    upstream_source gnu-which 2.21+dfsg 0d3cfbda99a560b024006d785c9c4cc5605736948ce63b446776a278d58cbdab gnu-which-2.21+dfsg
    dir=$work/gnu-which-2.21+dfsg
    support=()
    for name in which bash tilde/tilde tilde/shell; do
        "${compat[0]}" -Iports/upstream/which -I"$dir" -DHAVE_CONFIG_H -Dmain=which_main -Wno-deprecated-non-prototype -Wno-parentheses \
            "${compat[@]:1}" "$dir/$name.c" -o "$work/which-${name##*/}.obj"
        support+=("$work/which-${name##*/}.obj")
    done
    "${cc[@]}" "${platform[@]}" /Fo"$obj/which.o" ports/upstream/which/start.c
    "$tools/llvm-lib.exe" /out:"$obj/which.lib" "${support[@]}"
    cp "$dir/COPYING" "$native/COPYING.which"
}

util_linux_source(){
    local path paths=(util-linux-2.42.4/include)
    for path in "$@"; do paths+=("util-linux-2.42.4/$path"); done
    upstream_source util-linux 2.42.4 fbd62a100ab7bb8746ba0661255c3c48185b1e9021507c624da01fbc696330ec \
        "${paths[@]}"
}

prepare_column(){
    local dir=$work/util-linux-2.42.4 name source target
    local smart=$dir/libsmartcols/src
    util_linux_source lib libsmartcols/src text-utils/column.c Documentation/licenses/COPYING.LGPL-2.1-or-later
    sed 's/@LIBSMARTCOLS_VERSION@/2.42.4/g' "$smart/libsmartcols.h.in" > "$smart/libsmartcols.h"
    # Omit the unused Linux virtual-console reset inline from the build header.
    sed '/^static inline void reset_virtual_console(/,/^}/d' "$dir/include/ttyutils.h" > "$smart/ttyutils.h"
    local flags=("${compiler[0]}" -I"$smart" -I"$dir/include" -include ports/upstream/column.h "${compiler[@]:1}")
    local support=()
    for source in "$smart"/{iter,symbols,cell,column,line,table,print,print-api,version,calculate,grouping,walk,init}.c \
        "$dir"/lib/{strv,strutils,colors,color-names,mbsalign,ttyutils,jsonwrt,buffer,debug}.c \
        ports/upstream/column/{wide-string,scan-sets}.c; do
        target="$work/col-${source##*/}.obj"
        "${flags[@]}" "$source" -o "$target"
        support+=("$target")
    done
    "${flags[@]}" "$dir/text-utils/column.c" -o "$obj/column.o"
    "$tools/llvm-lib.exe" /out:"$obj/column.lib" "${support[@]}"
    {
        sed -n '1,/\*\//p' "$dir/text-utils/column.c"
        for name in "$smart"/*.c "$dir"/lib/{strv,mbsalign}.c; do
            sed -n '1,/\*\//p' "$name"
        done
        cat "$dir/Documentation/licenses/COPYING.LGPL-2.1-or-later"
    } > "$native/COPYING.column"
}
