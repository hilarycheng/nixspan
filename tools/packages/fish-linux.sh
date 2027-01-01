#!/usr/bin/env bash
if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../quiet-build.sh" "$0" "$@"
fi
# The release controller supplies the same source archive to both sides of MINI.
set -euo pipefail
cd "$(dirname "$0")/../.."
python3 -B tools/packages/rules.py verify-source "${1:?Missing Git archive digest}"
cache="$HOME/.cache/nixspan/fish-4.9.3-rust-1.97.1"
(
    cd "$cache"
    echo "07fd2fdccf11be91f9b47df76cea7365f9d75a8e4d43332b1e6580ceafbd9fac  inputs.sha256" | sha256sum -c -
    sha256sum --quiet -c inputs.sha256
)
export PATH="$cache/rust/bin:$cache/llvm/bin:$PATH"
export CARGO_NET_OFFLINE=true CARGO_HOME="$PWD/build/cargo"
export NIXSPAN_LLVM_LIB="$cache/llvm:$cache/rust/lib"
export NIXSPAN_FISH_VENDOR_CONFIG="$cache/config/cargo/config.toml"
mkdir -p build/fish "$CARGO_HOME"
cp -R "$cache/registry" "$CARGO_HOME/"
cp "$cache/fish-4.9.3.tar.xz" build/fish/
python3 -B ports/fish/4.9.3/build.py --mini
python3 -B tools/packages/rules.py fish-inputs
python3 -B tools/packages/rules.py verify-source "$1"
