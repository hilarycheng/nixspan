# Other upstream commands use the same freestanding target and gnulib ABI.
upstream_source(){
    local package=$1 version=$2 digest=$3
    shift 3
    local file=${package}_$version.orig.tar.xz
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
    upstream_source util-linux 2.42.4 fbd62a100ab7bb8746ba0661255c3c48185b1e9021507c624da01fbc696330ec \
        util-linux-2.42.4/{include,text-utils/rev.c,COPYING}
    "${compiler[0]}" -I"$dir/include" -include ports/upstream/rev.h \
        "${compiler[@]:1}" "$dir/text-utils/rev.c" -o "$obj/rev.o"
    sed -n '1,/\*\//p' "$dir/text-utils/rev.c" > "$native/COPYING.rev"
}
