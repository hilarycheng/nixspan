import argparse
import csv
import ctypes
import os
from pathlib import Path
import re
import secrets
import statistics
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from measure import ROOT, fixture, QUERIES, EXPECTED

WARM = 2
PHASES = ('lookup', 'worker_wait', 'bind', 'mount', 'refill', 'monitor',
          'resume_entry', 'runtime', 'git_init', 'dispatch', 'builtin',
          'git_cleanup', 'exit_wait', 'wait_cleanup', 'shell')


def decode(line, index, elapsed):
    tag, pid, code, freq, *values = line.split()
    q = list(map(int, values))
    if (tag != b'LIFE' or int(pid) <= 0 or int(code) != EXPECTED[index+1] or
            len(q) not in (33, 34) or int(freq) <= 0 or q[22] != index or q[23] not in (0, 1)):
        raise ValueError(('Invalid lifecycle record', index, line))
    parent, child = q[:12], q[12:22]
    hit, begin, wait, ready, bound, mounted, queued, resumed, enter, done = q[23:33]
    warmed = q[33] if len(q) == 34 else 0
    if warmed and (not hit or not parent[8] <= warmed <= ready):
        raise ValueError(('Invalid prewarm handoff', index, line))
    if not hit:
        wait = ready = begin
    points = [begin, wait, ready, bound, mounted, queued, parent[9], child[0],
              child[3], child[4], enter, done, child[5], parent[10], parent[11]]
    if (begin <= 0 or points != sorted(points) or child[:6] != sorted(child[:6]) or
            parent != sorted(parent) or not parent[9] <= resumed <= parent[10] or
            parent[0] <= 0 or parent[8] > (ready if hit else bound)):
        raise ValueError(('Missing or inverted timestamp', index, line))
    scale = 1000 / int(freq)
    spans = [(b-a)*scale for a, b in zip(points, points[1:])]
    outside = elapsed - sum(spans)
    if outside < -0.002:
        raise ValueError(('Fish time shorter than nested trace', elapsed, index, outside))
    row = dict(query=index, command=QUERIES[index], hit=hit, prewarmed=int(bool(warmed)), fish_ms=elapsed)
    row.update(zip(PHASES, spans + [outside]))
    row.update(resume_call=(resumed-parent[9])*scale,
               create=(parent[6]-parent[5])*scale,
               warmup=(warmed-parent[8])*scale if warmed else 0,
               late=max(0, (warmed or parent[8])-wait)*scale if hit else 0,
               fds=(child[1]-child[0])*scale, env=(child[2]-child[1])*scale,
               argv=(child[3]-child[2])*scale, path=child[6]*scale, metadata=child[8]*scale)
    return row


def analyze(raw, log, rounds, function='fish_prompt'):
    groups = []
    for line in raw.decode('utf-8').splitlines():
        m = re.match(r'^\s*\d+\s+(\d+) -*> (.*)$', line)
        if not m:
            continue
        if m[2] == function:
            groups.append([])
        if groups and m[2].startswith('command git '):
            groups[-1].append(int(m[1])/1000)
    count = WARM + rounds + 1
    lines = log.splitlines()
    if len(groups) != count or len(lines) != count*len(QUERIES):
        raise ValueError(('Unexpected number of prompts or records', len(groups), len(lines)))
    rows = []
    for n, group in enumerate(groups):
        if len(group) != len(QUERIES):
            raise ValueError(('Incomplete prompt', n, group))
        for index, elapsed in enumerate(group):
            row = decode(lines[n*len(QUERIES)+index], index, elapsed)
            if WARM <= n < count-1:
                rows.append(dict(round=n-WARM, **row))
    return rows


def report(rows, path):
    hits = [r for r in rows if r['hit']]
    if not hits:
        raise ValueError('No pool hits')
    with path.open('x', newline='', encoding='utf-8') as f:
        writer = csv.DictWriter(f, fieldnames=rows[0].keys())
        writer.writeheader()
        writer.writerows(rows)
    print(path)
    print('Hits', len(hits), '/', len(rows), 'prewarmed', sum(r['prewarmed'] for r in hits))
    for key in ('fish_ms', *PHASES, 'resume_call', 'create', 'warmup', 'late'):
        values = [r[key] for r in hits]
        print(key, 'mean', round(statistics.mean(values), 4),
              'median', round(statistics.median(values), 4))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('lab', type=Path)
    parser.add_argument('--rounds', type=int, default=50)
    parser.add_argument('--bobthefish', action='store_true')
    args = parser.parse_args()
    lab = args.lab.resolve()
    count = args.rounds + WARM + 1
    if (os.name != 'nt' or ctypes.windll.shell32.IsUserAnAdmin() or
            lab.parent != (ROOT/'build').resolve() or not lab.name.startswith('lifecycle.') or
            args.rounds < 1 or count*len(QUERIES) > 2048):
        raise SystemExit('Use a private lifecycle build and an ordinary Windows account')
    env = {k: v for k, v in os.environ.items() if k.upper() in
           ('SYSTEMROOT', 'WINDIR', 'SYSTEMDRIVE', 'USERNAME', 'COMSPEC')}
    env.update(GIT_CONFIG_NOSYSTEM='1', GIT_OPTIONAL_LOCKS='0', GIT_TERMINAL_PROMPT='0',
               LC_ALL='C.UTF-8', TERM='xterm-256color', NX_LIFE_SAMPLES=str(count*len(QUERIES)))
    repo, env = fixture(ROOT/'build', env)
    out = Path(tempfile.mkdtemp(dir=lab, prefix='timing-'))
    profile = 'timing-' + secrets.token_hex(12) + '.tsv'
    opts = ['-N', '-P', '--profile=' + profile]
    if args.bobthefish:
        opts.extend(['-i', '-C', 'source /etc/fish/ptyra.fish; source /etc/fish/precreate.fish'])
        function = 'fish_prompt'
    else:
        function = 'timed_prompt'
        commands = ['command git ' + ' '.join("'" + arg + "'" for arg in q.split()) + ' 2>/dev/null'
                    for q in QUERIES]
        opts.extend(['-C', 'function timed_prompt; set -lx NIXSPAN_PROMPT_POOL 1; ' +
                     '; '.join(commands) + '; end'])
    command = 'for i in ' + ' '.join(map(str, range(count))) + '; ' + function + '; echo; end'
    p = subprocess.run([lab/'trace/bin/fish.exe', *opts, '-c', command], cwd=repo, env=env,
                       stdin=subprocess.DEVNULL, capture_output=True, timeout=180)
    (out/'trace.log').write_bytes(p.stderr)
    if p.returncode or p.stdout.count(b'nxbranch') != count:
        raise RuntimeError((p.returncode, p.stdout[-100:], p.stderr[:160]))
    raw = (repo/profile).read_bytes()
    (out/'fish.tsv').write_bytes(raw)
    rows = analyze(raw, p.stderr, args.rounds, function)
    config = (lab/'trace/etc/nixspan.conf').read_text(encoding='utf-8')
    enabled = bool(re.search(r'^[ \t]*git_prewarm[ \t]*=[ \t]*1[ \t]*$', config, re.M))
    if any(r['prewarmed'] != (r['hit'] and enabled) for r in rows):
        raise ValueError('Configured prewarm mode does not match the handoff')
    report(rows, out/'timing.csv')


if __name__ == '__main__':
    main()
