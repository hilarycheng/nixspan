if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

import ctypes
import os
from pathlib import Path
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import perf
import re
import subprocess

sys.dont_write_bytecode = True
from measure import ROOT, fixture, QUERIES, EXPECTED


def check(lab):
    if os.name != 'nt' or ctypes.windll.shell32.IsUserAnAdmin():
        raise RuntimeError('Requires a non-elevated Windows account')
    if lab.parent != (ROOT/'build').resolve() or not lab.name.startswith('prompt.'):
        raise ValueError(lab)
    env = {k: v for k, v in os.environ.items() if k.upper() in
           ('SYSTEMROOT', 'WINDIR', 'SYSTEMDRIVE', 'USERNAME', 'COMSPEC')}
    env.update(GIT_CONFIG_NOSYSTEM='1', GIT_OPTIONAL_LOCKS='0', GIT_TERMINAL_PROMPT='0',
               LC_ALL='C.UTF-8', TERM='xterm-256color', NIXSPAN_POOL_TRACE='1')
    repo, env = fixture(ROOT/'build', env)
    nested = repo/'\u9999\u6e2f space'/'deep'
    nested.mkdir(parents=True)
    top = '/' + repo.drive[0].lower() + repo.as_posix()[2:]

    shell = lab / 'control/bin/fish.exe'

    def run(cwd, command):
        return subprocess.run([shell, '-N', '-P', '-c', command],
                              cwd=cwd, env=env, encoding='utf-8', timeout=30,
                              capture_output=True, stdin=subprocess.DEVNULL)

    commands = ['command git ' + ' '.join("'" + arg + "'" for arg in q.split()) +
                '; echo STATUS$status' for q in QUERIES]
    for cwd in (repo, nested):
        p = run(cwd, '; '.join(commands))
        codes = [int(n) for n in re.findall(r'^STATUS(\d+)$', p.stdout, re.M)]
        if p.stderr.count('pool-tool git ') != len(QUERIES):
            raise ValueError('Missing Native Git launches')
        if codes != EXPECTED[1:]:
            raise RuntimeError((cwd, p.stdout, p.stderr))
        prefix = '' if cwd == repo else cwd.relative_to(repo).as_posix() + '/'
        gitdir = '.git' if cwd == repo else top + '/.git'
        if not p.stdout.startswith(gitdir + '\n') or 'nxbranch\n' not in p.stdout or not\
                p.stdout.endswith(prefix + '\nSTATUS0\n' + top + '\nSTATUS0\n'):
            raise RuntimeError(p.stdout)

    for change in ('', 'set -lx NX_TEST_CHANGE 1; ', 'cd ..; '):
        p = run(nested, commands[9] + '; ' + change + commands[10])
        if (p.returncode or p.stdout.count('STATUS0\n') != 2 or
                not p.stdout.endswith(top + '\nSTATUS0\n') or
                p.stderr.count('pool-tool git ') != 2):
            raise RuntimeError(('Invalid prompt handoff', change, p.stdout, p.stderr))

    costs_for_paths(run, repo)


def costs_for_paths(run, repo):
    costs = run(repo, 'command path-cost')
    measurements = [[], [], []]
    for line in costs.stdout.splitlines():
        entry, ns = map(int, line.split())
        measurements[entry].append(ns)
    if costs.returncode or any(len(v) != perf.ROUNDS for v in measurements):
        raise RuntimeError((costs.returncode, costs.stderr))
    for name, values in zip(('present', 'missing leaf', 'missing parent'), measurements):
        perf.series('path ' + name + ' ns', values)


if __name__ == '__main__':
    check(Path(sys.argv[1]).resolve())
