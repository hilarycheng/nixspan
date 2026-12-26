"""Exercise cold session startup with the real client, server and worker."""
from pathlib import Path
import shutil
import sys
from tempfile import TemporaryDirectory
import time

sys.path.insert(0, str(Path(__file__).resolve().parent))
from offline import run, wait_for_pool


def check(shell, launcher):
    clang = Path('build/clang')
    with TemporaryDirectory(dir='build', prefix='pooltest-start ') as tmp:
        root = Path(tmp).resolve()
        for directory in ('bin', 'etc', 'home', 'tmp'):
            (root / directory).mkdir()
        (root / 'etc/nixspan.conf').write_bytes(b'[user]\nhome = /home\n')
        (root / 'etc/fstab').touch()
        for name in ('nxpool.exe', 'nxworker.exe'):
            shutil.copyfile(clang / 'pool' / name, root / 'bin' / name)
        shutil.copyfile(clang / 'slow-start/utility-shells' / launcher, root / f'bin/{shell}.exe')
        if shell == 'bash':
            shutil.copyfile('build/bash/bash.exe', root / 'bin/bash-native.exe')
        start = time.monotonic()
        try:
            run(root, 'echo ready', b'ready', shell=shell, timeout=30)
            elapsed = time.monotonic() - start
            assert elapsed >= 5.2, (shell, elapsed)
            print('PASS', shell, 'cold startup', round(elapsed, 3), flush=True)
        finally:
            wait_for_pool(root)


if __name__ == '__main__':
    check('fish', 'fish-pool.exe')
    check('bash', 'bash.exe')
