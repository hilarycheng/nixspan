"""Run serial diagnostic benchmarks. Only the controller applies interactive latency limits."""
from collections import defaultdict
import csv
import json
import os
from pathlib import Path
import shutil
import signal
import subprocess as sp
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
import perf
from lifecycle.acceptance import emit, kill_tree, short, watchdog


BUILD = Path('build')
LIFE = Path('tests/lifecycle')
PYTHON = (sys.executable, '-B')
WINDOWS = os.name == 'nt'
REPORT = BUILD / 'acceptance.jsonl' if WINDOWS else Path(os.environ.get('NX_LINUX_REPORT', BUILD / 'performance.jsonl'))


def run(*cmd, timeout=300, capture=None, **env):
    with tempfile.TemporaryFile() as out, tempfile.TemporaryFile() as err:
        with sp.Popen(cmd, env=dict(os.environ, NX_BUILD_STREAM='1', NX_BENCH_STREAM='1', **env), stdin=sp.DEVNULL, stdout=out, stderr=err,
                      start_new_session=not WINDOWS) as proc:
            try:
                rc = proc.wait(timeout)
            finally:
                if proc.poll() is None:
                    if WINDOWS:
                        kill_tree(proc.pid)
                    else:
                        os.killpg(proc.pid, signal.SIGKILL)
            if rc:
                lines = []
                for log in (out, err):
                    log.seek(max(0, log.tell() - 8192))
                    lines.extend(log.read().decode(errors='replace').splitlines())
                reason = next((s for s in lines if any(tag in s.lower() for tag in
                               ('error:', 'error c', 'error lnk', 'fatal:', 'fish-bench line'))),
                              next((s for s in reversed(lines) if s.startswith('ERROR ')),
                                   next((s for s in reversed(lines) if s.strip() and not s.startswith('PASS ')),
                                        'no diagnostic')))
                raise RuntimeError(f'{Path(str(cmd[0])).name} exit {rc} {reason[:360]}')
        if capture is None:
            return
        out.seek(max(0, out.tell()-512) if capture == 'ready' else 0)
        return out.read().decode(errors='replace')


def llvm(target, **env):
    return run('cmd.exe', '/d', '/c', 'llvm.cmd', target, **env)


def lab(target, **env):
    output = llvm(target, capture='ready', **env)
    folder = Path(next(line[6:] for line in output.splitlines() if line.startswith('READY=')))
    if folder.resolve().parent != BUILD.resolve() or not folder.is_dir():
        raise ValueError('Invalid benchmark directory')
    return folder


def native(rows, prefix=''):
    count = 0
    for line in rows.splitlines():
        if ' us mean=' not in line:
            continue
        label, fields = line.split(' us ', 1)
        data = {key:float(value) for key, value in (item.split('=') for item in fields.split())}
        perf.save(prefix + label + ' us', data)
        count += 1
    if count != 2:
        raise ValueError('Missing native benchmark results')


def phases(option):
    raw = run(BUILD / 'runner.exe', '--' + option + '-csv', timeout=600, capture='data')
    groups = defaultdict(list)
    for row in csv.DictReader(raw.splitlines()):
        group = ' '.join(row.get(k, '') for k in ('mib', 'events', 'mode')).strip()
        for key, value in row.items():
            if key.endswith('_ns'):
                groups[group, key].append(float(value))
    if not groups:
        raise ValueError('Missing phase timings')
    for (group, key), values in groups.items():
        perf.series(group + ' ' + key, values)


def generic():
    llvm('generic-warm', NIXSPAN_EXEC_BENCH='1', NIXSPAN_WARM_GIT='build/newinstall/bin/git.exe')


def warm_report(root):
    for file, keys in [('execution', 'start bind end stat lstat line'), ('compare', 'setup first wait bind active total')]:
        if not (root / (file + '.csv')).is_file():
            continue
        groups = defaultdict(list)
        with (root / (file + '.csv')).open() as stream:
            rows = csv.reader(stream)
            next(rows)  # CSV header
            for _, mode, variant, *values in rows:
                for key, value in zip(keys.split(), values, strict=True):
                    groups[mode, variant, key].append(float(value))
        if not groups:
            raise ValueError('Empty warm benchmark')
        for key, values in groups.items():
            perf.series(f'{file} {key} ' + ('us' if file == 'execution' else 'ms'), values)


