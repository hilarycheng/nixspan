if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../../tools/quiet-build.sh" "$0" "$@"
fi
prepare_file(){
    if declare -F sdk_component >/dev/null; then sdk_component file; fi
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
    local out=$work/libmagic-build
    mkdir "$out"
    sed 's/X\.YY/548/g' "$dir/src/magic.h.in" > "$out/magic.h"
    mkdir "$out/magic"
    cp "$dir"/magic/{Header,Localstuff,Magdir/*} "$out/magic/"
    (cd "$out" && /usr/bin/file -C -m magic)
    local flags=("${compiler[0]}" -Iports/upstream/file -I"$out" -I"$dir/src" -DHAVE_CONFIG_H "${compiler[@]:1}")
    local support=()
    for name in buffer magic apprentice softmagic ascmagic encoding compress is_csv is_json is_simh is_tar \
            readelf print fsmagic funcs apptype der cdf cdf_time readcdf swap pread strlcpy strlcat strcasestr fmtcheck; do
        "${flags[@]}" "$dir/src/$name.c" -o "$work/file-$name.obj"
        support+=("$work/file-$name.obj")
    done
    "${flags[@]}" --embed-dir="$out" ports/upstream/file/resource.c -o "$work/file-resource.obj"
    support+=("$work/file-resource.obj")
    "${flags[@]}" -Dmagic_load=nx_magic_load "$dir/src/file.c" -o "$obj/file.o"
    "$tools/llvm-lib.exe" /out:"$obj/file.lib" "${support[@]}"
    cp "$dir/COPYING" "$native/COPYING.file"
}
