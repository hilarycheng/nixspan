import ctypes
import os
from pathlib import Path
import re
import statistics
import subprocess
import sys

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

    def run(cwd, command, **extra):
        return subprocess.run([lab/'bin/fish-prompt.exe', '-N', '-P', '-c', command],
                              cwd=cwd, env=dict(env, **extra), encoding='utf-8', timeout=30,
                              capture_output=True, stdin=subprocess.DEVNULL)

    scope = 'set -lx NIXSPAN_PROMPT_POOL 1; '
    commands = ['command git ' + ' '.join("'" + arg + "'" for arg in q.split()) +
                '; echo STATUS$status' for q in QUERIES]
    for cwd in (repo, nested):
        p = run(cwd, scope + '; '.join(commands))
        codes = [int(n) for n in re.findall(r'^STATUS(\d+)$', p.stdout, re.M)]
        traces = re.findall(r'^prompt-pool 1 (\d+) (?:fresh|hit)$', p.stderr, re.M)
        if codes != EXPECTED[1:] or list(map(int, traces)) != list(range(len(QUERIES))):
            raise RuntimeError((cwd, p.stdout, p.stderr))
        prefix = '' if cwd == repo else cwd.relative_to(repo).as_posix() + '/'
        gitdir = '.git' if cwd == repo else top + '/.git'
        if not p.stdout.startswith(gitdir + '\n') or 'nxbranch\n' not in p.stdout or not\
                p.stdout.endswith(prefix + '\nSTATUS0\n' + top + '\nSTATUS0\n'):
            raise RuntimeError(p.stdout)

    for change, state in [('', 'hit'), ('set -lx NX_TEST_CHANGE 1; ', 'fresh'), ('cd ..; ', 'fresh')]:
        p = run(nested, scope + commands[9] + '; ' + change + commands[10])
        if (p.returncode or p.stdout.count('STATUS0\n') != 2 or
                not p.stdout.endswith(top + '\nSTATUS0\n') or
                f'prompt-pool 1 10 {state}\n' not in p.stderr):
            raise RuntimeError(('Invalid prompt handoff', change, p.stdout, p.stderr))

    def rejected(cwd, query='rev-parse --git-dir', **extra):
        p = run(cwd, scope + 'command git ' + query, **extra)
        if not p.returncode or p.stdout or re.search(r' (?:fresh|hit)$', p.stderr, re.M):
            raise RuntimeError((cwd, query, p.returncode, p.stdout, p.stderr))

    rejected(repo, '--version')
    rejected(repo, GIT_DIR='.git')
    rejected(repo, GIT_WORK_TREE='.')
    rejected(repo, GIT_COMMON_DIR='.git')
    rejected(nested, GIT_CEILING_DIRECTORIES=str(repo))
    rejected(nested, GIT_CEILING_DIRECTORIES=top)
    (nested/'.git').write_text('gitdir: ../../.git\n', encoding='utf-8')
    rejected(nested)
    print('PASS: root, nested, 11 native queries, handoff, cwd/env changes, rejected overrides, ceilings and gitfile')
    costs = run(repo, 'command path-cost')
    measurements = [[], [], []]
    for line in costs.stdout.splitlines():
        entry, ns = map(int, line.split())
        measurements[entry].append(ns)
    if costs.returncode or any(len(v) != 15 for v in measurements):
        raise RuntimeError((costs.returncode, costs.stderr))
    print('PASS: path aliases, median ns (present, missing leaf, missing parent)',
          [statistics.median(v) for v in measurements])


if __name__ == '__main__':
    check(Path(sys.argv[1]).resolve())