def linux_git():
    with tempfile.TemporaryDirectory() as tmp:
        repo = Path(tmp)
        def git(*args):
            run('git', '-C', repo, *args, GIT_CONFIG_GLOBAL='/dev/null', GIT_CONFIG_NOSYSTEM='1')
        git('init', '-q', '-b', 'nxbranch')
        (repo / 'entry0').write_text('one\n')
        git('add', '.')
        git('-c', 'user.email=test@example.invalid', '-c', 'user.name=Fixture', 'commit', '-qm', 'fixture')
        git('branch', 'base')
        git('branch', '--set-upstream-to=base', 'nxbranch')
        run(*PYTHON, LIFE / 'git-stages-linux.py', repo)


def linux_lifecycle():
    with tempfile.TemporaryDirectory() as tmp:
        lab = Path(tmp)
        direct = lab / 'direct'
        direct.mkdir()
        binaries = lab / 'control/bin'
        binaries.mkdir(parents=True)
        for name in ('driver', 'empty'):
            run('gcc', '-std=c17', '-Wall', '-Wextra', '-Werror', '-O2',
                LIFE / (name + '.c'), '-o', direct / name)
        shutil.copy(direct / 'empty', binaries / 'nxempty')
        (binaries / 'fish').symlink_to('/usr/bin/fish')
        run(*PYTHON, LIFE / 'measure.py', lab)


def linux(case):
    for mode in ('bench', 'alloc', 'fs', 'process', 'fd', 'libc'):
        case('Linux ' + mode, lambda: native(run('bash', 'tests/compare.sh', mode, timeout=90, capture='data')))
    case('Linux Git stages', linux_git)
    case('Linux lifecycle', linux_lifecycle)


def windows(case):
    def script(file, *args, timeout=600):
        run(*PYTHON, file, *args, timeout=timeout)

    def diagnostic(target, file):
        llvm(target)
        script(file)

    def runtime():
        run('cmd.exe', '/d', '/c', 'build.cmd')
        llvm('all')

    def paired(phase):
        output = run('powershell.exe', '-NoProfile', '-File', 'tools/compare-llvm.ps1', '-Phase', str(phase), capture='data')
        first, second = output.split('Clang + LLD')
        native(first, 'MSVC ')
        native(second, 'Clang ')

    def fish():
        llvm('fish-bench', NIXSPAN_TEST_PREFIX='build/newinstall', NIXSPAN_BENCH_RUNS=str(perf.ROUNDS),
             NIXSPAN_BENCH_REPEAT='1', timeout=1200)

    def git():
        install = BUILD / 'newinstall'
        shutil.copytree(BUILD / 'clang/interop', install / 'interop')
        script('ports/git/2.56.1/benchmark.py', install, install / 'usr/share/omf/themes/bobthefish/functions')

    def lifecycle(target, file):
        folder = lab(target)
        script(LIFE / file, folder)

    def creation():
        folder = lab('creation')
        for mode in ('direct', 'native'):
            case('Creation ' + mode, lambda: script(LIFE / 'creation.py', folder, mode))

    def paths():
        folder = lab('prompt-paths')
        script(LIFE / 'prompt_paths.py', folder)

    def profiles():
        tags = 'A B C D D0 E F G H I J K L M pA pB pC pD pD0 pE pF pG pH tH tI tJ tK tL tM'
        llvm('profile-abc', NX_ABC_TAGS=tags, timeout=1800)

        def profile(name, *args, measured=True):
            file = Path('tests/profile-libc') / (name + '.py')
            case(' '.join((name, *args)), lambda: script(file, *args, timeout=1200), measured)

        for args in [(), ('--compat',), ('--lazy',), ('--shared',), ('--lx',)]:
            profile('abc', *args)
            profile('abc-profile', *args)
        for option in ('--lookup', '--probe', '--access'):
            profile('abc', option)
        for tag in 'HIJKLM':
            profile('paths', tag)
        profile('access')
        profile('access-report')
        for args in [(), ('--direct',)]:
            profile('access', *(args or ('--effective',)))
            profile('effective', *args)
            profile('effective', '--trace', *args)
            profile('effective-report', *args)
        llvm('profile-prompt', NX_FLOW_H='1', timeout=600)
        for name in ('h', 'h-nt', 'h-idle'):
            case('Prompt ' + name, lambda: script('tests/profile-prompt/' + name + '.py'), name != 'h-idle')

    for mode in ('bench', 'alloc', 'fs', 'process', 'fd', 'libc'):
        case('MSYS2 ' + mode, lambda: native(run('C:/msys64/usr/bin/bash.exe', '--noprofile',
                                                '--norc', 'tests/compare.sh', mode, capture='data')))
    if case('Native build', runtime, measured=False):
        for phase in range(1, 7):
            case(f'Native comparison {phase}', lambda: paired(phase))
        for compiler in (BUILD, BUILD / 'clang'):
            case(f'{compiler} I/O', lambda: native(run(compiler / 'runner.exe', '--io-bench', capture='data')))
        for option in ('phases', 'suspended', 'memory', 'handles', 'schedule', 'functions'):
            case(option, lambda: phases(option))
    case('Interop', lambda: script('ports/fish/4.9.3/interop.py', 'build/clang/interop', '--offline'), measured=False)
    case('Profile fixture', lambda: script('tests/profile-fixture.py'), measured=False)
    case('Fish', fish)
    case('Git metadata build', lambda: llvm('metadata'), measured=False)
    case('Git', git)
    case('Lifecycle', lambda: lifecycle('lifecycle', 'measure.py'))
    case('Prompt timing', lambda: lifecycle('prompt-timing', 'prompt_timing.py'))
    case('Prompt paths', paths)
    case('Creation build', creation, measured=False)
    for target in ('worker-pool', 'pool-timing', 'shared-pool'):
        case(target, lambda: llvm(target, timeout=600))
    case('Generic warm', generic)
    case('Slow startup', lambda: llvm('slow-start'), measured=False)
    case('Precreate', lambda: script(LIFE / 'precreate.py', lab('precreate'), timeout=2700))
    case('Profile libc', lambda: diagnostic('profile-libc', 'tests/profile-libc/measure.py'))
    case('Profile prompt', lambda: diagnostic('profile-prompt', 'tests/profile-prompt/measure.py'))
    case('Profile variants', profiles, measured=False)


