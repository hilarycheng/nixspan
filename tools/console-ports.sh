# Windows console ports for fixed /bin bindings.
mkdir -p "$out/ports"
python.exe -B tools/console-ports.py
"${cc[@]}" /UNATIVE /Fo"$obj/nc.obj" src/core/nc.c
"$tools/lld-link.exe" /nologo /wx /incremental:no /dynamicbase /highentropyva /nxcompat \
    /guard:cf /cetcompat /subsystem:console /manifest:embed /manifestinput:tools/utf8.manifest \
    /out:"$out/ports/nc.exe" "$obj/nc.obj" ws2_32.lib kernel32.lib
csc="$(cygpath -au "${SYSTEMROOT:-${SystemRoot:-C:/Windows}}")/Microsoft.NET/Framework64/v4.0.30319/csc.exe"
"$csc" /nologo /target:exe /platform:x64 /optimize+ /warnaserror+ /reference:System.IO.Compression.dll \
    /out:"$(cygpath -aw "$out/ports/zip.exe")" "$(cygpath -aw src/core/zip.cs)"
