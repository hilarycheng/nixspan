if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[3] / 'tests/quiet.py'))['run'](__file__)

from pathlib import Path
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[3] / 'tests'))
import perf
import argparse
import ctypes
import json
import os
import re
import shutil
import statistics
import subprocess
import tempfile
import time

sys.dont_write_bytecode = True
os.environ.setdefault('NIXSPAN_LIBDIR', '.')
from probe import QUERIES

WINDOWS = os.name == 'nt'


def peak_kib(proc):
    if not WINDOWS:
        status = Path(f'/proc/{proc.pid}/status').read_text()
        return int(re.search(r'VmHWM:\s+(\d+)', status)[1])
    class Memory(ctypes.Structure):
        _fields_ = [('size', ctypes.c_uint32), ('faults', ctypes.c_uint32),
                    ('peak', ctypes.c_size_t), ('rest', ctypes.c_size_t * 7)]
    mem = Memory()
    mem.size = ctypes.sizeof(mem)
    if not ctypes.windll.psapi.GetProcessMemoryInfo(ctypes.c_void_p(int(proc._handle)),
                                                    ctypes.byref(mem), mem.size):
        raise OSError('Cannot read the test shell working set')
    return mem.peak // 1024


def profile(engine, shell, repo, rounds, env):
    tool = 'git'
    setup = ['set -g theme_git_worktree_support yes', 'set -g theme_display_git_untracked no',
             'set -g theme_display_git_default_branch yes', 'set -g theme_ignore_ssh_awareness yes',
             'set -g theme_display_user no', 'set -g theme_display_hostname no']
    # Load the unmodified functions from the same test fixture for both engines.
    for name in ['__bobthefish_colors', '__bobthefish_glyphs', 'fish_prompt']:
        setup.append('source ../theme/' + name + '.fish; or exit 69')
    setup.extend(['command -q ' + tool + '; or exit 70', 'fish_prompt', 'echo', 'echo NXREADY'])
    queries = []
    for q in QUERIES:
        args = ' '.join("'" + a + "'" for a in q.split())
        queries += [f'command {tool} {args} >/dev/null 2>/dev/null', 'echo NXRC$status']
    body = ['command ls -l >/dev/null; or exit 71', 'echo NXLS', *queries, 'echo GIT_DONE',
            'true', 'fish_prompt', 'echo', 'echo NXPROMPT']
    cycles = ' '.join(map(str, range(rounds + perf.WARMUP)))
    program = '\n'.join([*setup, 'for cycle in ' + cycles, *body, 'end'])
    commands = [str(shell), '-N', '-P', '-c', program]
    rows, codes, output, failures = [], [], [], []
    peak = 0
    with (repo.parent / (engine + '.stderr')).open('wb') as errors:
        proc = subprocess.Popen(commands, cwd=repo, env=env, stdin=subprocess.DEVNULL,
                                stdout=subprocess.PIPE, stderr=errors)
        for raw in proc.stdout:
            now = time.perf_counter_ns()
            line = raw.decode('utf-8', 'replace').strip()
            if line == 'NXREADY':
                peak = peak_kib(proc)
                start = now
            elif line == 'NXLS':
                listed = now
                codes = []
            elif line.startswith('NXRC'):
                codes.append(int(line[4:]))
            elif line == 'GIT_DONE':
                queried = now
            elif line == 'NXPROMPT':
                rows.append([(listed-start)/1e6, (queried-listed)/1e6, (now-queried)/1e6])
                if len(rows) < rounds + perf.WARMUP:
                    peak = max(peak, peak_kib(proc))
                start = now
                if codes != [0, 0, 0, 0, 1, 0, 128, 0, 0, 0, 0]:
                    failures.append(codes)
            else:
                output.append(line)
        rc = proc.wait()
    (repo.parent / (engine + '.prompt')).write_text('\n'.join(output), encoding='utf-8')
    prompts = [s for s in output if s]
    if (rc or len(rows) != rounds+perf.WARMUP or failures or len(prompts) != rounds+perf.WARMUP+1 or
            not all('nxbranch' in s for s in prompts) or
            (repo.parent / (engine + '.stderr')).stat().st_size):
        raise RuntimeError((engine, rc, len(rows), failures, output[:2], repo.parent))
    measured = rows[perf.WARMUP:]
    stats = {k:perf.series(f'Git {engine} {k}', values, rounds)
             for k, values in zip(('ls_ms', 'queries_ms', 'prompt_ms'), zip(*measured))}
    return dict(engine=engine, rows=measured, shell_peak_kib=peak, **stats)


