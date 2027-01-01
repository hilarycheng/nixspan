if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../../tools/quiet-build.sh" "$0" "$@"
fi
# Build the upstream Windows console client using the C fallback in makefile.a64.
build_zip()(
    local archive=build/upstream/zip_3.0.orig.tar.gz
    local digest=f0e8bb1f9b7eb0b01285495a2699df3a4b766784c1765a8f1aeedf63c0806369
    local work src
    [[ ! -L build/upstream && ! -L $archive && ! -L $out/ports ]]
    mkdir -p build/upstream "$out/ports"
    if [[ ! -f $archive ]]; then
        curl -fsSL --proto '=https' --retry 2 --remove-on-error \
            https://deb.debian.org/debian/pool/main/z/zip/zip_3.0.orig.tar.gz -o "$archive"
    fi
    echo "$digest  $archive" | sha256sum -c -
    work=$(mktemp -d "$obj/zip.XXXXXXXX")
    trap 'rm -rf -- "$work"' EXIT
    bsdtar -xf "$archive" -C "$work" zip30
    src=$work/zip30
    "$tools/clang.exe" --driver-mode=cl --target=x86_64-pc-windows-msvc /nologo /TC /O2 /MT /GS /guard:cf \
        /clang:-Wno-deprecated-non-prototype /DWIN32 /DNO_ASM /DNO_ASM_CRC /Dzftello=_ftelli64 /Dzfseeko=_fseeki64 /DNO_WIN32_OEM /D_CRT_SECURE_NO_WARNINGS \
        /Iports/info-zip/3.0/include /I"$src" /Fo"$work/" /c \
        "$src"/{zip,crypt,ttyio,zipfile,zipup,fileio,util,crc32,globals,deflate,trees}.c \
        "$src"/win32/{win32,win32zip,nt}.c
    "$tools/lld-link.exe" /nologo /incremental:no /dynamicbase /highentropyva /nxcompat \
        /guard:cf /cetcompat /subsystem:console /manifest:embed /manifestinput:tools/utf8.manifest \
        /out:"$work/zip.exe" "$work"/*.obj advapi32.lib kernel32.lib user32.lib
    cp --remove-destination "$src/LICENSE" "$out/ports/zip-LICENSE"
    cp --remove-destination "$work/zip.exe" "$out/ports/zip.exe"
)
build_zip
