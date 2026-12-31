#!/usr/bin/env bash
# Build from the installed, unmodified Rust sources on MINI Linux.
set -euo pipefail
cd "$(dirname "$0")/../.."
[[ $(rustc --version) == 'rustc 1.97.1 '* ]] || { echo 'Expected rustc 1.97.1' >&2; exit 1; }
dir=$PWD/tests/rust-abi
target=$dir/x86_64-unknown-nixspan.json
export RUSTC_BOOTSTRAP=1 RUSTC_WRAPPER=$dir/compiler.py
export CARGO_TARGET_DIR=$PWD/build/rust-abi/cargo
flags=(-Zjson-target-spec -Zbuild-std-features= --locked)
if [[ $# == 1 && $1 == std ]]; then
    exec cargo build "${flags[@]}" -Zbuild-std=std,panic_abort --target "$target" \
        --manifest-path "$dir/std/Cargo.toml" --config "patch.crates-io.libc.path=\"$dir/std/libc\"" -v
fi
[[ $# == 0 ]] || { echo 'Usage: cargo.sh [std]' >&2; exit 2; }
out=$PWD/build/rust-abi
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
