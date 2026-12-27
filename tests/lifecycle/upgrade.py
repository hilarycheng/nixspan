"""Exercise a signed package update between two releases with the same base."""
from contextlib import contextmanager
from hashlib import file_digest
import json
from pathlib import Path
import subprocess
import sys
import tarfile
from tempfile import TemporaryDirectory
import time
from zipfile import ZipFile

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parents[1] / 'tools/packages'))
from preinstall import installation, verify
from release import checksum
from interrupt import env_for, in_use
from offline import run
from pair import verify as verify_pair
from store import safe_target
from vi import project_mount


def checked_release(folder, name):
    if folder.parent != (Path.cwd() / 'build') or not folder.name.startswith('releases-'):
        raise ValueError(folder)
    sums = dict(line.split()[::-1] for line in (folder / 'SHA256SUMS').read_text().splitlines())
    for target in (name, 'manifest.json'):
        if checksum(folder / target) != sums[target]:
            raise ValueError(folder / target)
    return folder / name, json.loads((folder / 'manifest.json').read_bytes())


def stage(root, newer, manifest):
    # Replace the entire repo using only files from the new Base ZIP.
    old = root / 'repo'
    live = root / 'var/lib/pacman/sync/nixspan.db'
    proof = 'proofs/' + checksum(live) + '.sig'
    with TemporaryDirectory(dir=root.parent, prefix='repo-') as work:
        prepared = Path(work) / 'nixspan/repo'
        with ZipFile(newer) as archive:
            for item in archive.infolist():
                if item.filename.startswith('nixspan/repo/') and not item.is_dir():
                    safe_target('usr/' + item.filename)
                    archive.extract(item, work)
        if checksum(prepared / 'nixspan.db') != manifest['database_sha256']:
            raise ValueError('Unexpected sync database')
        assert (prepared / proof).read_bytes() == (old / proof).read_bytes()
        wanted = {pkg['SHA256SUM'] for pkg in manifest['packages'].values()}
        wanted.update((checksum(live), manifest['database_sha256']))
        assert {p.name for p in (prepared / 'proofs').iterdir()} == {h + '.sig' for h in wanted}
        old.rename(Path(work) / 'previous')
        prepared.rename(old)


@contextmanager
def launch(root, shell, command):
    flags = ['-N', '-P'] if shell == 'fish' else []
    with subprocess.Popen([root / 'bin' / (shell + '.exe'), *flags, '-c', command], cwd=root / 'home',
                          env=env_for(root, root / 'tmp'), stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                          stderr=subprocess.PIPE, creationflags=subprocess.CREATE_NO_WINDOW) as process:
        try:
            yield process
        finally:
            if process.poll() is None:
                process.kill()
                process.communicate(timeout=15)


@contextmanager
def pending(root, shell, command, ready, answer, expected=None):
    with launch(root, shell, command) as process:
        deadline = time.monotonic() + 25
        while not ready():
            if process.poll() is not None:
                raise AssertionError((command, process.returncode, process.communicate()))
            if time.monotonic() > deadline:
                raise TimeoutError(command)
            time.sleep(.05)
        try:
            yield
        finally:
            stdout, stderr = process.communicate(answer, timeout=30)
        assert process.returncode in (0, 1), (command, process.returncode, stdout[-300:], stderr[-300:])
        if expected is not None:
            assert not process.returncode and stdout.strip() == expected and not stderr, (stdout, stderr)


def refused(root, shell, text, match):
    with launch(root, shell, text) as proc:
        out, err = proc.communicate(b'', timeout=90)
        assert proc.returncode == 1 and match in out + err, (text, proc.returncode, out[-400:], err[-400:])


def installed_files(root, manifest, changed):
    total = 0
    for name in changed:
        pkg = manifest['packages'][name]
        archive = root / 'repo' / pkg['FILENAME']
        assert checksum(archive) == pkg['SHA256SUM']
        assert checksum(root / 'var/cache/pacman/pkg' / archive.name) == pkg['SHA256SUM']
        record = root / 'var/lib/pacman/local' / (name + '-' + pkg['VERSION'])
        assert (record / 'desc').is_file() and (record / 'files').is_file(), record
        with tarfile.open(archive) as files:
            for item in files:
                if item.name == '.PKGINFO' or item.isdir():
                    continue
                target = root / safe_target(item.name)
                assert item.isfile() and target.stat().st_nlink == 1, target
                with files.extractfile(item) as stream:
                    assert checksum(target) == file_digest(stream, 'sha256').hexdigest(), target
                if item.name.startswith('bin/') and item.name.endswith('.nx.dll'):
                    verify_pair(target.with_suffix('').with_suffix('.exe'), target)
                total += 1
    print('PASS', total, 'updated files match the signed archives', flush=True)


