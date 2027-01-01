"""Check the offline man-db index, Native lookups and console pager."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

import gzip
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
import time

sys.path.insert(0, str(Path(__file__).resolve().parent))
from interrupt import H, K, Terminal, check, env_for, in_use
from offline import run, wait_for_pool


def missing(root, work, shell):
    options = ['-N', '-P'] if shell == 'fish' else []
    for cmd in ('man nonexisting-nixspan-page', 'man -l /tmp/not-a-manual.1', 'man -P'):
        p = subprocess.run([root / 'bin' / (shell + '.exe'), *options, '-c', cmd],
                           cwd=work, input=b'', env=env_for(root, work), capture_output=True,
                           creationflags=subprocess.CREATE_NO_WINDOW, timeout=20)
        assert p.returncode and p.stderr, (cmd, p.returncode, p.stdout[:180], p.stderr)


def check_index(root, work, shell):
    index = root / 'var/cache/man/index.db'
    assert index.is_file() and index.stat().st_size
    before = index.read_bytes()
    old_id = index.stat().st_ino
    page = root / 'usr/share/man/man1/nxindexprobe.1'
    with page.open('xb') as data:
        data.write(b'.TH NXINDEXPROBE 1\n.SH NAME\nnxindexprobe \\- an index probe\n')
    exe = root / 'bin' / (shell + '.exe')
    options = ['-N', '-P'] if shell == 'fish' else []

    def invoke(cmd):
        return subprocess.run([exe, *options, '-c', cmd], input=b'', capture_output=True,
                              cwd=work, env=env_for(root, work), timeout=240,
                              creationflags=subprocess.CREATE_NO_WINDOW)
    try:
        # An external reader can withhold FILE_SHARE_DELETE. It must still
        # see the original file even if upstream returns success on error.
        handle = K.CreateFileW(str(index), 0x80000000, 3, None, 3, 0, None)
        check(handle != H(-1).value)
        try:
            denied = invoke('mandb -qc')
            assert b"can't rename" in denied.stderr, (denied.returncode, denied.stderr)
            assert index.stat().st_ino == old_id and index.read_bytes() == before
        finally:
            check(K.CloseHandle(H(handle)))
        run(root, 'mandb -qc', shell=shell, timeout=240)
        assert index.stat().st_ino != old_id and index.read_bytes() != before
        run(root, 'whatis nxindexprobe', b'an index probe', shell=shell)
    finally:
        page.unlink()
    run(root, 'mandb -q', shell=shell, timeout=240)
    gone = invoke('whatis nxindexprobe')
    assert gone.returncode == 16 and not gone.stdout, (gone.returncode, gone.stdout)
    assert not [f for f in index.parent.iterdir() if f.name.isdecimal()]


def reader(root, work, shell):
    # manpath and accessdb only link the man-db gnulib archive. Check
    # their own option parsers as well as the tools linked to libpipeline.
    for name in ('man', 'man-db', 'manpath', 'accessdb', 'mandb', 'whatis', 'apropos', 'lexgrog'):
        run(root, name + ' --version', b'2.13.3', shell=shell, timeout=20)
    run(root, 'manpath', b'/usr/share/man', shell=shell)
    run(root, 'man -w 1 groff', b'/usr/share/man/man1/groff.1', shell=shell)
    run(root, 'man -w 5 manpath', b'/usr/share/man/man5/manpath.5', shell=shell)
    run(root, 'man -w 8 mandb', b'/usr/share/man/man8/mandb.8', shell=shell)
    run(root, 'man man', b'manual', shell=shell)
    run(root, 'man -P cat groff', b'front end', shell=shell)
    run(root, 'man 1 tmux', b'terminal multiplexer', shell=shell)
    run(root, 'man byobu', b'byobu', shell=shell)
    doc = work / 'test page.1'
    doc.write_bytes(b'.TH SAMPLE 1\n.SH NAME\nsample \\- an offline example\n.SH TEXT\n'
                    + 'Hong Kong \u9999\u6e2f\n'.encode())
    here = f'cd "/tmp/{work.name}" && '
    (work / (doc.name + '.gz')).write_bytes(gzip.compress(doc.read_bytes()))
    for suffix in ('', '.gz'):
        run(root, here + f'man -l "{doc.name}{suffix}"', '\u9999\u6e2f'.encode(), shell=shell)
    run(root, 'lexgrog /usr/share/man/man1/groff.1', b'front end', shell=shell)
    run(root, 'mandb -qc', shell=shell, timeout=240)
    run(root, 'accessdb /var/cache/man/index.db', b'groff', shell=shell)
    check_index(root, work, shell)
    run(root, 'whatis groff', b'front end', shell=shell)
    run(root, 'apropos multiplexer', b'tmux', shell=shell)
    run(root, 'man -f groff', b'front end', shell=shell)
    run(root, 'man -k multiplexer', b'tmux', shell=shell)
    run(root, 'mandb -q', shell=shell, timeout=240)
    missing(root, work, shell)


def pager(root, work, shell):
    term = Terminal(root, work, shell)
    image = root / 'ports/less.exe'
    with term.stack:
        term.send('man groff')
        term.until(b'front end', 15)
        assert in_use(image)
        term.write(b'q')
        term.until(term.prompt)
        term.send('echo NX_PAGE ' + ('$status' if shell == 'fish' else '$?'))
        term.until(b'NX_PAGE 0')
        term.until(term.prompt)
        assert not in_use(image)
        term.interrupt('man groff', b'130', b'front end')
    deadline = time.monotonic() + 8
    for name in ('groff', 'grotty', 'preconv', 'tbl', 'troff', 'less'):
        while in_use(root / 'ports' / (name + '.exe')):
            assert time.monotonic() < deadline, name
            time.sleep(.05)


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve(strict=True)
    if not __debug__ or not root.is_relative_to(Path('build').resolve()):
        sys.exit('Use a disposable test installation under build')
    for shell in ('fish', 'bash'):
        with TemporaryDirectory(prefix='manual test ', dir=root / 'tmp') as folder:
            try:
                reader(root, Path(folder), shell)
                pager(root, Path(folder), shell)
            finally:
                wait_for_pool(root)
