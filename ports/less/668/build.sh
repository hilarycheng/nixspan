if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../../tools/quiet-build.sh" "$0" "$@"
fi
# Upstream Windows sources and object list from Makefile.wnm.
build_less()(
    local archive=build/upstream/less_668.orig.tar.gz
    local digest=2819f55564d86d542abbecafd82ff61e819a3eec967faa36cd3e68f1596a44b8
    local work src
    [[ ! -L build/upstream && ! -L $archive && ! -L $out/ports ]]
    mkdir -p build/upstream "$out/ports"
    if [[ ! -f $archive ]]; then
        curl -fsSL --proto '=https' --retry 2 --remove-on-error \
            https://deb.debian.org/debian/pool/main/l/less/less_668.orig.tar.gz -o "$archive"
    fi
    echo "$digest  $archive" | sha256sum -c -
    work=$(mktemp -d "$obj/less.XXXXXXXX")
    trap 'rm -rf -- "$work"' EXIT
    bsdtar -xf "$archive" -C "$work" less-668
    src=$work/less-668
    [[ ! -e $src/defines.h ]]
    grep -Eq '^#define[[:space:]]+SECURE[[:space:]]+1' ports/less/668/defines.h
    "$tools/clang.exe" --driver-mode=cl --target=x86_64-pc-windows-msvc /nologo /TC /O2 /MT /GS /guard:cf \
        /DWIN32 /DNDEBUG /D_CONSOLE /D_CRT_SECURE_NO_WARNINGS /Iports/less/668 /I"$src" /Fo"$work/" /c \
        "$src"/{main,screen,brac,ch,charset,cmdbuf,command,cvt,decode,edit,evar,filename,forwback}.c \
        "$src"/{help,ifile,input,jump,line,linenum,lsystem,mark,optfunc,option,opttbl,os}.c \
        "$src"/{output,pattern,position,prompt,search,signal,tags,ttyin,version,xbuf,regexp}.c
    "$tools/lld-link.exe" /nologo /incremental:no /dynamicbase /highentropyva /nxcompat \
        /guard:cf /cetcompat /subsystem:console /manifest:embed /manifestinput:tools/utf8.manifest \
        /out:"$work/less.exe" "$work"/*.obj user32.lib shell32.lib kernel32.lib
    cp --remove-destination "$src/LICENSE" "$out/ports/less-LICENSE"
    cp --remove-destination "$work/less.exe" "$out/ports/less.exe"
)
build_less
