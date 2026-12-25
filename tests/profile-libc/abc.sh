# No production targets or SDK archives are modified.
for tag in ${NX_ABC_TAGS:-A B C D D0 pA pB pC pD pD0}; do
    [[ $tag =~ ^(p?([ABCEFGHIJKLM]|D0?)|t[HIJKLM])$ ]]
    (
        export NX_TEST_VARIANT=$tag
        lab=build/abc-$tag
        [[ ! -L $lab ]]
        if [[ $tag == [pt]* ]]; then
            source tests/profile-libc/build.sh
            if [[ $tag == pE || $tag == [pt][FGHIJKLM] ]]; then cp build/abc-${tag#?}/bin/fish-pool.exe "$lab/bin/"; fi
        else
            python.exe -B tests/profile-libc/prepare.py
            out=$lab
            obj=$out/obj
            sys=$out/sysroot
            native=$out/bin
            sdk=(/I"$sys/include" /Itests)
            mkdir -p "$obj" "$sys"
            cp -r build/clang/sysroot/. "$sys/"
            runtime "$out/src"
            if [[ $tag == E || $tag == [FGHIJKLM] ]]; then
                "${cc[@]}" "${sdk[@]}" /DFLOW_$tag /Fo"$obj/ea-watch.obj" tests/profile-libc/ea-watch.c
                NIXSPAN_TOOL_MODULES=1 link_native ea-watch "$obj/ea-watch.obj" "$obj/metrics-nt.obj"
                sed "s@ src/@ $lab/src/@g" tools/utility-shells.sh > "$lab/shell.sh"
                if [[ $tag == [FGHIJKLM] ]]; then sed -i "s@build/fish/@build/fish/lazywork/@g" "$lab/shell.sh"; fi
                source "$lab/shell.sh"
                utility_shells
                cp "$out/utility-shells/fish-pool.exe" "$native/"
            fi
            if [[ $tag == D* || $tag == E || $tag == [FGHIJKLM] ]]; then
                "${cc[@]}" "${sdk[@]}" /Fo"$obj/ea-check.obj" tests/profile-libc/ea-check.c
                NIXSPAN_TOOL_MODULES=1 link_native ea-check "$obj/ea-check.obj" "$obj/metrics-nt.obj"
                if [[ $tag == [HIJKLM] ]]; then
                    "${cc[@]}" "${sdk[@]}" /Fo"$obj/path-check.obj" tests/profile-libc/path-check.c
                    NIXSPAN_TOOL_MODULES=1 link_native path-check "$obj/path-check.obj" "$obj/metrics-nt.obj"
                fi
                if [[ $tag == [JKLM] ]]; then
                    "${cc[@]}" "${sdk[@]}" /Fo"$obj/access-check.obj" tests/profile-libc/access-check.c
                    NIXSPAN_TOOL_MODULES=1 link_native access-check "$obj/access-check.obj" "$obj/metrics-nt.obj"
                fi
                for name in chmod ls; do
                    NIXSPAN_TOOL_MODULES=1 link_native "$name" "build/clang/obj/utils/$name.o" build/clang/obj/utils/gnu.lib
                done
            fi
            export NIXSPAN_LIBDIR="$PWD/$sys/lib" NIXSPAN_CLANG=clang
            export PATH="$PWD/build/private/usr/bin:$PWD/$tools:$PATH"
            export NIXSPAN_RESOURCE_DIR=$(clang -print-resource-dir)
            compiler=$PWD/tools/cross/nixspan-cc
            export MSYS2_ARG_CONV_EXCL='-Wl,;/subsystem:;/nologo;/dll;/noentry;/nodefaultlib;/guard:;/entry:;/out:;-D'
            dest="$PWD/$native"
            cd build/git/git-2.56.1
            NIXSPAN_TOOL_MODULES=1 "$compiler" -o "$dest/git.exe" git.o builtin/*.o common-main.o libgit.a ../zlib.lib ../local.obj
        fi
    )
    echo "$tag ready"
done
