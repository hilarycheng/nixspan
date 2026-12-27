# Build a reusable host, worker and shell launchers without installing anything.
[[ -f $sys/lib/libc.lib && -f $sys/lib/posix.lib && -f $sys/lib/probe.exe ]] ||
    { echo "Run llvm.cmd posix-sdk first" >&2; exit 1; }
(
    native=$out/pool
    obj=$out/obj/pool
    [[ ! -L $native && ! -L $obj ]]
    mkdir -p "$obj" "$native"
    tmp=$(mktemp -d "$obj/work.XXXXXXXX")
    trap 'rm -rf -- "$tmp"' EXIT
    export TMP=$(cygpath -aw "$tmp")
    export TEMP=$TMP TMPDIR=$TMP RUSTUP_NO_UPDATE_CHECK=1
    source tools/pool-runtime.sh
)
if [[ ${1:-} == pool-only ]]; then return 0; fi
source tools/utility-shells.sh
utility_shells
