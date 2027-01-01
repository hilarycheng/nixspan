#!/usr/bin/env bash
if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../../tools/quiet-build.sh" "$0" "$@"
fi
set -euo pipefail
cd "$(dirname "$0")/../../.."
export root=$PWD port=$PWD/ports/python/3.14.11
export CC=$root/tools/cross/nixspan-cc
out=$root/build/python
[[ ! -L $out && ! -L $out/stage && -f $NIXSPAN_LIBDIR/probe.exe ]]
mkdir -p "$out"
work=$(mktemp -d "$out/work.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT

# Only the generators run under the host interpreter.
(
    cd build/win-tools-src
    sha256sum -c <<'EOF'
52b9775fe08eb7344068fb2ea161482cd78fdccbbe921603271cd60aaaec5964  python-3.14.11-embed-amd64.zip
700b6544c39dab58dcde2d9358e77a3408995aa1bf9fa6eb51105432fe4e6335  python3.14_3.14.11.orig.tar.xz
EOF
    mkdir "$work/host"
    bsdtar -xf python-3.14.11-embed-amd64.zip -C "$work/host"
    tar xf python3.14_3.14.11.orig.tar.xz -C "$work"
)
cd "$work/Python-3.14.11"
"$work/host/python.exe" -B "$port/prepare.py"
(cd Modules; sh makesetup -m - Setup.nixspan)
make -f "$port/Makefile" -j"${NIXSPAN_JOBS:-4}" python.exe
"$work/host/python.exe" -B "$port/stdlib.py" "$work/stage"
cp "$root/build/newt/snack.py" "$work/stage/lib/python3.14/"
"$work/host/python.exe" -B "$port/bytecode.py" "$work/stage"
cp Modules/expat/COPYING "$work/stage/expat-LICENSE"
cp python.exe python.nx.dll "$work/stage/"
rm -rf -- "$out/stage"
mv "$work/stage" "$out/stage"