def main():
    BUILD.mkdir(exist_ok=True)
    failed = []
    def case(name, function, measured=True):
        try:
            with tempfile.TemporaryDirectory(dir=BUILD) as tmp:
                data = Path(tmp).resolve() / 'metrics.jsonl'
                os.environ['NX_PERF_FILE'] = str(data)
                function()
                if measured:
                    if not data.is_file() or not data.stat().st_size:
                        raise ValueError('NOT RUN (no measurements)')
                    with REPORT.open('a', encoding='ascii') as dest:
                        for line in data.read_text(encoding='ascii').splitlines():
                            row = json.loads(line)
                            row['label'] = name + ' ' + row['label']
                            print(json.dumps(row), file=dest)
            return True
        except Exception as error:
            reason = short(error)
            if WINDOWS:
                emit('ERROR', name, reason)
            elif len(failed) < 8:
                print('ERROR', name, reason, file=sys.stderr)
            failed.append(name)
            return False
    with tempfile.TemporaryDirectory(dir=BUILD) as tmp:
        os.environ['NX_PROFILE_DIR'] = str(Path(tmp).resolve())
        (windows if WINDOWS else linux)(case)
    return int(bool(failed))


def entry():
    if not WINDOWS:
        def stop(signum, frame):
            raise SystemExit(124)
        signal.signal(signal.SIGTERM, stop)
        sys.exit(main())
    if os.environ.get('NIXSPAN_ACCEPTANCE') != '1' or not __debug__:
        sys.exit('Use the isolated MINI acceptance job')
    timer = watchdog(int(sys.argv[1]), 'Benchmarks')
    emit('START', 'Benchmarks')
    try:
        status = main()
        emit('ERROR' if status else 'DONE', 'Benchmarks')
        sys.exit(status)
    finally:
        timer.cancel()


if __name__ == '__main__':
    try:
        entry()
    except Exception as error:
        sys.exit('ERROR performance.py ' + short(error))
