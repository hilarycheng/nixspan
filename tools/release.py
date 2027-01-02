#!/usr/bin/env python3
"""Validate history, run release checks on MINI and promote only verified Windows builds."""
import argparse
from contextlib import ExitStack
from functools import cache
import json
import os
from pathlib import Path
import re
import secrets
import shlex
import subprocess as sp
import sys
import time
from tempfile import TemporaryDirectory

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent))
from packages import rules, upstream
from packages.rules import require

ROOT = Path(__file__).resolve().parents[1]
DIST = ROOT / 'dist'
MINI = ['ssh', '-T', '-o', 'BatchMode=yes', '-o', 'ConnectTimeout=15', '-o', 'StrictHostKeyChecking=yes',
        '-o', 'IdentitiesOnly=yes',
        '-i', str(Path.home() / '.ssh/mini'), '-J', 'mini', '-p', '22222', 'builder@127.0.0.1']


def git(*args):
    return sp.check_output(['git', '--no-replace-objects', *args])


@cache
def dictionary():
    return set(Path('/usr/share/dict/american-english').read_text().lower().split())


def english(message):
    # The controller runs on Ubuntu. Ignore conventional commit labels and paths
    # when looking for English prose. Always check the entire message for Unicode.
    if re.search(r'[^\x20-\x7e\t\n\r]', message) or not message.strip():
        return False
    for line in message.strip().splitlines():
        line = re.sub(r'^\w+(?:\([^)]*\))?!?:\s+', '', line)
        line = re.sub(r'\S+[./]\S+', '', line)
        words = re.findall('[a-z]{2,}', line.lower())
        if words and sum(w in dictionary() for w in words) / len(words) < .4:
            return False
    return bool(re.search('[a-zA-Z]{2,}', message))


def history():
    require(git('rev-parse', '--is-shallow-repository').strip() == b'false', 'Full Git history required')
    fields = git('log', '--no-show-signature', '-z', '--format=%H%x00%B', 'HEAD').decode().split('\0')
    bad = [oid[:12] for oid, msg in zip(fields[:-1:2], fields[1::2], strict=True) if not english(msg)]
    require(not bad, 'Non-English commit messages: ' + ', '.join(bad))


def previous():
    # 097 is the last release before the triplet policy.
    latest = DIST / 'latest'
    if latest.is_symlink():
        folder = latest.resolve(strict=True)
        require(folder.parent == DIST, 'Invalid latest link')
        rules.version(folder.name)
        return folder.name, folder
    require(not latest.exists(), 'Refusing to replace an unmanaged latest directory')
    return '0.9.7', DIST / '097'


def preflight():
    patches = upstream.tree(ROOT, upstream.approvals())
    version = rules.current()
    old, folder = previous()
    rules.advance(old, version)
    for path in DIST.iterdir():
        if path.is_dir() and re.fullmatch(r'\d+\.\d+\.\d+', path.name):
            require(rules.version(path.name) < rules.version(version), 'Version already used or older than dist')
    require(not git('tag', '--list', version, 'v' + version), 'Version already tagged')
    history()
    require(not git('status', '--porcelain', '--untracked-files=all'), 'Commit all release inputs first')
    require(git('config', '--get', 'core.hooksPath').strip() == b'.githooks', 'Run tools/release.py install')
    require(os.access('.githooks/commit-msg', os.X_OK), 'Inactive commit hook')
    rules.checksums(folder)
    return version, folder, git('rev-parse', 'HEAD').decode().strip(), patches


def start_mini():
    sp.run(['ssh', '-n', '-o', 'BatchMode=yes', '-o', 'ConnectTimeout=10', 'mini',
            'cd nixspan-win && (test -s vm.pid || ./start-isolated.sh)'], check=True, timeout=30)
    deadline = time.monotonic() + 240
    while time.monotonic() < deadline:
        probe = sp.run([*MINI, 'hostname'], stdin=sp.DEVNULL, capture_output=True, timeout=30)
        if probe.returncode == 0:
            require(probe.stdout.strip().lower() == b'win', 'Unexpected MINI guest')
            return
        if b'Permission denied' in probe.stderr or b'Host key' in probe.stderr:
            raise ValueError(probe.stderr.decode(errors='replace'))
        time.sleep(3)
    raise TimeoutError('MINI release VM did not become ready')


