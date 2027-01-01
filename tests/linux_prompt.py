"""Collect a Linux baseline from an installation with the matching Fish profile."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[1] / 'tests/quiet.py'))['run'](__file__)

import json
import os
from pathlib import Path
import platform
import pty
import select
import signal
import subprocess as sp
import sys
import tempfile
import termios
import time

from lifecycle import prompt_probe as probe
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from packages import rules


def collect(work):
    probe.prepare(work)
    repo = work / 'dirty'
    repo.mkdir()
    env = dict(HOME=str(work), PATH='/bin', TERM='xterm-256color', LANG='C.UTF-8',
               GIT_CONFIG_NOSYSTEM='1', GIT_CONFIG_GLOBAL='/dev/null')

    def run(*args):
        return sp.check_output(args, cwd=repo, env=env, timeout=15).decode().strip()

    for i in range(3):
        (repo / f'file-{i}').write_bytes(f'fixture {i}\n'.encode())
    run('git', 'init', '-q', '-b', 'demo')
    run('git', 'add', '.')
    run('git', '-c', 'user.name=Tester', '-c', 'user.email=test@example.invalid', 'commit', '-qm', 'fixture')
    (repo / 'file-1').write_bytes(b'changed\n')
    environment = dict(os='Linux', build=platform.platform(), cpu=platform.processor() or platform.machine(),
                       memory=os.sysconf('SC_PHYS_PAGES') * os.sysconf('SC_PAGE_SIZE'),
                       affinity=sorted(os.sched_getaffinity(0)), load=os.getloadavg(), jobs=1,
                       git=run('git', '--version'), shell=run('fish', '--version'), path='/bin',
                       fixture='demo-3-dirty-v1', prompt=probe.prompt_id(Path('/')), lightweight=True,
                       warmup=rules.WARMUP, validated=True)
    init = (f'source {probe.PROFILE}; source $HOME/path.fish; set -g fish_autosuggestion_enabled 1; '
            f'test (functions --details fish_prompt) = {probe.THEME}/fish_prompt.fish; or exit 1; '
            + probe.PROMPT)
    pid, fd = pty.fork()
    if pid == 0:
        os.chdir(work)
        termios.tcsetwinsize(0, (32, 120))
        os.execve('/bin/fish', ['fish', '-N', '-P', '-i', '-C', init], env)

    def send(op):
        os.write(fd, op.encode() + b'\r')

    def receive(painted, timeout):
        deadline = time.monotonic() + timeout
        data = b''
        while len(data) < 1024 * 1024:
            if not select.select([fd], [], [], max(0, deadline - time.monotonic()))[0]:
                break
            part = os.read(fd, 65536)
            if not part:
                break
            data += part
            if painted(data):
                return
        raise TimeoutError('Linux prompt')

    try:
        return probe.measure(work, environment, send, receive, rules)
    finally:
        os.close(fd)
        if os.waitpid(pid, os.WNOHANG)[0] == 0:
            os.killpg(pid, signal.SIGKILL)
            os.waitpid(pid, 0)


if __name__ == '__main__':
    with tempfile.TemporaryDirectory(prefix='latency-') as tmp:
        import argparse
        parser = argparse.ArgumentParser()
        parser.add_argument('--output', type=Path)
        args = parser.parse_args()
        results = collect(Path(tmp))
        if args.output:
            with args.output.open('x', encoding='utf-8') as dest:
                json.dump(results, dest)
        else:
            import perf
            for op, row in results.items():
                perf.series(op + ' Linux ms', row['ms'])
