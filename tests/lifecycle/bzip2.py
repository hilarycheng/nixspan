"""Test bzip2 pipes, lossless file conversion, aliases and block recovery."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

import bz2
import os
from pathlib import Path
import subprocess
import sys
import tempfile


def exercise(root, shell, cwd):
    env = {k: v for k, v in os.environ.items()
           if k.upper() in ('SYSTEMROOT', 'WINDIR', 'SYSTEMDRIVE', 'USERNAME', 'COMSPEC')}
    env.update(PATH='/bin', TERM='xterm-256color', TEMP=str(cwd), TMP=str(cwd))
    args = [root / 'bin' / (shell + '.exe')]
    if shell == 'fish':
        args.extend(['-N', '-P'])

    def run(cmd, payload=b'', code=0):
        p = subprocess.run([*args, '-c', cmd], cwd=cwd, env=env, input=payload,
                           timeout=30, capture_output=True, creationflags=subprocess.CREATE_NO_WINDOW)
        assert p.returncode == code, (shell, cmd, p.returncode, p.stderr[:350])
        return p.stdout

    data = bytes(range(256)) * 1111 + b'\x00\r\n\x1a\xff'
    encoded = run('bzip2 -c', data)
    assert bz2.decompress(encoded) == data
    assert run('bunzip2 -c', encoded) == data
    assert run('bzip2 -c | bzcat', data) == data
    run('bzip2 -t', encoded[:-12], 2)
    file = cwd / 'original file'
    file.write_bytes(data)
    run("bzip2 -k 'original file'")
    saved = cwd / 'original file.bz2'
    assert file.read_bytes() == data and bz2.decompress(saved.read_bytes()) == data
    assert run("bzcat 'original file.bz2'") == data
    file.unlink()
    run("bunzip2 'original file.bz2'")
    assert file.read_bytes() == data and not saved.exists()
    (cwd / 'blocks.bz2').write_bytes(encoded)
    run('bzip2recover blocks.bz2')
    assert bz2.decompress((cwd / 'rec00001blocks.bz2').read_bytes()) == data


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve(strict=True)
    if not __debug__ or root.parent != Path.cwd() / 'build' or not root.name.startswith('pooltest-'):
        sys.exit('Use an isolated test installation')
    for shell in ('fish', 'bash'):
        with tempfile.TemporaryDirectory(dir=root / 'tmp') as folder:
            exercise(root, shell, Path(folder))