def exercise(root, old, new, next_base, shell):
    other = 'bash' if shell == 'fish' else 'fish'
    db_lock = root / 'var/lib/pacman/db.lck'
    live = root / 'var/lib/pacman/sync/nixspan.db'
    changed = sorted(name for name, pkg in new['packages'].items()
                     if old['packages'].get(name, {}).get('VERSION') != pkg['VERSION'])
    if not changed:
        raise ValueError('Expected at least one changed package')
    print('Updating', shell, changed, flush=True)
    verify(root, old)
    assert checksum(live) == old['database_sha256']
    (root / 'home/keep.txt').write_bytes('user settings \u9999\u6e2f'.encode())
    for name in ('home/.bashrc', 'home/.config/fish/functions/hostname.fish'):
        with (root / name).open('ab') as profile:
            profile.write(b'\n# Private settings\n')
    keep = ('etc/fstab', 'etc/nixspan.conf', 'etc/pacman.conf', 'etc/pacman.d/repository.pub',
            'home/.bashrc', 'home/.config/fish/functions/hostname.fish', 'home/keep.txt')
    original = {name: checksum(root / name) for name in keep}
    stage(root, next_base, new)
    source = root / 'repo/nixspan.db'
    for path in (root / 'repo/proofs' / (old['database_sha256'] + '.sig'), source):
        saved = path.read_bytes()
        try:
            path.write_bytes(saved[:-1])
            refused(root, shell, 'pacman -Sy', b'unable to authenticate nixspan.db')
            assert checksum(live) == old['database_sha256'] and not db_lock.exists()
            assert not list(root.rglob('.nixspan-*'))
        finally:
            path.write_bytes(saved)
    print('PASS', shell, 'truncated old signature and new database rejected', flush=True)
    run(root, 'pacman -Sy', b'Synchronizing', shell=shell)
    assert checksum(live) == new['database_sha256']
    # The first transaction waits for confirmation. The second must leave
    # its lock intact. Decline the first update and verify the old version.
    with pending(root, shell, 'pacman -Su', db_lock.exists, b'n\n'):
        refused(root, other, 'pacman -Su --noconfirm', b'lock')
        assert db_lock.exists()
    assert not db_lock.exists()
    verify(root, old)
    print('PASS', shell, 'concurrent transaction refused and cancelled update preserved old versions', flush=True)
    dll = root / 'bin/rev.nx.dll'
    before = checksum(dll)
    run(root, 'pacman -Qo /bin/rev.nx.dll', b'owned by util-linux', shell=shell)
    with pending(root, other, 'rev', lambda: in_use(dll), b'abc\n', b'cba'):
        refused(root, shell, 'pacman -S --noconfirm util-linux', b'cannot replace')
    assert checksum(dll) == before and not db_lock.exists()
    verify_pair(root / 'bin/rev.exe', dll)
    verify(root, old)
    print('PASS', shell, 'active DLL blocked replacement without disturbing its caller', flush=True)
    run(root, 'pacman -Syu --noconfirm', b'upgrading', shell=shell, timeout=300)
    verify(root, new)
    installed_files(root, new, changed)
    run(root, 'pacman -Syu --noconfirm', b'nothing to do', shell=other)
    run(root, 'pacman -Qo /bin/rev.nx.dll', b'owned by util-linux', shell=other)
    run(root, 'echo abc | rev', b'cba', shell=shell)
    run(root, 'pacman -Qo /usr/share/man/man7/nixspan.7', b'owned by nixspan-man-pages', shell=shell)
    run(root, 'mandb -q', shell=shell, timeout=300)
    run(root, 'man -w 7 nixspan', b'/usr/share/man/man7/nixspan.7', shell=other)
    assert run(root, 'cat /projects/unchanged', shell=other) == b'project data'
    assert (root / 'var/log/pacman.log').stat().st_size
    assert original == {name: checksum(root / name) for name in keep}
    assert not db_lock.exists() and not list(root.rglob('.nixspan-*'))
    print('PASS', shell, 'package ownership, repeat update, profiles, mounts and locks', flush=True)


def check(previous, current, shells):
    source, old = checked_release(previous, 'nixspan-full-windows-x64.zip')
    next_base, new = checked_release(current, 'nixspan-windows-x64.zip')
    for key in ('architecture', 'runtime', 'sdk_abi', 'public_key_sha256'):
        assert old[key] == new[key], key
    assert old['base'] == new['base'], 'A new base requires a fresh installation'
    for name, info in old['packages'].items():
        current_info = new['packages'][name]
        if current_info['VERSION'] == info['VERSION']:
            assert current_info['SHA256SUM'] == info['SHA256SUM'], name
    for shell in shells:
        with TemporaryDirectory(dir='build') as tmp, ZipFile(source) as archive, installation(archive, Path(tmp)) as root:
            assert (root / 'manifest.json').read_bytes() == (previous / 'manifest.json').read_bytes()
            assert checksum(root / 'etc/pacman.d/repository.pub') == old['public_key_sha256']
            before = (root / 'etc/fstab').read_bytes()
            with project_mount(root) as project:
                (project / 'unchanged').write_bytes(b'project data')
                exercise(root, old, new, next_base, shell)
                assert (project / 'unchanged').read_bytes() == b'project data'
            assert (root / 'etc/fstab').read_bytes() == before


if __name__ == '__main__':
    if not __debug__ or len(sys.argv) < 3 or not set(sys.argv[3:]) <= {'fish', 'bash'}:
        sys.exit('Use previous and current build/releases-* directories')
    check(Path(sys.argv[1]).resolve(strict=True), Path(sys.argv[2]).resolve(strict=True), sys.argv[3:] or ('fish', 'bash'))
