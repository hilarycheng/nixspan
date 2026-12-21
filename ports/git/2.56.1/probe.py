from pathlib import Path
import hashlib
import json
import os
import re
import shlex
import subprocess
import tarfile
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
LIB = Path(os.environ['NIXSPAN_LIBDIR']).resolve()
CC = ROOT / 'tools/cross/nixspan-cc'
ARCHIVE = 'git-2.56.1.tar.xz'
SHA = 'f0b0bf89264b9bd2e1c640363e7529643989da76281600473c50745cd34a607f'
BUILTINS = 'config describe diff name-rev rev-list rev-parse symbolic-ref'.split()
OBJECTS = [f'builtin/{x}.o' for x in BUILTINS]
FALLBACKS = '''NO_CURL NO_OPENSSL NO_GETTEXT NO_PTHREADS NO_UNIX_SOCKETS NO_ICONV
NO_MMAP NO_PREAD NO_GETPAGESIZE NO_STRLCPY NO_STRCASESTR NO_MEMMEM NO_STRTOUMAX
NO_MKDTEMP NO_SETITIMER NO_SYS_SELECT_H NO_WRITEV'''.split()
QUERIES = [
    'rev-parse --git-dir', 'config --bool bash.showDirtyState',
    'diff --no-ext-diff --quiet --exit-code',
    'diff --cached --no-ext-diff --quiet --exit-code',
    'rev-parse --verify --quiet refs/stash', 'rev-list --left-right @{upstream}...HEAD',
    'describe --tags --exact-match', 'symbolic-ref --quiet --short HEAD',
    'config init.defaultBranch', 'rev-parse --show-prefix', 'rev-parse --show-toplevel',
]


def run(cwd, *args, check=True, **kwargs):
    return subprocess.run(args, cwd=cwd, text=True, capture_output=True,
                          check=check, timeout=300, **kwargs)


def source(work):
    archive = work.parent / ARCHIVE
    if not archive.exists():
        temp = work / ARCHIVE
        run(work, 'curl', '--proto', '=https', '--proto-redir', '=https', '-fsSL',
            '--retry', '2', '-o', temp, 'https://www.kernel.org/pub/software/scm/git/' + ARCHIVE)
        archive = temp
    with archive.open('rb') as data:
        if hashlib.file_digest(data, 'sha256').hexdigest() != SHA:
            raise SystemExit('Git archive digest mismatch')
        data.seek(0)
        with tarfile.open(fileobj=data) as tar:
            tar.extractall(work, filter='data')
    if archive.parent == work:
        archive.replace(work.parent / ARCHIVE)
    src = work / 'git-2.56.1'
    path = src / 'git.c'
    start, tail = path.read_text().split('static struct cmd_struct commands[] = {')
    commands, end = tail.split('\n};', 1)
    wanted = {q.split()[0] for q in QUERIES}
    rows = [row for row in commands.splitlines() if row.split('"')[1:2]
            and row.split('"')[1] in wanted]
    if len(rows) != len(wanted) or not all(row.endswith('},') for row in rows):
        raise SystemExit('Unexpected Git command table')
    path.write_text(start + 'static struct cmd_struct commands[] = {' + '\n' +
                    '\n'.join(rows) + '\n};' + end)
    return src


def host_build(src):
    options = [*FALLBACKS, 'NO_REGEX', 'NO_RUST', 'NO_TCLTK', 'NO_EXPAT', 'NO_PERL', 'NO_PYTHON']
    build = run(src, 'make', '-s', '-j2', 'git', 'CC=gcc', 'BUILTIN_OBJS=' + ' '.join(OBJECTS),
                *[x + '=YesPlease' for x in options], 'HAVE_SYNC_FILE_RANGE=', 'HAVE_SYSINFO=',
                'HAVE_GETDELIM=', 'HAVE_GETRANDOM=', 'LDFLAGS=-Wl,--gc-sections',
                'CFLAGS=-O1 -ffunction-sections -fdata-sections -fno-builtin -std=gnu17', check=False)
    if build.returncode:
        raise SystemExit(build.stderr[-2000:])
    trace = HERE / 'trace.c'
    targets = re.findall(r'^WRAP\([^,]+,(\w+),', trace.read_text(), re.M)
    run(src, 'gcc', '-std=gnu17', '-Wall', '-Wextra', '-Werror', '-O1', '-ffunction-sections',
        '-fdata-sections', '-Wl,--gc-sections', *['-Wl,--wrap=' + n for n in targets],
        trace, 'git.o', *OBJECTS, 'common-main.o', 'libgit.a', '-lz', '-o', '../traced')
    return targets


