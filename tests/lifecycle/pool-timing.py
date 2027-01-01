if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

from pathlib import Path
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import perf
import csv
import os
import ctypes
import subprocess
from statistics import mean, median

root = Path.cwd()
lab = Path(sys.argv[1]).resolve(strict=True)
if (os.name != 'nt' or ctypes.windll.shell32.IsUserAnAdmin() or lab.parent != root/'build'
        or not lab.name.startswith('pool.')):
    raise SystemExit('Requires a private build and an ordinary Windows account')

env = {k: v for k, v in os.environ.items() if k.upper() in ('SYSTEMROOT', 'WINDIR', 'SYSTEMDRIVE', 'TMP', 'TEMP')}
exits = ('normal', 'direct', 'cexit')
plans = {'p2': (0, 1), 'parallel': (0, 1), 'generic': (0, 1), 'serial': (0,), **{m: (1,) for m in exits}}
fields = ('mode paced command index source hz begin end wait bind dispatch exited closed '
          'reserve register claim consume queued start image token create created resume ready '
          'entry notified wake bound env args done returned leaving primary '
          'kernel_before user_before kernel_after user_after').split()


def measure(target, mode, path):
    exe = target/'bin/compare.exe'
    if exe.resolve(strict=True) != exe or (target/'home').resolve(strict=True) != target/'home':
        raise ValueError('Unexpected executable or working directory')
    with path.open('xb') as out:
        subprocess.run([exe, mode], cwd=target/'home', env=env, stdin=subprocess.DEVNULL,
                       stdout=out, check=True, timeout=120)


def run(scratch):
    (scratch/'timing').mkdir()
    timed = lab/'timing'
    for mode in ('generic', 'parallel', 'p2'):
        measure(lab, mode, scratch/(mode+'.csv'))
    for mode in ('p2', 'parallel', 'generic', 'serial', 'exit'):
        measure(timed, mode, scratch/'timing'/(mode+'.csv'))


def unpack(fields, values):
    if len(values) != len(fields):
        raise ValueError('Truncated timing record')
    row = dict(zip(fields, values))
    r = {k: int(v) for k, v in row.items() if k not in ('mode', 'command')}
    if r['source'] not in (1, 2) or r['hz'] <= 0:
        raise ValueError('Unexpected cold run or clock')

    def ms(ticks):
        if ticks < 0:
            raise ValueError('Negative interval')
        return ticks*1000/r['hz']

    def span(a, b):
        return ms(r[b] - r[a])

    result = dict(mode=row['mode'], paced=r['paced'], command=row['command'], index=r['index'],
                  hit=int(r['source'] == 1), total=span('begin', 'end'),
                  wait=ms(r['wait']), bind=ms(r['bind']), run=span('dispatch', 'exited'),
                  cleanup=ms(r['closed']), refill=span('queued', 'ready'),
                  queue=span('queued', 'start'), image=span('start', 'image'),
                  token=span('image', 'token'), prepare=span('token', 'create'),
                  create=span('create', 'created'), verify=span('created', 'resume'),
                  startup=span('resume', 'ready'), launch=span('start', 'ready'))
    result['lead'] = (r['begin']-r['start'])*1000/r['hz']
    result['remaining'] = ms(max(0, r['ready']-r['begin']))
    for op in ('reserve', 'register', 'claim', 'consume'):
        result[op] = ms(r[op])
    result['primary_tail'] = span('primary', 'exited')
    for kind in ('kernel', 'user'):
        result['start_'+kind] = r[kind+'_before']/10000
        result['dispatch_'+kind] = (r[kind+'_after']-r[kind+'_before'])/10000
    result['ipc'] = sum(result[k] for k in ('reserve', 'register', 'claim', 'consume'))
    other = result['total'] - sum(result[k] for k in ('wait', 'bind', 'run', 'cleanup', 'ipc'))
    if other < -0.001 or r['ready'] > r['dispatch']:
        raise ValueError('Overlapping foreground intervals')
    result['other'] = max(0, other)
    if row['command'] == 'date':
        result.update(pre_entry=span('resume', 'entry'), initial=span('entry', 'notified'),
                      notify=span('notified', 'ready'), wake=span('dispatch', 'wake'),
                      child_bind=span('wake', 'bound'), env=span('bound', 'env'),
                      args=span('env', 'args'), command_io=span('args', 'done'),
                      exit_tail=span('done', 'exited'), finish_thread=span('done', 'primary'))
        if row['mode'] in ('p2', 'parallel') or row['mode'] in exits:
            result.update(unmap=span('done', 'returned'), returned_to_report=span('returned', 'leaving'),
                          report_to_thread=span('leaving', 'primary'))
    return result


