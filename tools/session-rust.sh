export TMP=$(cygpath -aw "$lab/tmp")
export TEMP=$TMP TMPDIR=$TMP
export CARGO_HOME=$(cygpath -aw "$lab/cargo")
export CARGO_TARGET_DIR=$(cygpath -aw "$lab/target")
export CARGO_TARGET_X86_64_PC_WINDOWS_MSVC_LINKER=$(cygpath -aw "$tools/lld-link.exe")
export CARGO_INCREMENTAL=0 CARGO_BUILD_JOBS=1 CARGO_NET_OFFLINE=true RUSTUP_NO_UPDATE_CHECK=1
unset RUSTC RUSTC_WRAPPER RUSTC_WORKSPACE_WRAPPER CARGO_ENCODED_RUSTFLAGS
export RUSTFLAGS='-Ccontrol-flow-guard=yes -Clink-arg=/CETCOMPAT -Clink-arg=/DYNAMICBASE -Clink-arg=/NXCOMPAT -Clink-arg=/HIGHENTROPYVA'
rustc=$(rustup.exe which rustc)
rustbin=$(dirname "$(cygpath -u "$rustc")")
export PATH="$rustbin:$PATH"
args=(--manifest-path src/daemon/Cargo.toml --offline --locked)
cargo.exe test "${args[@]}" -- --test-threads=1
cargo.exe build "${args[@]}" --release
