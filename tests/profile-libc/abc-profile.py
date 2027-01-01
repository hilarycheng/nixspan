"""Split stat/lstat inclusive time into header detection and remaining work."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

import sys
import csv
from pathlib import Path
from statistics import median
import importlib.util

spec=importlib.util.spec_from_file_location("fixture",Path(__file__).with_name("measure.py"))
m=importlib.util.module_from_spec(spec)
spec.loader.exec_module(m)
lazy='--lazy' in sys.argv
lx='--lx' in sys.argv
shared=lx or '--shared' in sys.argv
compat=shared or lazy or '--compat' in sys.argv
prefix = 'lx' if lx else 'shared' if shared else 'lazy' if lazy else 'compat' if compat else 'abc'
with (m.perf.PROFILE/f'{prefix}-profile.csv').open('w',newline='') as f:
    writer=csv.writer(f)
    writer.writerow(['variant','command','stat_lstat_fstat_ms' if compat else 'stat_lstat_ms','excluding_script_mode_ms','script_mode_ms',
                     'header_ms','header_nested_nt' if compat else 'header_reads','NtCreateFile','NtClose','NtReadFile','all_Nt','EA_reads','directory_queries','scans']+(['cache_checks','stat_EA_lookups'] if shared else []))
    for tag in (('D','F','G','H') if lx else ('D','E','F','G') if shared else ('D','E','F') if lazy else ('D','E') if compat else ('A','B','C','D0','D')):
        lab=Path('build/abc-p'+tag).resolve()
        m.LAB=lab
        m.REPO=lab/"home/case-io/repo"
        m.LOG=lab/"trace.bin"
        m.run()
        frames=[]
        for i,(name,frame) in enumerate(m.decode()):
            def get(key,col=1):
                return frame.get(key,(0,0,0,0))[col]
            # lstat wraps fstatat. The fixed workload uses ordinary repo paths.
            total=get('stat')+get('lstat')
            if compat:
                total+=get('fstat')
            detection=get('script_mode')+get('legacy_header')
            frames.append([total/1000,(total-detection)/1000,detection/1000,(get('script_header')+get('legacy_header'))/1000,
                           get('script_header',3)+get('legacy_header',3),get('NtCreateFile',0),get('NtClose',0),
                           get('NtReadFile',0),get('[module]',3),get('NtQueryEaFile',0),get('NtQueryDirectoryFile',0),get('ea_scan',0)]+([get('ea_empty',0),get('ea_cached',0)] if shared else []))
        for i,name in enumerate(m.COMMANDS+['[prompt]']):
            samples=frames[i::7] if i<7 else [[sum(c) for c in zip(*frames[j+1:j+7])] for j in range(0,len(frames),7)]
            for field, values in enumerate(zip(*samples)):
                m.perf.series(f'{tag} {name} metric {field}', values)
            row=[tag,name,*[round(median(c),4) for c in zip(*samples)]]
            writer.writerow(row)
            if i==7:
                print(row,flush=True)
