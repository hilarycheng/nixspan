"""Exercise cold session startup with the real client, server and worker."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

from pathlib import Path
import shutil
import sys
from tempfile import TemporaryDirectory
import time

sys.path.insert(0, str(Path(__file__).resolve().parent))
from offline import run, wait_for_pool


def check(shell):
    clang = Path('build/clang')
    with TemporaryDirectory(dir='build', prefix='pooltest-start ') as tmp:
        root = Path(tmp).resolve()
        for directory in ('bin', 'etc', 'home', 'tmp'):
            (root / directory).mkdir()
        (root / 'etc/nixspan.conf').write_bytes(b'[user]\nhome = /home\n')
        (root / 'etc/fstab').touch()
        for name in ('nxpool.exe', 'nxworker.exe'):
            shutil.copyfile(clang / 'pool' / name, root / 'bin' / name)
        for suffix in ('.exe', '.nx.dll'):
            name = shell + suffix
            shutil.copyfile(clang / 'slow-start/utility-shells' / name, root / 'bin' / name)
        start = time.monotonic()
        try:
            run(root, 'echo ready', b'ready', shell=shell, timeout=30)
            elapsed = time.monotonic() - start
            assert elapsed >= 5.2, (shell, elapsed)
        finally:
            wait_for_pool(root)


if __name__ == '__main__':
    check('fish')
    check('bash')
