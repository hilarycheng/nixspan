if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../../tools/quiet-build.sh" "$0" "$@"
fi
# Use the signal-based pager. Later util-linux releases require Linux signalfd.
prepare_more(){
    if declare -F sdk_component >/dev/null; then sdk_component more; fi
    local archive=build/upstream/util-linux-2.32.1.tar.xz dir=$work/util-linux-2.32.1
    local digest=86e6707a379c7ff5489c218cfaf1e3464b0b95acf7817db0bc5f179e356a67b2
    [[ ! -L $archive ]]
    if [[ ! -f $archive ]]; then
        curl -fsSL --proto '=https' --retry 2 --remove-on-error \
            https://www.kernel.org/pub/linux/utils/util-linux/v2.32/util-linux-2.32.1.tar.xz -o "$archive"
    fi
    echo "$digest  $archive" | sha256sum -c -
    bsdtar -xf "$archive" -C "$work" util-linux-2.32.1/{include,text-utils/more.c}
    local util_flags
    util_linux_flags more 2.32.1
    local flags=("${compiler[0]}" -Iports/upstream/more -I"$dir/include" -Iports/procps-ng/4.0.4/term \
        "${util_flags[@]}" -D_GNU_SOURCE -DHAVE_TERM_H -DHAVE_SYS_IOCTL_H "${compiler[@]:1}" )
    "${flags[@]}" "$dir/text-utils/more.c" -o "$obj/more.o"
    "${flags[@]}" ports/upstream/more/terminal.c -o "$obj/more-terminal.obj"
    sed -n '1,/\*\//p' "$dir/text-utils/more.c" > "$native/COPYING.more"
}
