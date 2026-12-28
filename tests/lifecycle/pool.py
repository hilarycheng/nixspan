from pathlib import Path
import ctypes
import os
import statistics
import subprocess
import sys

root = Path.cwd()
lab = Path(sys.argv[1]).resolve(strict=True)
if os.name != 'nt' or ctypes.windll.shell32.IsUserAnAdmin() or lab.parent != root/'build' or not lab.name.startswith('pool.'):
    raise SystemExit('Requires a private build and an ordinary Windows account')
env = {k: v for k, v in os.environ.items() if k.upper() in ('SYSTEMROOT', 'WINDIR', 'SYSTEMDRIVE', 'TMP', 'TEMP')}
def report(path):
    samples = {}
    for line in path.read_text().splitlines():
        row = line.split(',')
        if row[0] != 'time':
            print(line)
            continue
        _, mode, cmd, source, ns, rss = row
        samples.setdefault((mode, cmd), []).append((int(ns)/1e6, source, int(rss)))
    for (mode, cmd), values in samples.items():
        if len(values) != 40:
            raise RuntimeError('Incomplete measurements')
        timings = sorted(v[0] for v in values)
        hits = sum(v[1] == '1' for v in values)
        print(f'{mode} {cmd} median={statistics.median(timings):.3f} p95={timings[37]:.3f} '
              f'mean={statistics.mean(timings):.3f} ms hits={hits if mode.startswith(("p2", "parallel")) else "-"} '
              f'peak_rss_KiB={statistics.median(v[2] for v in values) or "-"}')


# The low-integrity token cannot traverse a user-private build tree.
# Only true/date run here. Use a fixed, already traversable directory.
system=ctypes.create_unicode_buffer(260)
if not 0 < ctypes.windll.kernel32.GetSystemDirectoryW(system,len(system)) < len(system):
    raise ctypes.WinError()

for mode in ('check-cwd','check', 'check-parallel', 'stall', 'stall-parallel', 'p2', 'parallel', 'generic'):
    exe = lab/('stall' if mode.startswith('stall') else 'bin')/'compare.exe'
    path = lab/(mode+'.csv')
    with path.open('xb') as out:
        cwd=system.value if mode in ('check','check-parallel','p2','parallel') else lab/'home'
        subprocess.run([exe, mode], cwd=cwd, env=env, stdin=subprocess.DEVNULL, stdout=out,
                       check=True, timeout=50)
    report(path)

distro = os.environ.get('NIXSPAN_WSL_DISTRO')
if distro:
    work = lab/'linux'
    work.mkdir()
    path = lab/'linux.csv'
    script = """set -eu
test "$(id -u)" -ne 0
test "$(id -u)" = "$(id -ru)"
export TMPDIR="$PWD" LC_ALL=C
set -- -std=c17 -Wall -Wextra -Werror -O2 -D_FORTIFY_SOURCE=2 -fstack-protector-strong -fPIE -pie -Wl,-z,relro,-z,now
gcc "$@" ../../../tests/lifecycle/pool-command.c -o command
gcc "$@" ../../../tests/lifecycle/pool-linux.c -o compare
./compare"""
    with path.open('xb') as out:
        subprocess.run(['wsl.exe', '-d', distro, '--cd', str(work), '--exec', '/bin/sh', '-c', script],
                       stdin=subprocess.DEVNULL, stdout=out, check=True, timeout=40)
    report(path)