def remote(command, **kwargs):
    monitor = kwargs.pop('monitor', None)
    if monitor:
        monitor.stream([*MINI, command], kwargs.get('input'))
    else:
        sp.run([*MINI, command], check=True, timeout=kwargs.pop('timeout', 6 * 3600), **kwargs)


def mini_fish(source, archive, approved, source_hash):
    # Stream the locked source to an isolated Linux workspace on MINI.
    # Only the explicitly named linker inputs and probes reach the Windows job.
    command = (
        'set -eu; work=$(mktemp -d); trap \'rm -rf -- "$work"\' EXIT; '
        'cd "$work"; tar -xf -; '
        f'printf %s {shlex.quote(approved.decode("ascii"))} | '
        f'bash tools/packages/fish-linux.sh {shlex.quote(source_hash)} >&2; '
        'tar -C build/fish/native -czf - SHA256SUMS fish.lib main.obj probes'
    )
    with source.open('rb') as data, archive.open('xb') as result:
        sp.run(['ssh', '-T', '-o', 'BatchMode=yes', '-o', 'ConnectTimeout=15',
                '-o', 'StrictHostKeyChecking=yes', 'mini', command],
               stdin=data, stdout=result, check=True, timeout=3600)
    return rules.fish_archive(archive)


def build(*, publish=True, monitor=None):
    import fcntl
    DIST.mkdir(exist_ok=True)
    with ExitStack() as stack:
        lock = os.open(DIST, os.O_RDONLY | os.O_DIRECTORY)
        stack.callback(os.close, lock)
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        version, old, commit, patches = preflight()
        if monitor:
            monitor.status('DONE Preflight')
            monitor.linux_performance()
            monitor.baseline()
            monitor.begin('MINI startup')
        start_mini()
        job = secrets.token_hex(8)
        ident = dict(version=version, commit=commit, build=job, builder='MINI', patches=patches)
        dest = 'nx-' + job
        with TemporaryDirectory(dir=DIST, prefix='.candidate-') as tmp:
            work = Path(tmp)
            # Keep the deployment directory free of logs and build inputs.
            archive = work / 'source.tar'
            with archive.open('wb') as out:
                sp.run(['git', 'archive', '--format=tar', commit], check=True, stdout=out)
            ident['source_sha256'] = rules.source_archive(archive)
            output = work / 'out'
            output.mkdir()
            remote(f'mkdir {dest}')
            try:
                with archive.open('rb') as stream:
                    remote(f'cd /d {dest} && tar.exe -xf -', stdin=stream)
                cd = (f'cd /d {dest} && set "PATH=%USERPROFILE%\\python312;%PATH%" && '
                      'set "PYTHONDONTWRITEBYTECODE=1" && ')
                approved = json.dumps(sorted(upstream.approvals())).encode('ascii')
                cross = work / 'fish.tar.gz'
                if monitor:
                    monitor.begin('Linux Fish build')
                ident['fish_inputs_sha256'] = mini_fish(archive, cross, approved, ident['source_sha256'])
                with cross.open('rb') as stream:
                    remote(f'cd /d {dest} && mkdir fish-input && tar.exe -xzf - -C fish-input', stdin=stream)
                require(monitor is not None, 'Missing acceptance supervisor')
                monitor.begin('Windows build and runtime')
                seconds = monitor.remaining(18000)
                remote(cd + 'set "NX_BUILD_STREAM=1" && ' +
                       f"python.exe -B tools/packages/mini.py {commit} {job} {ident['source_sha256']} {seconds}",
                       input=approved, monitor=monitor)
                # Previous binaries are unavailable during compilation or packaging.
                remote(cd + 'mkdir previous')
                for name in sorted(rules.FILES):
                    with (old / name).open('rb') as data:
                        remote(cd + f'python.exe -c "import sys,pathlib; pathlib.Path(\'previous/{name}\').write_bytes(sys.stdin.buffer.read())"', stdin=data)
                monitor.begin('MINI acceptance')
                gate_failed = False
                try:
                    for script, limit in [('tests/lifecycle/release_gate.py', 7200), ('tests/performance.py', 5400)]:
                        if script == 'tests/performance.py':
                            monitor.phase = ''
                            monitor.begin('MINI performance')
                        seconds = monitor.remaining(limit)
                        before = len(monitor.errors)
                        try:
                            remote(cd + 'set "NIXSPAN_ACCEPTANCE=1" && '
                                   f'python.exe -B {script} {seconds}', monitor=monitor)
                        except RuntimeError as error:
                            if len(monitor.errors) == before:
                                monitor.errors.append(f'{script} {str(error)[:120]}')
                            if script.endswith('release_gate.py'):
                                gate_failed = True
                finally:
                    with (work / 'measurements').open('wb') as data:
                        remote(cd + 'if exist build\\acceptance.jsonl type build\\acceptance.jsonl',
                               stdout=data, timeout=10)
                    raw = (work / 'measurements').read_bytes()
                    if raw:
                        monitor.validate(raw, job)
                require(raw, 'MINI measurements NOT RUN')
                require(not gate_failed, 'Acceptance incomplete')
                for name in sorted(rules.FILES):
                    with (output / name).open('xb') as data:
                        remote(cd + f'python.exe -c "import sys,pathlib; sys.stdout.buffer.write(pathlib.Path(\'verified/{name}\').read_bytes())"', stdout=data)
            finally:
                try:
                    remote(f'rmdir /s /q {dest} && if exist {dest} exit /b 1', timeout=120)
                except sp.TimeoutExpired as error:
                    raise RuntimeError(f'MINI cleanup timed out after 120s ({dest})') from error
            rules.inspect_pair(output, ident, json.loads((old / 'manifest.json').read_bytes()))
            require(preflight() == (version, old, commit, patches), 'Inputs changed during release')
            require(not monitor.errors, 'Acceptance incomplete')
            if not publish:
                monitor.status('DONE MINI acceptance')
                return
            # Both moves are on the distribution filesystem. Keep old releases immutable.
            output.rename(DIST / version)
            pointer = work / 'latest'
            pointer.symlink_to(version, target_is_directory=True)
            pointer.replace(DIST / 'latest')
            monitor.status(f'RELEASE READY {version} {commit}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest='command', required=True)
    commands.add_parser('message').add_argument('file', type=Path)
    commands.add_parser('install', help='Enable the commit message hook in this checkout')
    commands.add_parser('history', help='Audit every message reachable from HEAD')
    commands.add_parser('upstream', help='Check upstream patches and build recipes')
    record = commands.add_parser('record-upstream', help='Record an explicit verbal exception after discussion')
    record.add_argument('path', type=Path)
    record.add_argument('expected', help='Exact path-bound patch ID from the upstream check')
    record.add_argument('--discussion', required=True)
    record.add_argument('--verbal-approval', required=True)
    commands.add_parser('test', help='Run full acceptance without publishing')
    commands.add_parser('check', help='Check local release inputs without contacting MINI')
    commands.add_parser('build', help='Build and verify on MINI, then update dist/latest')
    args = parser.parse_args()
    if args.command != 'message':
        os.chdir(ROOT)
    if args.command == 'message':
        msg = sp.check_output(['git', 'stripspace', '--strip-comments'], input=args.file.read_bytes())
        require(english(msg.decode()), 'Write the commit subject and body in English')
        upstream.staged()
        if git('diff', '--cached', '--name-only', '--', 'VERSION').strip():
            rules.version(git('show', ':VERSION').decode('ascii').removesuffix('\n'))
    elif args.command == 'record-upstream':
        upstream.record(args.path, args.expected, args.discussion, args.verbal_approval)
    elif args.command == 'upstream':
        upstream.tree(ROOT, upstream.approvals())
    elif args.command == 'history':
        history()
    elif args.command == 'install':
        existing = sp.run(['git', 'config', '--get', 'core.hooksPath'], capture_output=True, check=False)
        require(existing.stdout.strip() in (b'', b'.githooks'), 'A different hooks path is active')
        sp.run(['git', 'config', '--local', 'core.hooksPath', '.githooks'], check=True)
    else:
        sys.path.insert(0, str(ROOT / 'tests'))
        from run import main as run_tests
        options = ['--local'] if args.command == 'check' else []
        if run_tests(options, publish=args.command == 'build'):
            raise SystemExit(1)
        if args.command == 'check':
            try:
                preflight()
            except Exception as error:
                from packages.acceptance_run import summary
                raise SystemExit('ERROR Preflight ' + summary(error)) from None


if __name__ == '__main__':
    try:
        main()
    except (OSError, ValueError, sp.SubprocessError) as error:
        from packages.acceptance_run import summary
        sys.exit('BLOCKED ' + summary(error))
