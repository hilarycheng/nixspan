"""Exercise a disposable signed Nixspan repository with the installed shells."""
from hashlib import sha256
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
from tempfile import TemporaryDirectory

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'tools/packages'))
from offline import wait_for_pool
from pair import verify
from reuse import records, verified
from store import Repository
from sign import prepare, sign

CONFIG = Path('ports/pacman/7.1.0/pacman.conf')
KEY = Path('build/signing')


def fixture(root, source, packaged):
    for sub in ('tmp', 'home', 'bin', 'etc/fish', 'ports', 'repo', 'var/lib/pacman',
                'var/log', 'var/cache/pacman/pkg', 'usr/share/libalpm/hooks', 'etc/pacman.d/hooks'):
        (root / sub).mkdir(parents=True, exist_ok=True)
    for name in ('fish.exe', 'nxpool.exe', 'nxworker.exe', 'bash.exe', 'bash-native.exe'):
        shutil.copyfile(source / 'bin' / name, root / 'bin' / name)
    for name in ('etc/fstab', 'etc/nixspan.conf', 'etc/fish/precreate.fish'):
        shutil.copyfile(source / name, root / name)
    pacman = source / 'bin' if packaged else Path('build/pacman')
    verify(pacman / 'pacman.exe', pacman / 'pacman.nx.dll')
    for name in ('pacman.exe', 'pacman.nx.dll'):
        shutil.copyfile(pacman / name, root / 'bin' / name)
    shutil.copyfile(CONFIG, root / 'etc/pacman.conf')
    if not packaged:
        return Path('build/clang/utils')

    # Use only signed inputs when the native build cache has been removed.
    repo = source / 'repo'
    record, = [item for item in records(repo, KEY) if item['NAME'] == 'util-linux']
    archive = repo / record['FILENAME']
    if verified(archive, KEY)[0] != record['SHA256SUM']:
        raise ValueError(archive)
    inputs = root / 'fixture'
    inputs.mkdir()
    with tarfile.open(archive) as files:
        for name in ('rev.exe', 'rev.nx.dll'):
            member = files.getmember('bin/' + name)
            if not member.isfile():
                raise ValueError(name)
            with files.extractfile(member) as image:
                (inputs / name).write_bytes(image.read())
    verify(inputs / 'rev.exe', inputs / 'rev.nx.dll')
    return inputs


