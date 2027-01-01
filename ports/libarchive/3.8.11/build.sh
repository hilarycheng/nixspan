#!/usr/bin/env bash
if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../../tools/quiet-build.sh" "$0" "$@"
fi
set -euo pipefail
cd "$(dirname "$0")/../../.."
root=$PWD
port=$root/ports/libarchive/3.8.11
out=$root/build/libarchive
[[ ! -L $out && -f $NIXSPAN_LIBDIR/probe.exe ]]
mkdir -p "$out/include"
work=$(mktemp -d "$out/work.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
archive=$root/build/upstream/libarchive_3.8.11.orig.tar.xz
zlib=$root/build/git/zlib-1.3.1.tar.gz
echo "a3dc0872b1b39da34dc18ef1b944f0f11ffd37425d70ae04be679279f1cf43d2  $archive" | sha256sum -c -
echo "9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23  $zlib" | sha256sum -c -
cd "$work"
tar -xf "$archive" libarchive-3.8.11/{libarchive,COPYING}
tar -xf "$zlib"
cc=$root/tools/cross/nixspan-cc
src=$work/libarchive-3.8.11/libarchive
(
    cd zlib-1.3.1
    "$cc" -std=c17 -U_MSC_VER -O2 -I. -c {adler32,crc32,deflate,inflate,infback,inffast,inftrees,trees,zutil,compress,uncompr}.c
    llvm-ar rcs ../zlib.lib ./*.o
)
units=(acl check_magic crc32 digest entry entry_link_resolver entry_copy_stat entry_sparse entry_stat entry_strmode
    entry_xattr options pack_dev random rb read read_add_passphrase read_extract read_extract2
    read_open_fd read_open_file read_open_filename read_open_memory read_set_options
    read_support_filter_none read_support_filter_gzip read_support_format_tar read_support_format_mtree
    string string_sprintf time umask util virtual write write_disk_posix write_disk_set_standard_lookup)
files=("$port/formats.c")
for u in "${units[@]}"; do files+=("$src/archive_$u.c"); done
"$cc" -O2 -U_MSC_VER -fgnuc-version=4.2.1 -DHAVE_CONFIG_H -DLIBARCHIVE_STATIC \
    -I"$port" -I"$src" -Izlib-1.3.1 -c "${files[@]}"
llvm-ar rcs archive.lib ./*.o
cp "$src"/{archive.h,archive_entry.h} zlib-1.3.1/{zconf,zlib}.h "$out/include/"
cp archive.lib zlib.lib libarchive-3.8.11/COPYING "$out/"
cp zlib-1.3.1/README "$out/zlib-README"
