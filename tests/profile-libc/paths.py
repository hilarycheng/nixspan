"""Audit each Native libc lookup. Keep original paths and handles on the VM."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

from collections import Counter,defaultdict
import csv
import importlib.util
import json
from pathlib import Path
from statistics import median
import struct
import sys

spec=importlib.util.spec_from_file_location('fixture',Path(__file__).with_name('measure.py'))
m=importlib.util.module_from_spec(spec)
spec.loader.exec_module(m)
event=struct.Struct('<QQ8I48s768s')
header=struct.Struct('<128s4Q')


def decode(lab,tag):
    names=json.loads((lab/'names.json').read_text())
    base=header.size+32*len(names)
    size=base+8+256*event.size
    data=(lab/'trace.bin').read_bytes() if '--decode' in sys.argv else m.trace_data
    assert len(data)%size==0 and len(data)>=size*7*(m.N+m.WARM)
    for j in range(m.N*7):
        offset=len(data)-(m.N*7-j)*size
        cmd=m.COMMANDS[j%7]
        raw,cycles,ticks,hz,errors=header.unpack_from(data,offset)
        assert raw.startswith((cmd+' ').encode()) and not errors and cycles and 0<ticks<hz,(cmd,errors)
        count,=struct.unpack_from('<I',data,offset+base)
        expected=sum(struct.unpack_from('<Q',data,offset+header.size+32*i)[0]
                     for i,n in enumerate(names) if n.split('.')[0] in
                     ('NtCreateFile','NtOpenFile','NtQueryInformationByName'))
        assert count==expected and count<=256,(cmd,count,expected)
        for k in range(count):
            dt,root,nt,caller,status,access,how,opts,length,line,fn,path=event.unpack_from(
                data,offset+base+8+k*event.size)
            path=path[:length].decode('utf-16le')
            fn=fn.rstrip(b'\0').decode()
            yield [tag,1+j//7,cmd,k+1,names[nt].split('.')[0],fn,line,
                   names[caller] if caller<len(names) else '-',f'{status:08X}',hex(root),path,
                   hex(access),how,hex(opts),round(dt*ticks*1e6/hz/cycles,4)]


if __name__=='__main__':
    tag=sys.argv[1]
    assert tag in ('H','I','J','K','L','M')
    lab=Path('build/abc-t'+tag).resolve()
    m.LAB=lab
    m.REPO=lab/'home/case-io/repo'
    m.LOG=lab/'trace.bin'
    if '--decode' not in sys.argv:
        m.run()
    headers='variant sample command order api function line outer_span status root path access disposition options us'.split()
    durations={cmd:[0.0]*m.N for cmd in m.COMMANDS}
    totals=Counter()
    groups=defaultdict(list)
    with (m.perf.PROFILE/f'paths-{tag}.csv').open('w',newline='',encoding='utf8') as f:
        out=csv.writer(f)
        out.writerow(headers)
        for row in decode(lab,tag):
            out.writerow(row)
            durations[row[2]][row[1]-1]+=row[-1]
            if row[2]!='ls':
                totals[row[4],row[8]]+=1
            path=row[10].replace('\\','/').replace(lab.as_posix(),'<lab>')
            key=(*row[2:6],row[7],row[8],bool(int(row[9],16)),path,*row[11:14])
            groups[key].append(row[-1])
    for command, values in durations.items():
        m.perf.series(f"{tag} {command} lookup us", values)
    print(tag,{k:v/m.N for k,v in totals.items()},flush=True)
    with (m.perf.PROFILE/f'lookup-{tag}.csv').open('w',newline='',encoding='utf8') as f:
        out=csv.writer(f)
        out.writerow(['command','order','api','caller','outer_span','ntstatus','relative','path',
                      'access','disposition','options','samples','median_us'])
        for key,times in groups.items():
            out.writerow([*key,len(times),round(median(times),4)])
