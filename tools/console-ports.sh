# Windows console ports for fixed /bin bindings.
mkdir -p "$out/ports"
python.exe -B tools/console-ports.py
MSYS2_ARG_CONV_EXCL="*" wsl.exe -e bash ports/downloads/build.sh
MSYS2_ARG_CONV_EXCL="*" wsl.exe -e bash ports/htop/3.5.3/build.sh
"${cc[@]}" /UNATIVE /Fo"$obj/nc.obj" src/core/nc.c
"$tools/lld-link.exe" /nologo /wx /incremental:no /dynamicbase /highentropyva /nxcompat \
    /guard:cf /cetcompat /subsystem:console /manifest:embed /manifestinput:tools/utf8.manifest \
    /out:"$out/ports/nc.exe" "$obj/nc.obj" ws2_32.lib kernel32.lib
source ports/info-zip/3.0/build.sh
source ports/less/668/build.sh
