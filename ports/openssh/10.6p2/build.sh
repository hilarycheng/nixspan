#!/usr/bin/env bash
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
port=$root/ports/openssh/10.6p2
export CPPFLAGS="-I$ssl/include -U_MSC_VER -fgnuc-version=4.2.1 -DHAVE_CLOCK_T"
export ac_cv_func_malloc_0_nonnull=yes ac_cv_func_realloc_0_nonnull=yes
export ac_cv_have_decl_readv=yes ac_cv_have_decl_writev=yes
ln -s "$ssl/libcrypto.a" crypto.lib
./configure --build=x86_64-linux-gnu --host=x86_64-unknown-none --prefix=/usr \
    --bindir=/bin --sysconfdir=/etc/ssh --with-ssl-dir="$ssl" --without-zlib \
    --without-pam --without-kerberos5 --without-libedit --disable-strip
ln -s libssh.a ssh.lib
ln -s openbsd-compat/libopenbsd-compat.a openbsd-compat.lib
flags="-O2 -I$port/include -include $port/config.h"
NIXSPAN_TOOL_MODULES=1 make -s -j4 CFLAGS="$flags" CFLAGS_NOPIE="$flags" \
    ssh.exe ssh-keygen.exe scp.exe sftp.exe ssh-agent.exe ssh-add.exe
for cmd in ssh ssh-keygen scp sftp ssh-agent ssh-add; do
    python3 -B "$root/tools/cross/pair.py" --verify "$cmd.exe" "$cmd.nx.dll"
    cp "$cmd.exe" "$cmd.nx.dll" "$out/"
done
cp LICENCE ssh_config "$out/"
