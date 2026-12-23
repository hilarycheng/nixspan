prepare_file(){
    local archive=build/upstream/file-5.48.tar.gz dir=$work/file-5.48 name
    local digest=ed14656883b23a364b4057c05595d93252da9bc473d30106519519d0da141283
    [[ ! -L $archive ]]
    if [[ ! -f $archive ]]; then
        curl -fsSL --proto '=https' --retry 2 --remove-on-error \
            https://astron.com/pub/file/file-5.48.tar.gz -o "$archive"
    fi
    echo "$digest  $archive" | sha256sum -c -
    bsdtar -xf "$archive" -C "$work" file-5.48/{src,magic,COPYING}

    # Follow the upstream cross-build rule for the compiled magic database.
    [[ $(/usr/bin/file --version | sed -n '1p') == file-5.48 ]] ||
        { echo 'Building libmagic requires MSYS file 5.48' >&2; return 1; }
    (
        cd "$dir/src"
        sed 's/X\.YY/548/g' magic.h.in > magic.h
        mkdir magic
        cp ../magic/{Header,Localstuff,Magdir/*} magic/
        /usr/bin/file -C -m magic
    )
    cp ports/upstream/file/resource.c "$dir/src/"
    local flags=("${compiler[0]}" -Iports/upstream/file -I"$dir/src" -DHAVE_CONFIG_H -include config.h "${compiler[@]:1}")
    local support=()
    for name in buffer magic apprentice softmagic ascmagic encoding compress is_csv is_json is_simh is_tar \
            readelf print fsmagic funcs apptype der cdf cdf_time readcdf swap pread strlcpy strlcat strcasestr fmtcheck resource; do
        "${flags[@]}" "$dir/src/$name.c" -o "$work/file-$name.obj"
        support+=("$work/file-$name.obj")
    done
    "${flags[@]}" -Dmagic_load=nx_magic_load "$dir/src/file.c" -o "$obj/file.o"
    "$tools/llvm-lib.exe" /out:"$obj/file.lib" "${support[@]}"
    cp "$dir/COPYING" "$native/COPYING.file"
}
