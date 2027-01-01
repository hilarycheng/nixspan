#!/usr/bin/env bash
if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../tools/quiet-build.sh" "$0" "$@"
fi
# On MINI Linux, use Rust 1.97.1 with the matching rust-src component.
# Produce static libraries only. llvm.cmd rust-abi links them on Windows.
set -euo pipefail
cd "$(dirname "$0")/../.."
[[ $(rustc --version) == 'rustc 1.97.1 '* ]] || { echo 'Expected rustc 1.97.1' >&2; exit 1; }
lib=$(rustc --print sysroot)/lib/rustlib/src/rust/library
for target in tests/rust-abi/x86_64-unknown-nixspan.json x86_64-pc-windows-msvc; do
    name=${target##*/}
    out=build/rust-abi/${name%.json}
    mkdir -p "$out"
    flags=(-Zunstable-options --target "$target" --sysroot "$out" --edition=2024 -Cembed-bitcode=no
           -Cpanic=abort -Copt-level=s -Ccontrol-flow-guard=yes -L "dependency=$out")
    rlib(){
        local crate=$1
        shift
        RUSTC_BOOTSTRAP=1 rustc "${flags[@]}" --crate-name "$crate" --crate-type rlib --out-dir "$out" "$@"
        flags+=(--extern "$crate=$out/lib$crate.rlib")
    }
    rlib core "$lib/core/src/lib.rs"
    # Use the Windows target for exported compiler intrinsics. Both
    # targets use the MSVC machine ABI. The Unix stack probe is not COFF.
    exports=()
    if [[ $target == x86_64-pc-windows-msvc ]]; then
        exports=(--cfg f16_enabled --cfg 'feature="unmangled-names"')
    fi
    rlib compiler_builtins -Cmetadata="$name" "${exports[@]}" --cfg 'feature="compiler-builtins"' --cfg 'feature="arch"' \
        "$lib/compiler-builtins/compiler-builtins/src/lib.rs"
    rlib alloc "$lib/alloc/src/lib.rs"
    rlib nixspan_native_libc src/rust/native-libc/lib.rs
    RUSTC_BOOTSTRAP=1 rustc "${flags[@]}" --cfg nixspan_native --crate-type staticlib \
        tests/rust-abi/probe.rs -o "$out/probe.lib"
done