def analyze(lab):
    timed = lab/'timing'
    samples = []
    schedule = []
    for case in ('p2', 'parallel', 'generic', 'serial', 'exit'):
        with (timed/(case+'.csv')).open(newline='') as stream:
            data = list(csv.reader(stream))
            rows = [unpack(fields, v) for v in data]
        expected = [(m, p, 'date' if ((i//2) % 2) ^ (i == 197) else 'true', i)
                    for m in (exits if case == 'exit' else (case,)) for p in plans[m] for i in range(198)]
        if [(r['mode'], r['paced'], r['command'], r['index']) for r in rows] != expected:
            raise ValueError('Incomplete or unordered run')
        samples.extend(rows)
        if case != 'exit':
            for paced in plans[case]:
                points = [dict(zip(fields, v)) for v in data if int(v[1]) == paced]
                windows = [(int(p['start']), int(p['ready'])) for p in points]
                peak = max(sum(a <= start < b for a, b in windows) for start, _ in windows)
                if peak > (2 if case in ('generic', 'parallel') else 1):
                    raise ValueError('Exceeded refill concurrency')
                early = sum(int(p['start']) < int(p['begin']) for p in points)
                ready = sum(int(p['ready']) <= int(p['begin']) for p in points)
                creates = sorted((int(p['create']), int(p['created'])) for p in points)
                overlap = [min(b, d) - c for i, (_, b) in enumerate(creates)
                           for c, d in creates[i+1:] if c < b]
                hz = int(points[0]['hz'])
                schedule.append((case, paced, len(points), peak, early, ready, len(overlap),
                                 median(overlap) * 1000 / hz if overlap else 0))

    with (lab/'schedule.csv').open('x', newline='') as stream:
        writer = csv.writer(stream)
        writer.writerow(('mode', 'paced', 'n', 'peak_starts', 'started_before_request', 'ready_before_request',
                         'overlapping_creates', 'median_overlap_ms'))
        writer.writerows(schedule)

    with (lab/'stages-ms.csv').open('x', newline='') as stream:
        writer = csv.DictWriter(stream, fieldnames=list(dict.fromkeys(k for row in samples for k in row)))
        writer.writeheader()
        writer.writerows(samples)

    output = []
    for mode, intervals in plans.items():
        base = {}
        if mode in ('p2', 'parallel', 'generic'):
            with (lab/(mode+'.csv')).open(newline='') as stream:
                for record in csv.reader(stream):
                    if record[0] == 'time':
                        base.setdefault((record[1].endswith('-paced'), record[2]), []).append(int(record[4])/1e6)
        for paced in intervals:
            for command in ('true', 'date'):
                group = [r for r in samples if (r['mode'],r['paced'],r['command']) == (mode, paced, command)]
                for key in list(group[0])[5:]:
                    perf.series(f'{mode} {paced} {command} {key} ms', (r[key] for r in group))
                hits = [r for r in group if r['hit']]
                control = base.get((paced, command), [])
                if mode in ('p2', 'parallel', 'generic') and len(control) != 99:
                    raise ValueError('Incomplete control')
                control_ms = round(median(control), 4) if control else ''
                for name, subset in [('all', group), ('hit', hits), ('wait', [r for r in group if not r['hit']])]:
                    if not subset:
                        continue
                    for stage in list(group[0])[5:]:
                        times = sorted(r[stage] for r in subset)
                        output.append((mode, paced, command, name, len(times), stage, median(times),
                                       mean(times), times[(95*len(times)-1)//100], control_ms if stage == 'total' and name == 'all' else ''))
    triplets = {(r['mode'], r['index']): r for r in samples if r['mode'] in exits}
    matched = [i for i in range(198) if all(triplets[m, i]['hit'] for m in exits)]
    if not matched:
        raise ValueError('No matched warm workers')
    keys = ['total', 'run', 'exit_tail', 'returned_to_report', 'report_to_thread']
    with (lab/'exit-ms.csv').open('x', newline='') as stream:
        writer = csv.writer(stream)
        writer.writerow(['index', 'command'] + [m+'_'+k for m in exits for k in keys])
        for i in matched:
            writer.writerow([i, triplets['normal', i]['command']] +
                            [triplets[m, i].get(k, '') for m in exits for k in keys])
    with (lab/'summary-ms.csv').open('x', newline='') as stream:
        writer = csv.writer(stream)
        writer.writerow(('mode','paced','command','group','n','stage','median_ms','mean_ms','p95_ms','control_median_ms'))
        writer.writerows(output)


if __name__ == '__main__':
    scratch = Path(os.environ['NX_TEST_SCRATCH'])
    run(scratch)
    analyze(scratch)
