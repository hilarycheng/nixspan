if [[ $BASH_SOURCE == "$0" && ${NX_BUILD_STREAM:-} != 1 ]]; then
    exec bash "$(dirname "$0")/../../tools/quiet-build.sh" "$0" "$@"
fi
set -eu
lab=$(mktemp -d build/generic.XXXXXXXX)
echo "LAB=$lab"
out=$lab
obj=$lab/obj
sys=$lab/sysroot
sdk=(/I"$sys/include" /Itests)
native=$lab/bin
mkdir -p "$obj" "$sys"/{lib,include} "$native" "$lab"/{etc,home,tmp} "$lab/home/late dir"
printf '[user]\nhome = /home\n[performance]\ngit_precreate = 2\ngit_prewarm = 1\n' > "$lab/etc/nixspan.conf"
: > "$lab/etc/fstab"
printf 'a' > "$lab/home/marker"
printf 'b' > "$lab/home/late dir/marker"
runtime
"${cc[@]}" "${sdk[@]}" /Fo"$obj/probe.obj" tests/lifecycle/warm-probe.c
link_native probe "$obj/probe.obj"
host=("$tools/lld-link.exe" /nologo /wx /incremental:no /dynamicbase /highentropyva /nxcompat
      /guard:cf /cetcompat /subsystem:console /opt:ref /stack:8388608)
"${cc[@]}" /UNATIVE /MD /Isrc /Fo"$obj/" src/win32-launch.c tests/lifecycle/warm-test.c
"${host[@]}" /out:"$native/warm-test.exe" "$obj/warm-test.obj" "$obj/win32-launch.obj" \
    advapi32.lib bcrypt.lib ntdll.lib kernel32.lib msvcrt.lib
"${cc[@]}" /UNATIVE /MD /Isrc /Fo"$obj/compare.obj" tests/lifecycle/warm-compare.c
"${host[@]}" /out:"$native/warm-compare.exe" "$obj/compare.obj" \
    advapi32.lib bcrypt.lib ntdll.lib kernel32.lib msvcrt.lib
"$native/warm-test.exe"
if [[ ${NIXSPAN_EXEC_BENCH:-0} == 1 ]]; then
    "${cc[@]}" "${sdk[@]}" /Fo"$obj/execution.obj" tests/lifecycle/execution.c
    link_native execution "$obj/execution.obj"
    "${cc[@]}" /UNATIVE /MD /Isrc /Fo"$obj/measure.obj" tests/lifecycle/execution.c
    "${host[@]}" /out:"$native/measure.exe" "$obj/measure.obj" "$obj/win32-launch.obj" \
        advapi32.lib bcrypt.lib ntdll.lib kernel32.lib msvcrt.lib
    printf 'ordinary text\n' > "$lab/home/sample"
    (cd "$lab/home" && ../bin/measure.exe) > "$lab/execution.csv"
fi
if [[ -n "${NIXSPAN_WARM_GIT:-}" ]]; then
    image=$NIXSPAN_WARM_GIT
    [[ $image == build/*/bin/git.exe && $image != *..* && -f $image && ! -L $image ]]
    module=${image%.exe}.nx.dll
    [[ -f $module && ! -L $module ]]
    cp -- "$image" "$module" "$native/"
    check_native "$native/git.exe"
    check_native "$native/git.nx.dll"
    python.exe -B tools/cross/pair.py --verify "$native/git.exe" "$native/git.nx.dll"
    python.exe -B - "$lab" <<'PY'
import ctypes
import os
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path.cwd()/'tests/lifecycle'))
from measure import fixture

lab = Path(sys.argv[1]).resolve()
if os.name != 'nt' or ctypes.windll.shell32.IsUserAnAdmin() or lab.parent != Path.cwd()/'build' or not lab.name.startswith('generic.'):
    raise SystemExit('Requires a private build and an ordinary Windows account')
env = {k: v for k, v in os.environ.items() if k.upper() in ('SYSTEMROOT','WINDIR','SYSTEMDRIVE','USERNAME','COMSPEC')}
env.update(GIT_CONFIG_NOSYSTEM='1', GIT_OPTIONAL_LOCKS='0', GIT_TERMINAL_PROMPT='0',
           TEMP=str(lab/'tmp'), TMP=str(lab/'tmp'), LC_ALL='C.UTF-8')
repo, _ = fixture(lab/'home', env)
with (lab/'compare.csv').open('xb') as stream:
    subprocess.run([lab/'bin/warm-compare.exe'], cwd=repo, env=env, stdin=subprocess.DEVNULL,
                   stdout=stream, check=True, timeout=260)
PY
fi
if [[ -f $lab/execution.csv || -f $lab/compare.csv ]]; then
    python.exe -B tests/native-report.py --warm "$lab"
    rm -f -- "$lab/execution.csv" "$lab/compare.csv"
fi
echo "READY=$lab"
