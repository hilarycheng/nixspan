"""Measure a fixed serial OMF workload on Windows. Keep raw argv local."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

import csv
import importlib.util
from pathlib import Path
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import perf
from statistics import median
import struct
import subprocess
import threading
import time

spec = importlib.util.spec_from_file_location('fixture',Path(__file__).parents[1]/'profile-libc/measure.py')
fixture = importlib.util.module_from_spec(spec)
spec.loader.exec_module(fixture)
lab = Path('build/flow').resolve()
log = lab/'flow.bin'
fixture.LAB = lab
fixture.REPO = lab/'home/case-io/repo'
fixture.LOG = log
fields = ('spawn_pack verify claim validate bind monitor wake worker load import env args '
          'main callbacks flush terminate collect reap').split()

def read(path=log,detail=False):
    data = fixture.trace_data
    hz, = struct.unpack_from('<q',data)
    records = list(struct.iter_unpack('<21qII256s6q' if detail else '<21qII256s',data[8:]))
    size = (fixture.WARM + fixture.N) * len(fixture.COMMANDS)
    assert len(records)>=size and hz>0
    previous = 0
    for i,row in enumerate(records[-size:],1):
        t = list(row[:19])
        wait,connected,pid,handles,raw = row[19:24]
        line = raw.decode('utf-16le').split('\0')[0].replace('"','')
        name = fixture.COMMANDS[(i-1)%7]
        if not (line==name or line.startswith(name+' ')) or not pid or t[0]<previous:
            raise ValueError((i,name,line,pid,t[0],previous))
        assert t[6]<=wait<=t[16] and t[2]<=connected<=t[3]
        if any(b<a for a,b in zip(t,t[1:])):
            raise ValueError((i,name,t))
        gap=(t[0]-previous)*1000/hz
        previous=t[-1]
        if i > fixture.WARM * len(fixture.COMMANDS):
            extra=[]
            if detail:
                marks=[connected,*row[24:29],t[3]]
                assert all(a<=b for a,b in zip(marks,marks[1:])),(name,marks)
                assert t[8]<=row[29]<=t[9],name
                extra=[(b-a)*1000/hz for a,b in zip(marks,marks[1:])]
                extra.extend([(row[29]-t[8])*1000/hz,(t[9]-row[29])*1000/hz])
            yield [handles,gap,(t[17]-wait)*1000/hz,(connected-t[2])*1000/hz,(t[-1]-t[0])*1000/hz,*[(b-a)*1000/hz for a,b in zip(t,t[1:])],*extra]

def timed_run(args, *, timeout, capture_output, check, **kwargs):
    # Wait with the normal timeout while stdout is timestamped.
    buf=[]
    def observe(stream):
        start=None
        for line in stream:
            now=time.perf_counter_ns()
            if b'NXLS0' in line:
                start=now
            elif b'NXEND' in line and start is not None:
                wall.append((now-start)/1e6)
                start=None
            buf.append(line)
    with subprocess.Popen(args,stdout=subprocess.PIPE,stderr=subprocess.PIPE,**kwargs) as p:
        reader=threading.Thread(target=observe,args=(p.stdout,))
        reader.start()
        try:
            p.wait(timeout)
        finally:
            if p.poll() is None:
                p.kill()
                p.wait()
            reader.join()
        result=subprocess.CompletedProcess(args,p.returncode,b''.join(buf),p.stderr.read())
        result.check_returncode()
        return result

if __name__=='__main__':
    wall=[]
    fixture.run(timed_run)
    assert len(wall)==fixture.WARM+fixture.N
    rows=list(read())
    groups=[rows[k+1:k+7] for k in range(0,len(rows),7)]
    with (perf.PROFILE/'phases.csv').open('w',newline='') as f:
        out=csv.writer(f)
        out.writerow(['command','handles','gap_before_ms','overlap_wait_ms','within_claim_connect_ms','total_ms',*[k+'_ms' for k in fields]])
        def emit(name,samples):
            for field, series in zip(['handles','gap','overlap','connect','total',*fields], zip(*samples), strict=True):
                perf.series(f'prompt {name} {field}', series)
            values=[round(median(c),4) for c in zip(*samples)]
            if name.startswith('['):
                values[0]=''
            out.writerow([name,*values])
            print(name,values)
        for i,name in enumerate(fixture.COMMANDS):
            emit(name,rows[i::7])
        for label,n in [('[git]',5),('[prompt children]',6)]:
            emit(label,[[sum(c) for c in zip(*g[:n])] for g in groups])
    perf.series('prompt wall ms', wall[fixture.WARM:])
    perf.series('outside children ms',
                (w-sum(r[4] for r in g) for w,g in zip(wall[fixture.WARM:],groups,strict=True)))
