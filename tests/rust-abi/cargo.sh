#!/usr/bin/env bash
if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../tools/quiet-build.sh" "$0" "$@"
fi
# Keep the installed toolchain pristine. Only the std probe needs the dispatch patch.
set -euo pipefail
cd "$(dirname "$0")/../.."
[[ $(rustc --version) == 'rustc 1.97.1 '* ]] || { echo 'Expected rustc 1.97.1' >&2; exit 1; }
dir=$PWD/tests/rust-abi
target=$dir/x86_64-unknown-nixspan.json
export RUSTC_BOOTSTRAP=1 RUSTC_WRAPPER=$dir/compiler.py
out=${NIXSPAN_ABI_OUT:-$PWD/build/rust-abi}
export CARGO_TARGET_DIR=$out/cargo
flags=(-Zjson-target-spec -Zbuild-std-features= --locked)
if [[ $# == 1 && $1 == std ]]; then
    export CARGO_TARGET_DIR=$out/std
    recipe=$dir/std
    cd "$recipe"
    echo '313bc8d44106b4f63dd29b034380732632e02abcdc4815ef24e134d9ac096257  rust-1.97.1.patch' | sha256sum -c -
    cd - >/dev/null
    host=$(rustc -vV | awk '/^host:/ {print $2}')
    original=$(rustc --print sysroot)
    mkdir -p "$CARGO_TARGET_DIR"
    lab=$(mktemp -d "$CARGO_TARGET_DIR/sysroot.XXXXXXXX")
    trap 'rm -rf -- "$lab"' EXIT
    lib=$lab/lib/rustlib/src/rust/library
    mkdir -p "$lab/bin" "$lib"
    cp "$original/bin/rustc" "$lab/bin/"
    ln -s "$original"/lib/libLLVM*.so* "$lab/lib/"
    cp --reflink=auto "$original"/lib/librustc_driver-*.so "$lab/lib/"
    ln -s "$original/lib/rustlib/$host" "$lab/lib/rustlib/"
    cp -R "$original/lib/rustlib/src/rust/library/." "$lib/"
    export RUSTC="$lab/bin/rustc"
    [[ $("$RUSTC" --print sysroot) == "$lab" ]]
    (cd "$lib"; patch -p1 --batch --forward --fuzz=0 < "$recipe/rust-1.97.1.patch")
    RUSTFLAGS="-Ccontrol-flow-guard=yes" cargo build "${flags[@]}" -Zbuild-std=std,panic_abort --target "$target" \
        --manifest-path "$dir/std/Cargo.toml" --config "patch.crates-io.libc.path=\"$dir/std/libc\"" -v
    root=$CARGO_TARGET_DIR/x86_64-unknown-nixspan/debug
    # Generate the normal Rust main entry and let the Native SDK link it.
    "$RUSTC" -Zunstable-options --target "$target" --edition=2024 --emit=obj \
        -Cpanic=abort -Ccontrol-flow-guard=yes -Copt-level=s -L "$root/deps" \
        --extern std="$(echo "$root"/deps/libstd-*.rlib)" \
        --extern nixspan_std_probe="$root/libnixspan_std_probe.rlib" \
        "$recipe/main.rs" -o "$CARGO_TARGET_DIR/main.obj"
    cp "$root/libnixspan_std_probe.a" "$CARGO_TARGET_DIR/stdprobe.lib"
    exit 0
fi
[[ $# == 0 ]] || { echo 'Usage: cargo.sh [std]' >&2; exit 2; }
for triple in "$target" x86_64-pc-windows-msvc; do
    name=${triple##*/}
    name=${name%.json}
    RUSTFLAGS='--cfg nixspan_native -Ccontrol-flow-guard=yes' cargo build "${flags[@]}" \
        -Zbuild-std=core,alloc --target "$triple" --manifest-path "$dir/Cargo.toml"
    root=$CARGO_TARGET_DIR/$name/debug
    mkdir -p "$out/$name"
    if [[ $name == x86_64-pc-windows-msvc ]]; then
        libraries=("$root"/deps/libcompiler_builtins-*.rlib)
        [[ ${#libraries[@]} == 1 ]] || { echo "Expected one MSVC builtins archive in $root/deps" >&2; exit 1; }
        cp "${libraries[0]}" "$out/$name/libcompiler_builtins.rlib"
        cp "$root/nixspan_abi.lib" "$out/$name/probe.lib"
    else
        cp "$root/libnixspan_abi.a" "$out/$name/probe.lib"
    fi
done