def exercise(root, shell, images):
    env = {k: v for k, v in os.environ.items()
           if k.upper() in ('SYSTEMROOT', 'WINDIR', 'SYSTEMDRIVE', 'USERNAME', 'COMSPEC')}
    env.update(PATH='/bin', TERM='xterm-256color', TMP=str(root / 'tmp'), TEMP=str(root / 'tmp'))
    flags = ['-N', '-P'] if shell == 'fish' else []
    lock = root / 'var/lib/pacman/db.lck'
    live = root / 'var/lib/pacman/sync/nixspan.db'
    installed = root / 'bin/rev.exe'
    artifact = root / 'usr/share/trial/data'
    fstab = (root / 'etc/fstab').read_bytes()

    def check(cmd, expected=b'', fail=False):
        process = subprocess.run([root / 'bin' / (shell + '.exe'), *flags, '-c', cmd],
                                 cwd=root / 'tmp', env=env, input=b'', capture_output=True, timeout=25)
        ok = (process.returncode != 0) if fail else (process.returncode == 0 and not process.stderr)
        if not ok or expected not in process.stdout + process.stderr:
            raise AssertionError((cmd, process.returncode, process.stdout[-700:], process.stderr[-700:]))
        print('PASS', shell, 'refused' if fail else 'ran', cmd, flush=True)

    def publish(release):
        data = root / 'tmp/data'
        data.write_bytes(release.encode())
        version = '1.0-' + release
        store = Repository(root / 'repo', KEY)
        base = store.add('trial-data', version, 'Test dependency', 'MIT', {'usr/share/trial/data': data})
        target = store.add('trial', version, 'Test utility', 'GPL-2.0-or-later',
                           {'bin/rev' + ext: images / ('rev' + ext) for ext in ('.exe', '.nx.dll')},
                           ['trial-data=' + version])
        return store.database(), base, target

    db, base, package = publish('1')
    good = db.read_bytes()
    db.write_bytes(good[:-9])
    check('pacman -Sy', b'unable to authenticate', True)
    assert not live.exists()
    db.write_bytes(good)
    check('pacman -Sy', b'Synchronizing')
    assert live.read_bytes() == good
    check('pacman -Sl', b'trial 1.0-1')
    for arg in ('--config /tmp/other', '--root /tmp', '-r/tmp', '--sysroot /tmp',
                '--hookdir /tmp', '--cachedir /tmp', '-U /tmp/foreign.pkg.tar.gz', '-b/tmp'):
        check('pacman -S ' + arg, b'unsupported option', True)
    cfg = root / 'etc/pacman.conf'
    cfg.write_bytes(CONFIG.read_bytes() + b'Include = /tmp/other\n')
    check('pacman -Q', b'offline configuration', True)
    shutil.copyfile(CONFIG, cfg)
    live.write_bytes(good + b'x')
    check('pacman -S --noconfirm trial', b'unable to authenticate', True)
    live.write_bytes(good)
    blob = package.read_bytes()
    signature = root / 'repo/proofs' / (sha256(blob).hexdigest() + '.sig')
    proof = signature.read_bytes()
    with TemporaryDirectory(dir=root / 'tmp') as tmp:
        prepare(Path(tmp), CONFIG, True)
        sign(Path(tmp), package)
    check('pacman -S --noconfirm trial', b'unable to authenticate', True)
    assert not installed.exists() and not artifact.exists() and not lock.exists()
    signature.write_bytes(proof)
    for corrupt in (blob[:-8], blob[:-1] + bytes([blob[-1] ^ 1])):
        package.write_bytes(corrupt)
        check('pacman -S --noconfirm trial', b'unable to authenticate', True)
        assert not installed.exists() and not artifact.exists() and not lock.exists()
    package.write_bytes(blob)
    lock.write_bytes(b'held')
    check('pacman -S --noconfirm trial', b'lock', True)
    assert lock.read_bytes() == b'held' and not installed.exists()
    lock.unlink()
    for conflict in (installed, root / 'bin/rev.nx.dll'):
        conflict.write_bytes(b'pre-existing')
        check('pacman -S --noconfirm trial', b'exists', True)
        assert conflict.read_bytes() == b'pre-existing' and not artifact.exists()
        conflict.unlink()
    check('pacman -S --noconfirm trial', b'installing trial')
    assert artifact.read_bytes() == b'1' and not lock.exists()
    check('pacman -Q', b'trial-data 1.0-1')
    check('pacman -Qo /bin/rev.exe', b'owned by trial 1.0-1')
    check('pacman -Qo /bin/rev.nx.dll', b'owned by trial 1.0-1')
    check('echo abc | rev', b'cba')
    check('pacman -R --noconfirm trial-data', b'dependency', True)
    db, _, package = publish('2')
    db.write_bytes(db.read_bytes()[:-7])
    check('pacman -Syu --noconfirm', b'unable to authenticate', True)
    assert live.read_bytes() == good and artifact.read_bytes() == b'1'
    db, _, package = publish('2')
    # A reader that denies delete sharing must block the whole upgrade.
    # In particular, the dependency must not be replaced first.
    wait_for_pool(root)
    with (root / 'bin/rev.nx.dll').open('rb') as reader:
        original = reader.read()
        check('pacman -Syu --noconfirm', b'rev.nx.dll', True)
        assert artifact.read_bytes() == b'1' and not lock.exists()
        assert (root / 'bin/rev.nx.dll').read_bytes() == original
        check('pacman -Q trial', b'trial 1.0-1')
        check('echo abc | rev', b'cba')
    # The one-shot shell can exit before its session releases the image.
    # Test recovery after both the reader and that session have closed.
    wait_for_pool(root)
    check('pacman -Syu --noconfirm', b'upgrading trial')
    assert artifact.read_bytes() == b'2'
    check('pacman -Q trial', b'trial 1.0-2')
    check('echo cba | rev', b'abc')
    wait_for_pool(root)
    check('pacman -R --noconfirm trial trial-data', b'removing trial')
    assert not any(p.exists() for p in (installed, root / 'bin/rev.nx.dll', artifact, lock))
    assert (root / 'etc/fstab').read_bytes() == fstab and not list(root.rglob('.nixspan-*'))
    print('PASS', shell, 'signed transactions and recovery')


if __name__ == '__main__':
    if not __debug__ or len(sys.argv) < 2 or sys.argv[2:] not in ([], ['--packaged']):
        sys.exit('Use a test prefix and optionally --packaged with assertions enabled')
    for name in ('fish', 'bash'):
        with TemporaryDirectory(prefix='pooltest-pm-', dir='build') as folder:
            target = Path(folder).resolve()
            images = fixture(target, Path(sys.argv[1]), '--packaged' in sys.argv[2:])
            try:
                exercise(target, name, images)
            finally:
                wait_for_pool(target)
