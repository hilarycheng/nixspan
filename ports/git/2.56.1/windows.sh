#!/usr/bin/env bash
# Windows Clang build of the pinned Native Git and its HTTPS transport.
set -euo pipefail
cd "$(dirname "$0")/../../.."
root=$PWD
out=$root/build/git
port=$root/ports/git/2.56.1
curl=$root/build/libcurl
ssl=$root/build/openssl
cc=$root/tools/cross/nixspan-cc
[[ ! -L $out && -f $NIXSPAN_LIBDIR/probe.exe ]]
work=$(mktemp -d "$out/git.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
echo "f0b0bf89264b9bd2e1c640363e7529643989da76281600473c50745cd34a607f  $out/git-2.56.1.tar.xz" | sha256sum -c -
echo "9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23  $out/zlib-1.3.1.tar.gz" | sha256sum -c -
mkdir "$work/home"
export LC_ALL=C HOME="$work/home" GIT_CONFIG_NOSYSTEM=1 GIT_CONFIG_GLOBAL=/dev/null GIT_CEILING_DIRECTORIES="$work"
cd "$work"
tar -xf "$out/git-2.56.1.tar.xz"
tar -xf "$out/zlib-1.3.1.tar.gz"
(
    cd zlib-1.3.1
    "$cc" -std=c17 -U_MSC_VER -O2 -I. -c {adler32,crc32,deflate,inflate,infback,inffast,inftrees,trees,zutil,compress,uncompr}.c
    llvm-ar rcs ../zlib.lib ./*.o
)
cd git-2.56.1
"$cc" -O2 -std=c17 -U_MSC_VER -include "$port/local.h" -c "$port/local.c" -o ../local.obj
flags="-O1 -std=gnu17 -U_MSC_VER -fgnuc-version=4.2.1 -Wno-error=incompatible-function-pointer-types"
flags+=" -DNO_STRUCT_ITIMERVAL -DHAVE_STRCHRNUL -I../zlib-1.3.1 -include $port/local.h"
NIXSPAN_TOOL_MODULES=1 make -s -j"${NUMBER_OF_PROCESSORS:-3}" git.exe git-remote-http.exe X=.exe \
    CURL_CFLAGS="-DCURL_STATICLIB -I$curl/include" \
    CURL_LDFLAGS="$curl/libcurl.a $ssl/libssl.a $ssl/libcrypto.a" \
    CC="$cc" AR=llvm-ar RANLIB=llvm-ranlib uname_S=Nixspan uname_M=x86_64 \
    SHELL_PATH=/bin/bash prefix=/usr bindir=/bin gitexecdir=/bin sysconfdir=/etc \
    template_dir=/usr/share/git-core/templates DEFAULT_PAGER=cat \
    EXTLIBS="../zlib.lib ../local.obj" CFLAGS="$flags" \
    NO_{OPENSSL,GETTEXT,PTHREADS,UNIX_SOCKETS,ICONV,MMAP,PREAD,GETPAGESIZE,STRLCPY,STRCASESTR,MEMMEM,STRTOUMAX}=1 \
    NO_{MKDTEMP,SETITIMER,SYS_SELECT_H,WRITEV,RUST,TCLTK,EXPAT,PERL,PYTHON,POSIX_GOODIES,REGEX,FNMATCH_CASEFOLD,NSEC}=1 \
    HAVE_STRINGS_H=1 HAVE_GETRANDOM=1
make -C templates SHELL_PATH=/bin/bash
mkdir -p "$out/templates"
cp -r templates/blt/. "$out/templates/"
for name in git git-remote-http; do
    python3 -B "$root/tools/cross/pair.py" --verify "$name.exe" "$name.nx.dll"
    cp "$name.exe" "$name.nx.dll" "$out/"
done
for ext in exe nx.dll; do
    cp "git-remote-http.$ext" "$out/git-remote-https.$ext"
    for alias in upload-pack receive-pack upload-archive; do cp "git.$ext" "$out/git-$alias.$ext"; done
done
cp COPYING "$out/"
