"""Unpack the Windows distribution and test the installed packages in place."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

from functools import partial
import hashlib
from http.server import HTTPServer, SimpleHTTPRequestHandler
import json
import os
import shutil
from pathlib import Path
import subprocess
import sys
import tempfile
from threading import Thread
import zipfile

from acceptance import attempt, child


def checksum(file):
    with file.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def extract(folder, destination):
    expected = {'manifest.json', 'nixspan-windows-x64.zip', 'nixspan-bootstrap-packages.zip'}
    checks = (folder / 'SHA256SUMS').read_text().splitlines()
    # Releases before 074 listed only the base ZIP and its two companion files.
    if any(line.endswith('  nixspan-full-windows-x64.zip') for line in checks):
        expected.add('nixspan-full-windows-x64.zip')
    for line in checks:
        digest, name = line.split('  ')
        expected.remove(name)
        assert checksum(folder / name) == digest, name
    assert not expected
    with zipfile.ZipFile(folder / 'nixspan-windows-x64.zip') as archive:
        seen = set()
        for item in archive.infolist():
            name = item.filename.rstrip('/')
            assert name.lower() not in seen and name.startswith('nixspan/')
            seen.add(name.lower())
            assert not any(part in ('', '.', '..') for part in name.split('/'))
            assert '\\' not in name and ':' not in name
            assert not name.lower().endswith(('repository.pem', '.obj', '.lib', '.pdb'))
            assert (item.external_attr >> 28) != 0xa
        archive.extractall(destination)
    prefix = destination / 'nixspan'
    assert (prefix / 'manifest.json').read_bytes() == (folder / 'manifest.json').read_bytes()
    report = json.loads((prefix / 'manifest.json').read_bytes())
    assert checksum(prefix / 'etc/pacman.d/repository.pub') == report['public_key_sha256']
    assert checksum(prefix / 'repo/nixspan.db') == report['database_sha256']
    for item in report['packages'].values():
        assert checksum(prefix / 'repo' / item['FILENAME']) == item['SHA256SUM']
    return prefix


def clients(root):
    env = {k: v for k, v in os.environ.items()
           if k.upper() in ('SYSTEMROOT', 'WINDIR', 'SYSTEMDRIVE', 'USERNAME', 'COMSPEC')}
    env.update(PATH='/bin', LANG='C.UTF-8', TERM='xterm-256color', GIT_CONFIG_NOSYSTEM='1',
               GIT_TERMINAL_PROMPT='0', GIT_CONFIG_COUNT='0')
    for shell in ('fish', 'bash'):
        args = [root / 'bin' / (shell + '.exe')]
        if shell == 'fish':
            args += ['-N', '-P']
        with tempfile.TemporaryDirectory(dir=root / 'tmp', prefix='repo ') as folder:
            env.update(TEMP=folder, TMP=folder)

            def check(command, match=b''):
                p = subprocess.run([*args, '-c', command], input=b'', cwd=folder, capture_output=True,
                                   timeout=30, env=env, creationflags=subprocess.CREATE_NO_WINDOW)
                assert not p.returncode and match in p.stdout + p.stderr, (
                    shell, command, p.returncode, p.stdout[:240], p.stderr[:240])

            check('ssh -V', b'10.6p2')
            check('ssh -G -F /dev/null -o ConnectTimeout=3 localhost', b'connecttimeout 3')
            check('ssh -G -T -F /dev/null localhost', b'compression no')
            check('ssh -G -T -o Compression=yes -F /dev/null localhost', b'compression yes')
            check("ssh-keygen -q -t ed25519 -N '' -f ./testkey")
            check('ssh-keygen -lf ./testkey.pub', b'ED25519')
            check('git --version', b'2.56.1')
            check('git init -q -b main')
            file = Path(folder, 'test.txt')
            file.write_bytes(b'trial\n')
            check('git add test.txt')
            check('git -c user.name=Tester -c user.email=nixspan@example.invalid commit -m test')
            check('git symbolic-ref --short HEAD', b'main')
            check('git rev-parse --git-dir', b'.git')
            # Git's libcurl asks for normal socket readiness together with POLLPRI.
            check('git update-server-info')
            handler = partial(SimpleHTTPRequestHandler, directory=Path(folder) / '.git')
            with HTTPServer(('127.0.0.1', 0), handler) as server:
                thread = Thread(target=server.serve_forever, daemon=True)
                thread.start()
                try:
                    check(f'git ls-remote --refs http://127.0.0.1:{server.server_port}/', b'refs/heads/main')
                finally:
                    server.shutdown()
                    thread.join()
            file.write_bytes(b'two\n')
            check('git status --porcelain', b' M test.txt')
            check('git diff -- test.txt', b'+two')


def verify(root):
    errors = []

    def run(name, *args):
        path = Path(__file__).with_name(name + '.py')
        attempt(errors, 'Runtime ' + ' '.join((name, *args)), child, path, root, *args)
    profiling = os.environ.get('NIXSPAN_ACCEPTANCE') == '1'
    if profiling:
        # Preserve a clean home before the offline test creates a repository.
        for name in ('home', 'tmp'):
            shutil.copytree(root / name, Path('build/newinstall', name))
    run('offline')
    # The bootstrap ZIP lacks Git and Oh My Fish until offline installs nixspan-tools.
    if profiling and not errors:
        for name in ('bin', 'usr', 'etc', 'ports'):
            shutil.copytree(root / name, Path('build/newinstall', name))
    attempt(errors, 'Runtime Git clients', clients, root)
    run('git_https')
    run('git_gc')
    run('fish_input')
    if os.environ.get('NIXSPAN_ACCEPTANCE') == '1':
        os.environ['NX_PERF_FILE'] = str(Path('build/acceptance.jsonl').resolve())
        try:
            attempt(errors, 'Runtime prompt render', child, Path(__file__).with_name('prompt_render.py'),
                    root, '--startup', '--git-times', timeout=1800)
        finally:
            os.environ.pop('NX_PERF_FILE')
    peer = Path(__file__).resolve().parents[2] / 'ports/openssh/10.6p2/verify.py'
    attempt(errors, 'Runtime OpenSSH', child, peer, root)
    run('leases', '--rounds', '99')
    run('coreutils')
    run('neovim')
    run('vi')
    run('editor_mounts')
    run('editor_paths')
    run('groff')
    run('omf')
    for phase in range(1, 7):
        run('utils', str(phase))
    for name in ('clients', 'console_tools', 'compression', 'pngcrush', 'bzip2', 'pkgconf', 'make', 'bc',
                 'gawk', 'nano', 'jq', 'rsync', 'completion', 'zsh', 'tmux', 'interrupt'):
        run(name)
    report = json.loads((root / 'manifest.json').read_bytes())
    actual = {item.relative_to(root).as_posix().lower()
              for item in root.rglob('*')
              if item.suffix.lower() in ('.exe', '.dll')}
    assert actual == set(report['executables']), actual ^ set(report['executables'])
    if errors:
        raise ExceptionGroup('Runtime checks failed', errors)


if __name__ == '__main__':
    directory = Path(sys.argv[1]).resolve(strict=True)
    if not __debug__ or directory.parent != Path.cwd() / 'build' or not directory.name.startswith('releases'):
        sys.exit('Use a completed release under build/releases* with assertions enabled')
    with tempfile.TemporaryDirectory(dir='build') as scratch, \
            tempfile.TemporaryDirectory(dir='build', prefix='pooltest-zip ') as temp:
        # Move the unpacked directory, including its empty directories.
        source = extract(directory, Path(scratch))
        for item in source.iterdir():
            item.rename(Path(temp, item.name))
        verify(Path(temp).resolve())
