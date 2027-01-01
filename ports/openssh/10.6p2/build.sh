#!/usr/bin/env bash
if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../../tools/quiet-build.sh" "$0" "$@"
fi
# Only build the six OpenSSH client programs.
set -euo pipefail
cd "$(dirname "$0")/../../.."
root=$PWD
test -n "$NIXSPAN_LIBDIR"
out=$root/build/openssh
mkdir -p "$out"
cd "$out"
export CC="$root/tools/cross/nixspan-cc" AR=llvm-ar RANLIB=llvm-ranlib
pkg=openssh-10.6p2
if [ ! -f "$pkg.tar.gz" ]; then curl -fLsS --retry 2 --max-time 45 "https://cdn.openbsd.org/pub/OpenBSD/OpenSSH/portable/$pkg.tar.gz" -o "$pkg.tar.gz.part"; mv "$pkg.tar.gz.part" "$pkg.tar.gz"; fi
test "$(openssl dgst -sha256 -binary "$pkg.tar.gz" | base64)" = 'muRIcgkM8vBrPPn/FH5/FvMJZxNAdj7S+ZJIOYrinVs='
work=$(mktemp -d "$out/work.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
tar xf "$pkg.tar.gz" -C "$work"
cd "$work/$pkg"
ssl=$root/build/openssl
zlib=$root/build/libarchive
port=$root/ports/openssh/10.6p2
export CPPFLAGS="-I$ssl/include -U_MSC_VER -fgnuc-version=4.2.1 -DHAVE_CLOCK_T"
export ac_cv_func_malloc_0_nonnull=yes ac_cv_func_realloc_0_nonnull=yes
export ac_cv_have_decl_readv=yes ac_cv_have_decl_writev=yes
# The SDK maps setlinebuf to its own symbol. The TCP bridge lacks IP_TOS.
export ac_cv_func_setlinebuf=yes
cp "$ssl/libcrypto.a" crypto.lib
# Reuse the SDK zlib that libarchive builds. The Windows linker resolves
# -lz as z.lib in the current build directory.
cp "$zlib/zlib.lib" z.lib
build=x86_64-linux-gnu
if [[ $(uname -s) == MSYS_NT* ]]; then build=x86_64-pc-msys; fi
./configure --build="$build" --host=x86_64-unknown-none --prefix=/usr \
    --bindir=/bin --sysconfdir=/etc/ssh --with-ssl-dir="$ssl" --with-zlib="$zlib" \
    --without-pam --without-kerberos5 --without-libedit --disable-strip
grep -qx '#define WITH_ZLIB 1' config.h
flags="-O2 -I$port/include -DIP_TOS_IS_BROKEN=1"
make -s -j"${NUMBER_OF_PROCESSORS:-1}" CFLAGS="$flags" CFLAGS_NOPIE="$flags" libssh.a openbsd-compat/libopenbsd-compat.a
cp libssh.a ssh.lib
cp openbsd-compat/libopenbsd-compat.a openbsd-compat.lib
NIXSPAN_TOOL_MODULES=1 make -s -j"${NUMBER_OF_PROCESSORS:-1}" CFLAGS="$flags" CFLAGS_NOPIE="$flags" \
    ssh.exe ssh-keygen.exe scp.exe sftp.exe ssh-agent.exe ssh-add.exe
for cmd in ssh ssh-keygen scp sftp ssh-agent ssh-add; do
    python3 -B "$root/tools/cross/pair.py" --verify "$cmd.exe" "$cmd.nx.dll"
    cp "$cmd.exe" "$cmd.nx.dll" "$out/"
done
cp LICENCE ssh_config "$zlib/zlib-README" "$out/"