def native_scan(src):
    flags = ['-std=gnu17', '-U_MSC_VER', '-I.', '-Icompat/regex', '-DNO_STRUCT_ITIMERVAL',
             '-DHAVE_CLOCK_GETTIME', *['-D' + name for name in FALLBACKS]]
    result = {}
    for obj in ['git.o', 'common-main.o', *OBJECTS]:
        unit = obj[:-2] + '.c'
        deps = run(src, CC, *flags, '-E', '-M', '-MG', '-MT', 'probe', unit)
        paths = shlex.split(deps.stdout.replace('\\' + '\n', ' '))[1:]
        missing = sorted({p for p in paths if not (src / p).exists()})
        output = src.parent / (Path(unit).stem + '.obj')
        attempt = run(src, CC, *flags, '-c', unit, '-o', output, check=False)
        first = next((s for s in attempt.stderr.splitlines() if 'error:' in s), None)
        if attempt.returncode and not first:
            raise SystemExit(attempt.stderr)
        result[unit] = dict(missing=missing, error=first, compiled=not attempt.returncode)
    return result


def symbols(src, targets):
    libs = [LIB / f'{name}.lib' for name in ('libc', 'posix', 'jump')]
    sdk = set(run(src, 'llvm-nm', '-g', '-j', '--defined-only', *libs).stdout.splitlines())
    dynamic = run(src, 'nm', '-D', '-u', 'git').stdout.splitlines()
    imports = {line.split()[-1].split('@')[0] for line in dynamic}
    imports = {s.removesuffix('64') for s in imports}
    gaps = {s.removesuffix('64') for s in targets} - sdk
    external = sorted(imports - sdk - gaps)
    if gaps - imports - {'atexit'}:
        raise SystemExit('Unexpected host imports. Check the wrapper list against nm -D -u git.')
    return dict(candidates=sorted(gaps), other_host_symbols=external)


def fixtures(work):
    repo = work / 'fixture'
    repo.mkdir()
    def git(*args):
        return run(repo, '/usr/bin/git', *args)

    git('init', '-q', '-b', 'main')
    git('config', 'user.name', 'Fixture')
    git('config', 'user.email', 'fixture@example.invalid')
    git('config', 'init.defaultBranch', 'main')
    git('config', 'bash.showDirtyState', 'true')
    sub = repo / 'sub'
    sub.mkdir()
    item = sub / 'item'
    item.write_text('base\n')
    git('add', '.')
    git('commit', '-qm', 'base')
    yield 'clean', repo
    git('branch', 'base')
    git('branch', '--set-upstream-to=base', 'main')
    item.write_text('stash\n')
    git('stash', 'push', '-q')
    item.write_text('committed\n')
    git('commit', '-qam', 'next')
    git('tag', 'v1')
    item.write_text('staged\n')
    git('add', '.')
    item.write_text('dirty\n')
    yield 'dirty', sub
    git('checkout', '--detach', '-q')
    git('repack', '-ad')
    yield 'detached-packed', sub


def exercise(work):
    rows = []
    for scenario, cwd in fixtures(work):
        for query in QUERIES:
            ref, actual = [run(cwd, executable, *query.split(), check=False)
                           for executable in ('/usr/bin/git', work / 'traced')]
            if actual.returncode != ref.returncode or actual.stdout != ref.stdout:
                raise SystemExit(f'{scenario}: {query}: {actual.stderr} != {ref.stderr}')
            hits = re.findall(r'^NXCALL (\w+)$', actual.stderr, re.M)
            rows.append(dict(scenario=scenario, query=query, status=actual.returncode,
                             host_calls=sorted({s.removesuffix('64') for s in hits})))
    return rows


def main():
    if os.geteuid() == 0:
        raise SystemExit('Use an ordinary build account')
    cache = ROOT / 'build/git'
    cache.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=cache) as folder:
        work = Path(folder)
        home = work / 'home'
        home.mkdir()
        for key in list(os.environ):
            if key.startswith(('GIT_', 'XDG_', 'MAKEFLAGS', 'MAKEFILES')):
                del os.environ[key]
        os.environ.update(HOME=str(home), LC_ALL='C', GIT_CONFIG_NOSYSTEM='1',
                          GIT_CONFIG_GLOBAL='/dev/null', GIT_CEILING_DIRECTORIES=str(work))
        src = source(work)
        targets = host_build(src)
        report = dict(version='2.56.1', sha256=SHA, native=native_scan(src),
                      symbols=symbols(src, targets), linux_checks=exercise(work))
        print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
