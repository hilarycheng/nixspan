"""Round-trip binary pipes through the installed Windows clients and their DLLs."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

import lzma
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time


def exercise(root, cwd, shell):
    env = {k: v for k, v in os.environ.items()
           if k.upper() in ('SYSTEMROOT', 'WINDIR', 'SYSTEMDRIVE', 'USERNAME', 'COMSPEC')}
    env.update(PATH='/bin', TERM='xterm-256color', TEMP=str(cwd), TMP=str(cwd))
    args = [root / 'bin' / (shell + '.exe')]
    if shell == 'fish':
        args.extend(['-N', '-P'])

    def run(command, payload=b'', reject=False):
        p = subprocess.run([*args, '-c', command], cwd=cwd, env=env,
                           input=payload, capture_output=True, timeout=30)
        if (p.returncode == 0) == reject:
            raise AssertionError((shell, command, p.returncode, p.stderr[:250]))
        return p.stdout

    data = bytes(range(256)) * 2048 + b'\0\r\n\x1a\xff'
    for compressor, decoder in [('xz -c', 'xz -dc'), ('brotli -c', 'brotli -dc'),
                                ('zstd -q -c', 'zstd -q -dc')]:
        encoded = run(compressor, data)
        assert encoded != data and run(decoder, encoded) == data
        assert run(compressor + ' | ' + decoder, data) == data
        run(decoder, encoded[:len(encoded)//2], True)
        original = cwd / 'binary source'
        original.write_bytes(data)
        archive = cwd / 'encoded data'
        archive.write_bytes(run(compressor + " 'binary source'"))
        assert run(decoder + " 'encoded data'") == data
        assert original.read_bytes() == data
        if compressor.startswith('xz'):
            assert lzma.decompress(encoded) == data
            assert run('xzdec', encoded) == data
            assert run('unxz -c', encoded) == data
            assert run("xzcat 'encoded data'") == data
            assert run('lzmadec', lzma.compress(data, format=lzma.FORMAT_ALONE)) == data
            assert b'XZ Utils' in run('lzmainfo --version')
        if compressor.startswith('zstd'):
            assert run('unzstd -c', encoded) == data
            assert run('zstdcat', encoded) == data
    assert run("awk '{print $2}'", b'one two\n').strip() == b'two'


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve(strict=True)
    if not __debug__ or root.parent != Path.cwd() / 'build' or not root.name.startswith('pooltest-'):
        raise SystemExit('Expected an isolated test prefix')
    with tempfile.TemporaryDirectory(dir=root / 'tmp') as folder:
        try:
            for shell in ('fish', 'bash'):
                exercise(root, Path(folder), shell)
        finally:
            for _ in range(80):
                result = subprocess.run([root / 'bin/nxpool.exe', 'status'], cwd=root / 'tmp',
                                        input=b'', capture_output=True, timeout=5)
                if result.returncode == 125:
                    break
                time.sleep(.1)
            else:
                raise AssertionError('Compression pool did not shut down')
