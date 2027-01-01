if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../../tools/quiet-build.sh" "$0" "$@"
fi
# Generate the same PE+ backend and target list as bfd/Makefile.am.
prepare_binutils()(
    local dir=$work/binutils-2.47 bfd=$work/binutils-2.47/bfd recipe=ports/upstream/binutils
    upstream_source binutils 2.47 ce42ea86f13688adadca942b375224775b98265c3a6f4a04b0ea898a06c65efb \
        binutils-2.47/{binutils,bfd,include,libiberty,zlib}
    # Expand the upstream templates in a separate build directory.
    local out=$work/bfd-build
    mkdir "$out"
    sed -e 's/@supports_plugins@/0/g;s/@wordsize@/64/g;s/@bfd_default_target_size@/64/g' \
        -e 's/@bfd_file_ptr@/int64_t/g;s/@bfd_ufile_ptr@/uint64_t/g' "$bfd/bfd-in2.h" > "$out/bfd.h"
    sed -e 's/@bfd_version@/247000000/g;s/@bfd_version_package@/""/g;s/@bfd_version_string@/"2.47"/g' \
        -e 's|@report_bugs_to@|"https://sourceware.org/bugzilla/"|g' "$bfd/version.h" > "$out/bfdver.h"
    sed 's/XX/pex64/g' "$bfd/peXXigen.c" > "$out/pex64igen.c"
    sed -f "$bfd/targmatch.sed" "$bfd/config.bfd" > "$out/targmatch.h"
    local sources=(binutils/{strings,bucomm,version,filemode}
        bfd/{archive,archive64,archures,bfd,bfdio,cache,coff-bfd,compress,corefile,format,hash,libbfd}
        bfd/{linker,merge,opncls,reloc,section,simple,stab-syms,stabs,syms,targets,binary,ihex,srec,tekhex,verilog}
        bfd/{pe-x86_64,pei-x86_64,pex64igen,cofflink,coffgen,cpu-i386,dwarf2}
        libiberty/{argv,xmalloc,xexit,xstrdup,safe-ctype,xmemdup,filename_cmp,lbasename,hex,objalloc,lrealpath}
        libiberty/{make-temp-file,mkstemps,unlink-if-ordinary,xstrerror,cplus-dem,cp-demangle,d-demangle,rust-demangle,hashtab,getpwd,splay-tree}
        zlib/{adler32,crc32,inflate,inftrees,inffast,zutil,compress,deflate,trees,uncompr})
    # Avoid name clashes between libiberty and gnulib in the Native archive.
    local flags=(-I"$recipe" -I"$out" -I"$dir/include" -I"$bfd" -I"$dir/zlib" "${compiler[@]:1}"
        -std=gnu17 -U_MSC_VER -DHAVE_CONFIG_H -Dprogram_name=bfd_program_name
        -Dxmalloc=iberty_xmalloc -Dxcalloc=iberty_xcalloc -Dxrealloc=iberty_xrealloc -Dxstrdup=iberty_xstrdup)
    local parts=() jobs=() pid item dest unit
    for item in "${sources[@]}"; do
        if [[ $item == binutils/strings ]]; then
            dest=$obj/strings.o
        else
            dest=$work/binutils-${item//\//-}.obj
            parts+=("$dest")
        fi
        unit=$dir/$item.c
        if [[ $item == bfd/pex64igen ]]; then unit=$out/pex64igen.c; fi
        "${compiler[0]}" "${flags[@]}" "$unit" -o "$dest" &
        jobs+=("$!")
        if (( ${#jobs[@]} >= ${NIXSPAN_JOBS:-6} )); then
            for pid in "${jobs[@]}"; do wait "$pid" || exit 1; done
            jobs=()
        fi
    done
    for pid in "${jobs[@]}"; do wait "$pid" || exit 1; done
    "$tools/llvm-lib.exe" /out:"$obj/binutils.lib" "${parts[@]}"
    cat "$bfd/COPYING" "$dir/libiberty/COPYING.LIB" "$dir/zlib/LICENSE" > "$native/COPYING.binutils"
)
