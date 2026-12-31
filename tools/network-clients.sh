# Build Nixspan's own client-only Windows console programs.
network_clients()(
    local dest=$1 name flag
    export MSYS2_ARG_CONV_EXCL='*'
    mkdir -p "$dest"
    for name in nc telnet; do
        "${cc[@]}" /UNATIVE /Fo"$obj/$name-client.obj" "src/core/$name.c"
        "$tools/lld-link.exe" /nologo /wx /incremental:no /dynamicbase /highentropyva /nxcompat \
            /guard:cf /cetcompat /subsystem:console /manifest:embed /manifestinput:tools/utf8.manifest \
            /out:"$dest/$name.exe" "$obj/$name-client.obj" ws2_32.lib kernel32.lib
        "$tools/llvm-readobj.exe" --coff-imports --file-headers --coff-load-config "$dest/$name.exe" > "$obj/$name.pe"
        for flag in IMAGE_FILE_MACHINE_AMD64 IMAGE_SUBSYSTEM_WINDOWS_CUI GUARD_CF DYNAMIC_BASE HIGH_ENTROPY_VA NX_COMPAT; do
            grep -q "$flag" "$obj/$name.pe"
        done
        grep -Eq 'GuardCFCheckDispatch: 0x[1-9a-fA-F]' "$obj/$name.pe"
        # MSVC imports Winsock connect by ordinal 4. Reject accept, bind and listen by ordinal too.
        grep -Eq 'Symbol: (connect | [(]4[)])' "$obj/$name.pe"
        if grep -Ei 'Name: (msys-2\.0|cygwin1)\.dll|Symbol:  [(](1|2|13)[)]|Symbol: (bind|listen|accept|system|_popen|CreateProcess[AW]) ' "$obj/$name.pe"; then
            exit 1
        fi
    done
    cp LICENSE "$dest/clients-LICENSE"
)
