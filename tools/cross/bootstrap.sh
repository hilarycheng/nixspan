#!/usr/bin/env bash
# Run in the checkout on a Linux build host. Only use private SDK inputs.
set -euo pipefail
cd "$(dirname "$0")/../.."
lib=${NIXSPAN_LIBDIR:?Set NIXSPAN_LIBDIR to the private cross-sdk lib directory}
[[ $lib == /* && -d $lib && ! -L $lib ]]
(cd "$lib"; sha256sum -c cross.sha256)
work=$(mktemp -d "$lib/cross.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
cc=tools/cross/nixspan-cc
"${DLLTOOL:-llvm-dlltool}" -m i386:x86-64 -d tools/cross/jump.def -l "$work/jump.lib"
"${PYTHON:-python3}" tools/cross/unicode.py > "$work/unicode.inc"
objects=()
for src in tools/cross/*.c; do
    obj="$work/$(basename "$src" .c).o"
    "$cc" -I"$work" -Os -Wall -Wextra -Werror -c "$src" -o "$obj"
    objects+=("$obj")
done
"${AR:-llvm-ar}" rcs "$work/posix.lib" "${objects[@]}"
mv "$work/posix.lib" "$work/jump.lib" "$lib/"
"$cc" -Os -Wall -Werror tests/cross-sdk.c -o "$work/probe.exe"
"${READOBJ:-llvm-readobj}" --coff-imports --file-headers --coff-load-config "$work/probe.exe" |
    awk '$1 == "Subsystem:" && $2 == "IMAGE_SUBSYSTEM_NATIVE" { native=1 }
         $1 == "Name:" { count++; if(tolower($2) != "ntdll.dll") bad=1 }
         $1 == "GuardCFCheckDispatch:" && $2 ~ /^0x[1-9a-fA-F]/ { cfg=1 }
         $1 == "SecurityCookie:" && $2 ~ /^0x[1-9a-fA-F]/ { cookie=1 }
         END { exit !native || !cfg || !cookie || count!=1 || bad }'
mv "$work/probe.exe" "$lib/"
echo "Run $lib/probe.exe using the Windows Native launcher before configuring packages."
