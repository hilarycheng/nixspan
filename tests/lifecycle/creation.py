import argparse
import csv
import ctypes
import hashlib
import os
from pathlib import Path
import statistics
import subprocess
import sys
import tempfile
import time

sys.dont_write_bytecode = True
from measure import EXPECTED, QUERIES, ROOT, fixture


def identity(path):
    if path.resolve() != path or path.stat().st_nlink != 1:
        raise ValueError(path)
    with path.open('rb') as f:
        return hashlib.file_digest(f, 'sha256').hexdigest(), os.fstat(f.fileno()).st_mtime_ns


def parse_direct(raw, inner):
    freq, *lines = raw.splitlines()
    freq = int(freq)
    if freq <= 0 or len(lines) != 96:
        raise ValueError('Incomplete paired probe')
    seen = set()
    for line in lines:
        n, slot, start, total, create, verify, run = map(int, line.split(b','))
        if (not 0 <= slot < 4 or not 0 <= n < 24 or (n, slot) in seen or start <= 0 or
                not 0 <= create <= total or bool(create) != inner or min(total, verify, run) < 0):
            raise ValueError(line)
        seen.add((n, slot))
        yield dict(round=n, warmup=n < 4, slot=slot, counter=start,
                   start_native_ms=1000*total/freq, create_ms=1000*create/freq if inner else '',
                   verify_ms=1000*verify/freq, run_wait_ms=1000*run/freq)


def parse_parent(raw, trace, count):
    lines = raw.splitlines()
    if len(lines) != count*len(QUERIES):
        raise ValueError('Unexpected process count')
    for i, line in enumerate(lines):
        n, index = divmod(i, len(QUERIES))
        tag, pid, code, freq, *ticks = line.split()
        hz = int(freq)
        q = list(map(int, ticks))
        if (tag != b'LIFE' or int(pid) <= 0 or int(code) != EXPECTED[index+1] or hz <= 0 or
                len(q) != (34 if trace else 22) or q[0] <= 0 or q[:12] != sorted(q[:12]) or
                q[6] <= q[5] or (trace and (q[22] != index or q[23] not in (0, 1) or q[33]))):
            raise ValueError(line)
        yield dict(round=n, query=index, command=QUERIES[index], hit=q[23] if trace else '',
                   create_ms=1000*(q[6]-q[5])/hz, resume_wait_ms=1000*(q[10]-q[9])/hz)


def prompt(host, cwd, env, mode, count, bob, log):
    args = [host, '-N', '-P']
    if bob:
        args += ['-i', '-C', 'source /etc/fish/ptyra.fish; source /etc/fish/precreate.fish']
        body = 'fish_prompt'
    else:
        args += ['-C', 'set -gx NIXSPAN_PROMPT_POOL 1']
        body = '; '.join('command git ' + ' '.join("'" + a + "'" for a in cmd.split()) +
                         ' 2>/dev/null' for cmd in QUERIES)
    script = 'for i in ' + ' '.join(map(str, range(count))) + '; echo BEGIN; ' + body + '; echo END; end'
    e = dict(env, NX_LIFE_SAMPLES=str(count*len(QUERIES)))
    with log.open('xb') as err:
        p = subprocess.Popen([*args, '-c', script], cwd=cwd, env=e, stdin=subprocess.DEVNULL,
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
    raw = log.read_bytes()
    if mode == 'plain':
        if raw:
            raise ValueError(raw[:120])
        return [dict(round=i, prompt_ms=t) for i, t in enumerate(elapsed)]
    return [dict(**r, prompt_ms=elapsed[r['round']]) for r in parse_parent(raw, mode == 'trace', count)]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('lab', type=Path)
    parser.add_argument('mode', choices=['direct', 'plain', 'parent', 'trace'])
    parser.add_argument('--rounds', type=int, default=10)
    parser.add_argument('--bobthefish', action='store_true')
    parser.add_argument('--at', type=int, nargs='+', default=[0], help='Seconds since first sample')
    args = parser.parse_args()
    lab = args.lab.resolve()
    if (os.name != 'nt' or ctypes.windll.shell32.IsUserAnAdmin() or
            lab.parent != (ROOT/'build').resolve() or not lab.name.startswith('creation.') or
            not 1 <= args.rounds <= 180 or min(args.at) < 0 or args.at != sorted(set(args.at))):
        raise SystemExit('Use a private creation lab, an ordinary Windows account and increasing offsets')
    env = {k: v for k, v in os.environ.items() if k.upper() in
           ('SYSTEMROOT', 'WINDIR', 'SYSTEMDRIVE', 'USERNAME', 'COMSPEC')}
    out = Path(tempfile.mkdtemp(dir=lab, prefix='run-'))
    env.update(TEMP=str(out), TMP=str(out), GIT_OPTIONAL_LOCKS='0', GIT_CONFIG_NOSYSTEM='1',
               GIT_TERMINAL_PROMPT='0', LC_ALL='C.UTF-8', TERM='xterm-256color')
    print(out, flush=True)
    direct = args.mode == 'direct'
    if direct:
        files = [lab/f'slot{i}/nxgit.exe' for i in range(4)] + [lab/'inner.exe', lab/'outer.exe']
    else:
        files = [lab/'bin/nxgit.exe', lab/'bin'/(args.mode+'.exe')]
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
            for i, variant in enumerate(['inner', 'outer', 'outer', 'inner']):
                p = subprocess.run([lab/(variant+'.exe')], cwd=lab, env=env, check=True,
                                   stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, timeout=120)
                (out/f'{offset}-{i}-{variant}.txt').write_bytes(p.stdout)
                rows.extend(dict(block=i, mode=variant, **r) for r in parse_direct(p.stdout, variant=='inner'))
        else:
            rows = prompt(files[1], repo, env, args.mode, args.rounds+3, args.bobthefish, out/f'{offset}.log')
            for r in rows:
                r['warmup'] = not 2 <= r['round'] < args.rounds+2
        with (out/f'{offset}.csv').open('x', newline='') as stream:
            writer = csv.DictWriter(stream, fieldnames=['sample_start_ns', *rows[0]])
            writer.writeheader()
            writer.writerows(dict(sample_start_ns=stamp, **r) for r in rows)
        for slot in range(4 if direct else 1):
            sample = [r for r in rows if not r['warmup'] and r.get('slot', 0) == slot]
            for field in ['start_native_ms', 'create_ms', 'prompt_ms']:
                values = [r[field] for r in sample if r.get(field, '') != '' and
                          (field != 'prompt_ms' or not r.get('query'))]
                if values:
                    print(offset, slot, field, 'median', round(statistics.median(values), 4), flush=True)


if __name__ == '__main__':
    main()
