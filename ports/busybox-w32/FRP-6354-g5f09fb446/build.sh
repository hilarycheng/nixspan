#!/usr/bin/env bash
# Build small audited applet groups using Windows Clang64 or LLVM-MinGW on Linux.
set -euo pipefail
export LC_ALL=C TZ=UTC
group=${1:-clients}
case $group in
    clients) applets=(nc telnet) ;;
    utilities) applets=(diff patch gzip gunzip unzip ttysize) ;;
    *) exit 2 ;;
esac
recipe=$(cd "$(dirname "$0")" && pwd -P)
cd "$recipe/../../.."
version=FRP-6354-g5f09fb446
digest=950d2c73e979e54c65c7723668406d1d6e740fc474f41516a82ddae805fbf24b
out=$PWD/build/clients
archive=$out/busybox-w32-$version.tgz
[[ ! -L build && ! -L $out && ! -L $archive ]]
mkdir -p "$out"
work=$(mktemp -d "$out/work.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
if [[ ! -f $archive ]]; then
    curl -q --proto '=https' --proto-redir '=https' -fsSL --remove-on-error \
        "https://frippery.org/files/busybox/${archive##*/}" -o "$work/source.tgz"
    echo "$digest  $work/source.tgz" | sha256sum -c -
    mv -T "$work/source.tgz" "$archive"
fi
echo "$digest  $archive" | sha256sum -c -
tar -xzf "$archive" --no-same-owner -C "$work"
install -Dm644 include/posix/arpa/telnet.h "$work/sdk/arpa/telnet.h"
cd "$work/busybox-w32"
[[ $(<.frp_describe) == "$version" ]]
if [[ $group == clients ]]; then
    for change in nc-input telnet-console telnet-pipe console-size; do
        patch -p1 --batch --forward --fuzz=0 < "$recipe/$change.patch"
    done
fi
# allnoconfig selects the Windows platform but resets even requested booleans.
# Overlay only the explicit recipe options on its generated configuration.
export C_INCLUDE_PATH=$work/sdk
if [[ $(uname -s) == MSYS_NT* ]]; then
    export C_INCLUDE_PATH=$(cygpath -am "$work/sdk")
    export MAKEFLAGS="CROSS_COMPILE= CROSS_COMPILER=clang HOSTCC=/usr/bin/gcc AR=llvm-ar NM=llvm-nm STRIP=llvm-strip OBJCOPY=llvm-objcopy OBJDUMP=llvm-objdump WINDRES=llvm-windres"
fi
SOURCE_DATE_EPOCH=$(stat -c %Y .frp_describe)
export SOURCE_DATE_EPOCH
KCONFIG_ALLCONFIG="$recipe/$group.config" make -s -j1 allnoconfig > "$work/config.log"
awk 'NR == FNR {split($0, p, "="); keys[p[1]]; next}
     {key=$0; sub(/^# /,"",key); sub(/[ =].*/,"",key); if (!(key in keys)) print}' \
    "$recipe/$group.config" .config > "$work/base.config"
cat "$work/base.config" "$recipe/$group.config" > .config
make -s -j1 oldconfig </dev/null >> "$work/config.log"
for option in "${applets[@]}" PLATFORM_MINGW32; do grep -Fxq "CONFIG_${option^^}=y" .config; done
if grep -E '^CONFIG_(NC_SERVER|NC_EXTRA|NC_110_COMPAT|NETCAT|TELNETD|FEATURE_TELNET_AUTOLOGIN|BUSYBOX|ASH|HUSH)=y' .config; then
    echo 'Unexpected applet or server option' >&2
    exit 1
fi
bindings=()
if [[ $group == clients ]]; then
    install -m644 "$recipe/telnet-menu.h" "$work/sdk/nx-telnet-menu.h"
    bindings+=('CFLAGS_telnet.o=-include nx-telnet-menu.h')
fi
make -s -j2 "${bindings[@]}"
grep -Fxq "#define NUM_APPLETS ${#applets[@]}" include/applet_tables.h
for name in "${applets[@]}"; do grep -Fxq "${name}_main," include/applet_tables.h; done
llvm-nm busybox_unstripped.exe > "$work/symbols"
grep -Eq ' T __stack_chk_fail$' "$work/symbols"
grep -Eq ' D __stack_chk_guard$' "$work/symbols"
llvm-readobj --coff-imports --file-headers --coff-load-config busybox.exe > "$work/pe"
for flag in IMAGE_FILE_MACHINE_AMD64 IMAGE_SUBSYSTEM_WINDOWS_CUI GUARD_CF DYNAMIC_BASE HIGH_ENTROPY_VA NX_COMPAT; do
    grep -q "$flag" "$work/pe"
done
grep -Eq 'GuardCFCheckDispatch: 0x[1-9a-fA-F]' "$work/pe"
[[ $group != clients ]] || grep -q 'Symbol: connect ' "$work/pe"
if grep -Ei 'Name: (msys-2\.0|cygwin1)\.dll|Symbol: (bind|listen|accept|system|_popen|CreateProcess[AW]) ' "$work/pe"; then
    echo 'Unexpected client dependency' >&2
    exit 1
fi
# Keep both files single-linked. The Windows launcher verifies this at open time.
dest=$out/stage
[[ ! -L $dest ]]
mkdir -p "$dest"
images=("${applets[@]/%/.exe}" "busybox-$group-LICENSE")
if [[ $group == clients ]]; then images[2]=busybox-LICENSE; fi
for name in "${images[@]}"; do
    [[ ! -L $dest/$name && ! -d $dest/$name ]]
done
for name in "${applets[@]}"; do cp busybox.exe "$work/$name.exe"; done
cp LICENSE "$work/${images[-1]}"
for name in "${images[@]}"; do mv -T "$work/$name" "$dest/$name"; done
(cd "$dest"; sha256sum "${images[@]}")