def main():
    elevated = ctypes.windll.shell32.IsUserAnAdmin() if WINDOWS else os.geteuid() == 0
    if elevated:
        raise SystemExit('Run unelevated')
    p = argparse.ArgumentParser()
    p.add_argument('lab', type=Path)
    p.add_argument('theme', type=Path)
    p.add_argument('--rounds', type=int, default=perf.ROUNDS)
    args = p.parse_args()
    if not 1 <= args.rounds <= 99:
        p.error('Use 1 to 99 measured rounds')
    lab = args.lab.resolve()
    folder = Path(tempfile.mkdtemp(prefix='measure-', dir=lab))
    print(folder, flush=True)
    repo, home = folder/'repo', folder/'home'
    repo.mkdir()
    home.mkdir()
    shutil.copytree(args.theme, folder / 'theme')
    env = {k: v for k, v in os.environ.items() if k.upper() in
           ('SYSTEMROOT','WINDIR','SYSTEMDRIVE','USERNAME','COMSPEC','USER')}
    env.update(HOME=str(home), PATH='/usr/bin:/bin', GIT_CONFIG_NOSYSTEM='1',
               GIT_CEILING_DIRECTORIES=str(folder), GIT_TERMINAL_PROMPT='0',
               GIT_OPTIONAL_LOCKS='0', LC_ALL='C.UTF-8', TERM='xterm-256color')
    if WINDOWS:
        msys = Path('C:/msys64/usr/bin')
        ref = lab/'interop/git/ucrt64/bin/git.exe'
        env.update(TMP=str(home), TEMP=str(home), PATH=os.pathsep.join([
            str(ref.parent), str(Path(env['SYSTEMROOT'])/'System32')]))
        native = dict(env, PATH='/bin')
        unix = dict(env, PATH=os.pathsep.join([str(lab/'msys/usr/bin'),str(msys),env['SYSTEMROOT']+'\\System32']))
        engine = 'native' if (lab/'bin/git.nx.dll').is_file() else 'mingit'
        targets = [(engine, lab/'bin/fish.exe', native), ('msys2', msys/'fish.exe', unix)]
    else:
        ref = Path('/usr/bin/git')
        targets = [('linux',lab/'optimized/debug/fish',dict(env,PATH=str(lab/'bin')+':/usr/bin:/bin'))]
    def git(*a):
        subprocess.run([ref, *a], cwd=repo, env=env, check=True, capture_output=True)
    git('init', '-q', '-b', 'nxbranch')
    git('config', 'user.name', 'Fixture')
    git('config', 'user.email', 'fixture@example.invalid')
    git('config', 'core.autocrlf', 'false')
    git('config', 'init.defaultBranch', 'main')
    git('config', 'bash.showDirtyState', 'true')
    for i in range(32):
        (repo / f'entry{i}').write_bytes(b'one\n')
    git('add', '.')
    git('commit', '-qm', 'start')
    git('branch', 'base')
    git('branch', '--set-upstream-to=base', 'nxbranch')
    report = {}
    for engine, shell, e in targets:
        if engine != 'mingit':
            for binary in (['nxmeta','oldmeta'] if engine == 'native' else ['nxmeta']):
                cmd = [shell, '-N', '-P', '-c', f'{binary} entry0']
                result = subprocess.run(cmd, cwd=repo, env=e, text=True, capture_output=True,
                                        timeout=60, check=True)
                samples = [list(map(int,line.split())) for line in result.stdout.splitlines()]
                report[engine + '-' + binary] = [
                    perf.series(f'Git {engine} {binary} {key} us',
                                (v/1000 for k, v in samples if k == key)) for key in (0, 1)]
        data = profile(engine, shell, repo, args.rounds, e)
        report[engine] = data
        print({k:v for k,v in data.items() if k!='rows'}, flush=True)
    shutil.rmtree(folder)


if __name__ == '__main__':
    main()
