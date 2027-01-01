if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

import argparse
import csv
import ctypes
import hashlib
import os
from pathlib import Path
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import perf
import subprocess
import time

sys.dont_write_bytecode = True
from measure import QUERIES, ROOT, fixture


def identity(path):
    if path.resolve() != path or path.stat().st_nlink != 1:
        raise ValueError(path)
    with path.open('rb') as f:
        return hashlib.file_digest(f, 'sha256').hexdigest(), os.fstat(f.fileno()).st_mtime_ns


def parse_direct(raw, inner):
    freq, *lines = raw.splitlines()
    freq = int(freq)
    if freq <= 0 or len(lines) != 4*(perf.WARMUP+perf.ROUNDS):
        raise ValueError('Incomplete paired probe')
    seen = set()
    for line in lines:
        n, slot, start, total, create, verify, run = map(int, line.split(b','))
        if (not 0 <= slot < 4 or not 0 <= n < perf.WARMUP+perf.ROUNDS or (n, slot) in seen or start <= 0 or
                not 0 <= create <= total or bool(create) != inner or min(total, verify, run) < 0):
            raise ValueError(line)
        seen.add((n, slot))
        yield dict(round=n, warmup=n < perf.WARMUP, slot=slot, counter=start,
                   start_native_ms=1000*total/freq, create_ms=1000*create/freq if inner else '',
                   verify_ms=1000*verify/freq, run_wait_ms=1000*run/freq)


def prompt(host, cwd, env, count, log):
    args = [host, '-N', '-P']
    body = '; '.join('command git ' + ' '.join("'" + a + "'" for a in cmd.split()) +
                     ' 2>/dev/null' for cmd in QUERIES)
    script = 'for i in ' + ' '.join(map(str, range(count))) + '; echo BEGIN; ' + body + '; echo END; end'
    with log.open('xb') as err:
        p = subprocess.Popen([*args, '-c', script], cwd=cwd, env=env, stdin=subprocess.DEVNULL,
                             stdout=subprocess.PIPE, stderr=err)
        elapsed = []
        begin = None
        branch = False
        for line in p.stdout:
            now = time.perf_counter_ns()
            if line.strip() == b'BEGIN':
                begin, branch = now, False
            branch |= b'nxbranch' in line
            if line.rstrip().endswith(b'END') and begin and branch:
                elapsed.append((now-begin)/1e6)
                begin = None
        rc = p.wait(timeout=20)
    if rc or len(elapsed) != count:
        raise RuntimeError((rc, len(elapsed), log))
    if log.stat().st_size:
        raise ValueError('Unexpected Native Fish diagnostic')
    return [dict(round=i, prompt_ms=t) for i, t in enumerate(elapsed)]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('lab', type=Path)
    parser.add_argument('mode', choices=['direct', 'native'])
    parser.add_argument('--rounds', type=int, default=perf.ROUNDS)
    parser.add_argument('--at', type=int, nargs='+', default=[0], help='Seconds since first sample')
    args = parser.parse_args()
    lab = args.lab.resolve()
    if (os.name != 'nt' or ctypes.windll.shell32.IsUserAnAdmin() or
            lab.parent != (ROOT/'build').resolve() or not lab.name.startswith('creation.') or
            not 1 <= args.rounds <= 99 or min(args.at) < 0 or args.at != sorted(set(args.at))):
        raise SystemExit('Use a private creation lab, an ordinary Windows account and increasing offsets')
    env = {k: v for k, v in os.environ.items() if k.upper() in
           ('SYSTEMROOT', 'WINDIR', 'SYSTEMDRIVE', 'USERNAME', 'COMSPEC')}
    out = Path(os.environ['NX_TEST_SCRATCH'])
    env.update(TEMP=str(out), TMP=str(out), GIT_OPTIONAL_LOCKS='0', GIT_CONFIG_NOSYSTEM='1',
               GIT_TERMINAL_PROMPT='0', LC_ALL='C.UTF-8', TERM='xterm-256color')
    print(out, flush=True)
    direct = args.mode == 'direct'
    if direct:
        files = [lab/f'slot{i}/git.exe' for i in range(4)] + [lab/'inner.exe', lab/'outer.exe']
    else:
        files = [lab/'bin/git.exe', lab/'bin/fish.exe', lab/'bin/fish.nx.dll']
        repo, env = fixture(ROOT/'build', env)
    identities = {f: identity(f) for f in files}
    with (out/'images.csv').open('x', newline='') as stream:
        writer = csv.writer(stream)
        writer.writerow(['image', 'sha256', 'mtime_ns'])
        writer.writerows((f.relative_to(lab), *values) for f, values in identities.items())
    start = time.monotonic()
    for offset in args.at:
        time.sleep(max(0, start+offset-time.monotonic()))
        if any(identity(f) != values for f, values in identities.items()):
            raise RuntimeError('Image changed during measurement')
        rows = []
        stamp = time.time_ns()
        if direct:
            for i, variant in enumerate(['inner', 'outer']):
                p = subprocess.run([lab/(variant+'.exe')], cwd=lab, env=env, check=True,
                                   stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, timeout=120)
                (out/f'{offset}-{i}-{variant}.txt').write_bytes(p.stdout)
                rows.extend(dict(block=i, mode=variant, **r) for r in parse_direct(p.stdout, variant=='inner'))
        else:
            rows = prompt(files[1], repo, env, args.rounds+perf.WARMUP, out/f'{offset}.log')
            for r in rows:
                r['warmup'] = r['round'] < perf.WARMUP
        with (out/f'{offset}.csv').open('x', newline='') as stream:
            writer = csv.DictWriter(stream, fieldnames=['sample_start_ns', *rows[0]])
            writer.writeheader()
            writer.writerows(dict(sample_start_ns=stamp, **r) for r in rows)
        groups = {}
        for row in rows:
            if row['warmup']:
                continue
            label = (row['mode'], row['slot']) if direct else (args.mode,)
            for field, value in row.items():
                if field.endswith('_ms') and value != '':
                    groups.setdefault((*label, field), []).append(value)
        for key, values in groups.items():
            perf.series(f'creation {offset} {key}', values, perf.ROUNDS if direct else args.rounds)


if __name__ == '__main__':
    main()
