"""Verify Native rsync in a disposable Nixspan prefix under both shells."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

import os
from pathlib import Path
import subprocess
import sys
import tempfile


def run(root, here, shell, command, code=0, contains=b''):
    env = {k: v for k, v in os.environ.items() if k.upper() in
           ('SYSTEMROOT', 'WINDIR', 'SYSTEMDRIVE', 'USERNAME', 'COMSPEC')}
    env.update(PATH='/bin', LANG='C.UTF-8', TERM='xterm-256color', TEMP=str(here), TMP=str(here))
    args = [root / 'bin' / (shell + '.exe')]
    if shell == 'fish':
        args.extend(['-N', '-P'])
    proc = subprocess.run([*args, '-c', command], cwd=here, env=env, input=b'', timeout=36,
                          capture_output=True, creationflags=subprocess.CREATE_NO_WINDOW)
    assert proc.returncode == code and contains in proc.stdout + proc.stderr, (
        shell, command, proc.returncode, proc.stdout[:380], proc.stderr[:600])
    return proc.stdout


def exercise(root, shell):
    with tempfile.TemporaryDirectory(dir=root / 'tmp', prefix='sync ') as folder:
        here = Path(folder)
        src, dst = here / 'source tree', here / 'dest tree'
        sub = 'nested \u8cc7\u6599'
        (src / sub).mkdir(parents=True)
        (src / 'empty').mkdir()
        (src / 'hello').write_bytes(b'nixspan\n')
        (src / 'skip.tmp').write_bytes(b'excluded')
        (src / sub / 'data').write_bytes(bytes(range(256)) * 4097)
        (src / '.hidden').touch()
        dst.mkdir()
        run(root, here, shell, 'rsync --version', contains=b'version 3.5.2')
        run(root, here, shell, "rsync 'source tree/hello' 'dest tree/'")
        assert (dst / 'hello').read_bytes() == b'nixspan\n'
        sync = "rsync -ai --delete --exclude='*.tmp' 'source tree/' 'dest tree/'"
        (dst / 'stale').write_bytes(b'stale')
        run(root, here, shell, sync + ' --dry-run', contains=b'stale')
        assert (dst / 'stale').exists() and not (dst / sub).exists()
        run(root, here, shell, sync, contains=b'stale')
        assert not (dst / 'stale').exists() and not (dst / 'skip.tmp').exists()
        assert (dst / 'empty').is_dir() and (dst / '.hidden').read_bytes() == b''
        assert (dst / sub / 'data').read_bytes() == (src / sub / 'data').read_bytes()
        assert (dst / 'hello').stat().st_mtime_ns // 10**9 == (src / 'hello').stat().st_mtime_ns // 10**9
        assert not run(root, here, shell, sync).strip()
        # Change bytes while preserving size and mtime to force the checksum path.
        stamp = (src / 'hello').stat().st_mtime_ns
        (src / 'hello').write_bytes(b'updated\n')
        os.utime(src / 'hello', ns=(stamp, stamp))
        run(root, here, shell, sync + ' --checksum --no-whole-file --compress', contains=b'hello')
        assert (dst / 'hello').read_bytes() == b'updated\n'
        (src / sub / 'data').unlink()
        (src / sub).rmdir()
        run(root, here, shell, sync, contains=b'deleting')
        assert not (dst / sub).exists()
        run(root, here, shell, "rsync absent 'dest tree/'", 23, b'No such file')
        assert sorted(f.name for f in dst.iterdir()) == ['.hidden', 'empty', 'hello']


if __name__ == '__main__':
    prefix = Path(sys.argv[1]).resolve(strict=True)
    if not __debug__ or prefix.parent != Path.cwd() / 'build' or not prefix.name.startswith('pooltest-'):
        sys.exit('Use an isolated test installation')
    for name in ('fish', 'bash'):
        exercise(prefix, name)
