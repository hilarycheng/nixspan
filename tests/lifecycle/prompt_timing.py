if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

import argparse
import ctypes
import os
from pathlib import Path
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import perf
import re
import secrets
import subprocess

sys.dont_write_bytecode = True
from measure import ROOT, fixture, QUERIES

WARM = perf.WARMUP


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('lab', type=Path)
    parser.add_argument('--rounds', type=int, default=perf.ROUNDS)
    args = parser.parse_args()
    lab = args.lab.resolve()
    count = args.rounds + WARM
    if (os.name != 'nt' or ctypes.windll.shell32.IsUserAnAdmin() or
            lab.parent != (ROOT/'build').resolve() or not lab.name.startswith('lifecycle.') or
            not 1 <= args.rounds <= 99 or count*len(QUERIES) > 2048):
        raise SystemExit('Use a private lifecycle build and an ordinary Windows account')
    env = {k: v for k, v in os.environ.items() if k.upper() in
           ('SYSTEMROOT', 'WINDIR', 'SYSTEMDRIVE', 'USERNAME', 'COMSPEC')}
    env.update(GIT_CONFIG_NOSYSTEM='1', GIT_OPTIONAL_LOCKS='0', GIT_TERMINAL_PROMPT='0',
               LC_ALL='C.UTF-8', TERM='xterm-256color')
    repo, env = fixture(ROOT/'build', env)
    out = Path(os.environ['NX_TEST_SCRATCH'])
    profile = 'timing-' + secrets.token_hex(12) + '.tsv'
    opts = ['-N', '-P', '--profile=' + profile]
    commands = ['command git ' + ' '.join("'" + arg + "'" for arg in q.split()) + ' 2>/dev/null'
                for q in QUERIES]
    opts.extend(['-C', 'function timed_prompt; ' + '; '.join(commands) + '; end'])
    command = 'for i in ' + ' '.join(map(str, range(count))) + '; timed_prompt; echo; end'
    shell = lab / 'control/bin/fish.exe'
    p = subprocess.run([shell, *opts, '-c', command], cwd=repo, env=env,
                       stdin=subprocess.DEVNULL, capture_output=True, timeout=180)
    if p.returncode or p.stdout.count(b'nxbranch') != count:
        raise RuntimeError((p.returncode, p.stdout[-100:], p.stderr[:160]))
    raw = (repo/profile).read_bytes()
    (repo/profile).unlink()
    (out/'fish.tsv').write_bytes(raw)
    if p.stderr:
        raise ValueError('Unexpected Native Fish diagnostic')
    times = [int(m[1])/1000 for line in raw.decode().splitlines()
             if (m := re.match(r'^\s*\d+\s+(\d+) -*> command git ', line))]
    if len(times) != count * len(QUERIES):
        raise ValueError('Incomplete Native Fish query profile')
    for i, query in enumerate(QUERIES):
        perf.series(query + ' ms', times[i::len(QUERIES)][WARM:], args.rounds)


if __name__ == '__main__':
    main()
