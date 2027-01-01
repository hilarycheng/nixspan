"""Drive the real editor and its shells through ConPTY on Windows."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

from pathlib import Path
import sys
import tempfile
import time

sys.path.insert(0, str(Path(__file__).resolve().parent))
from interrupt import K, Terminal


def exercise(root, shell):
    with tempfile.TemporaryDirectory(dir=root / 'tmp', prefix='nano ') as folder:
        here = Path(folder)
        path = here / 'text file'
        path.write_bytes('First line\n\u9999\u6e2f target\n'.encode())
        term = Terminal(root, here, shell)
        with term.stack:
            version = term.run('nano --version')
            assert b'GNU nano, version 9.3' in version, version[-350:]
            term.send("LC_ALL=C.UTF-8 nano -w 'text file'")
            term.until(b'First line')
            term.until(b'target')
            term.write(b'\x06')
            term.until(rb'Search')
            term.write(b'target\r')
            time.sleep(.15)
            term.write('\u4fee\u6539 '.encode())
            term.write(b'\x13')
            term.until(rb'Wrote .*line')
            term.write(b'\x18')
            term.until(term.prompt)
            term.send('echo NX_DONE $status END' if shell == 'fish' else 'echo NX_DONE $? END')
            term.until(b'NX_DONE 0 END')
            term.until(term.prompt)
            assert path.read_bytes() == 'First line\n\u9999\u6e2f \u4fee\u6539 target\n'.encode(), path.read_bytes()
            assert [p.name for p in here.iterdir()] == ['text file']
            term.interrupt('command sleep 30', b'130')
            term.send('exit 0')
            assert K.WaitForSingleObject(term.process, 6000) == 0


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve(strict=True)
    if not __debug__ or root.parent != Path.cwd() / 'build' or not root.name.startswith('pooltest-'):
        sys.exit('Use a private test installation')
    for shell in ('fish', 'bash'):
        exercise(root, shell)
