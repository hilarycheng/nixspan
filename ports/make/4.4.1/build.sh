#!/usr/bin/env bash
if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../../tools/quiet-build.sh" "$0" "$@"
fi
# GNU Make with its POSIX job launcher and archive support.
set -euo pipefail
cd "$(dirname "$0")/../../.."
root=$PWD
port=$root/ports/make/4.4.1
out=$root/build/make
[[ ! -L $out && -f $NIXSPAN_LIBDIR/probe.exe ]]
mkdir -p "$out"
work=$(mktemp -d "$out/work.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
archive=$root/build/win-tools-src/make-dfsg_4.4.1.orig.tar.xz
echo "3b16b00ea1079af9f8096bbc71ff7cc00c249fc6a862003da3c42308a0adb0fe  $archive" | sha256sum -c -
tar -xf "$archive" -C "$work" make-4.4.1/{COPYING,src,lib}
cd "$work/make-4.4.1"
# GNU glob allocates short dirents with d_name at the end. Our ABI keeps
# d_type after d_name. Use glob's stat fallback. Use bounded parallel slots
# without the pipe jobserver, which requires asynchronous SIGCHLD.
cc=$root/tools/cross/nixspan-cc
flags=(-O2 -std=c17 -U_MSC_VER -fgnuc-version=4.2.1 -D_GNU_SOURCE -DHAVE_CONFIG_H -I. -Isrc -Ilib -I"$port")
"$cc" "${flags[@]}" -c lib/glob.c lib/getloadavg.c src/{ar,arscan,commands,default,dir,expand,file,function,getopt,getopt1,guile,hash,implicit,job,load,loadapi,misc,output,posixos,read,remake,remote-stub,rule,shuffle,signame,strcache,variable,version,vpath}.c
"$cc" "${flags[@]}" -Dmain=nx_main_envp -c src/main.c -o main.o
"$cc" "${flags[@]}" -c "$root/tools/cross/main-envp.c" -o envp.o
NIXSPAN_TOOL_MODULES=1 "$cc" ./*.o -o make.exe
python3 -B "$root/tools/cross/pair.py" --verify make.exe make.nx.dll
cp make.exe make.nx.dll COPYING "$out/"
