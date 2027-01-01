"""Test noncanonical POSIX control characters on a disposable ConPTY."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

from pathlib import Path
import sys
from tempfile import TemporaryDirectory

sys.path.insert(0, str(Path(__file__).resolve().parent))
from interrupt import Terminal
from offline import wait_for_pool
from tmux import finish


CHECK = r"""import os
import termios as tty

fd = os.open('/dev/tty', os.O_RDWR)
original = tty.tcgetattr(fd)
try:
    mode = tty.tcgetattr(fd)
    mode[0] = mode[1] = 0
    mode[3] = tty.ISIG | tty.NOFLSH
    cc = mode[6]
    cc[tty.VMIN], cc[tty.VTIME] = 1, 0
    cc[tty.VQUIT] = cc[tty.VSUSP] = b'\xff'
    cc[tty.VINTR], cc[tty.VEOF] = b'A', b'\x01'
    tty.tcsetattr(fd, tty.TCSADRAIN, mode)
    current = tty.tcgetattr(0)
    assert current[3] == mode[3]
    for i in (tty.VINTR, tty.VEOF, tty.VQUIT, tty.VSUSP):
        assert current[6][i] == cc[i], (i, current[6][i], cc[i])
    # Unsupported changes must leave the last successful mode intact.
    bad = tty.tcgetattr(fd)
    bad[6][tty.VERASE] = b'x'
    try:
        tty.tcsetattr(fd, tty.TCSADRAIN, bad)
    except tty.error:
        pass
    else:
        raise AssertionError('unexpected erase character support')
    assert tty.tcgetattr(fd) == current
    print('CTRL-READY', flush=True)
    try:
        os.read(0, 1)
    except KeyboardInterrupt:
        pass
    else:
        raise AssertionError('missing SIGINT')
    assert os.read(fd, 1) == b'Z'
    cc[tty.VINTR] = b'\xff'
    tty.tcsetattr(fd, tty.TCSADRAIN, mode)
    print('RAW-READY', flush=True)
    assert os.read(0, 1) == b'\x03'
finally:
    tty.tcsetattr(fd, tty.TCSADRAIN, original)
    os.close(fd)
assert tty.tcgetattr(0) == original
print('CONTROLS-PASS')
"""


def exercise(root):
    with TemporaryDirectory(dir=root / 'tmp', prefix='modes ') as folder:
        cwd = Path(folder)
        (cwd / 'modes.py').write_bytes(CHECK.encode())
        try:
            for shell in ('fish', 'bash'):
                t = Terminal(root, cwd, shell)
                with t.stack:
                    t.send('python3 -B modes.py')
                    t.until(b'CTRL-READY')
                    t.write(b'AZ')
                    t.until(b'RAW-READY')
                    t.write(b'\x03')
                    t.until(b'CONTROLS-PASS')
                    t.until(t.prompt)
                    finish(t)
        finally:
            wait_for_pool(root)


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve(strict=True)
    if not __debug__ or root.parent != Path.cwd() / 'build' or not root.name.startswith('pooltest-'):
        raise SystemExit('Use a disposable installation')
    exercise(root)
