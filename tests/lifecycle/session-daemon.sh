set -eu
lab=$(mktemp -d build/session.XXXXXXXX)
echo "LAB=$lab"
mkdir "$lab"/{real,fault,tmp}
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
cp "$lab/target/release/nixspand.exe" "$lab/real/"
"${cc[@]}" /UNATIVE /MD /Isrc /Fo"$lab/parent.obj" src/core/session-daemon.c
"${cc[@]}" /UNATIVE /MD /Isrc /Fo"$lab/test.obj" tests/lifecycle/session-daemon.c
"$tools/lld-link.exe" /nologo /wx /incremental:no /dynamicbase /highentropyva /nxcompat \
    /guard:cf /cetcompat /subsystem:console /opt:ref /out:"$lab/real/test.exe" "$lab/test.obj" \
    advapi32.lib bcrypt.lib kernel32.lib msvcrt.lib
cp "$lab/real/test.exe" "$lab/fault/test.exe"
cp "$lab/real/test.exe" "$lab/fault/nixspand.exe"
python.exe -B - "$lab" <<'PY'
import ctypes
import os
from pathlib import Path
import subprocess
import sys

lab = Path(sys.argv[1]).resolve(strict=True)
if os.name != 'nt' or ctypes.windll.shell32.IsUserAnAdmin() or lab.parent != Path.cwd()/'build' or not lab.name.startswith('session.'):
    raise SystemExit('Requires a private build and an ordinary Windows account')
env = {k: v for k, v in os.environ.items() if k.upper() in ('SYSTEMROOT', 'WINDIR', 'SYSTEMDRIVE', 'TMP', 'TEMP')}
for name, args in [('real', []), ('fault', ['--faults'])]:
    cwd = lab/name
    subprocess.run([cwd/'test.exe', *args], cwd=cwd, env=env, stdin=subprocess.DEVNULL, check=True, timeout=20)
PY
