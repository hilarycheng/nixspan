"""Windows terminal formatting through the installed Fish and Bash commands."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
import time

sys.path.insert(0, str(Path(__file__).resolve().parent))
from interrupt import Terminal, env_for, in_use
from offline import run, wait_for_pool


def wait_helpers(root, leaves, running):
    paths = [root / 'ports' / (name + '.exe') for name in leaves]
    end = time.monotonic() + 15
    while time.monotonic() < end:
        active = [p.name for p in paths if in_use(p)]
        if len(active) == (len(paths) if running else 0):
            return
        time.sleep(.05)
    raise AssertionError(('helper images', active, running))


def smoke(root, work, shell):
    # An invalid file in the current directory must never mask the real tool.
    (work / 'troff.exe').write_bytes(b'not an executable')
    doc = work / 'local test.1'
    doc.write_bytes(b'.TH SAMPLE 1\n.SH NAME\nsample \\- a native manual\n.SH EXAMPLES\n'
                    b'.TS\nl l.\nColumn\tItem\n.TE\n.EQ\nx = 42\n.EN\n'
                    b'.PS\n"Chart"\n.PE\n.PP\n' + 'Hong Kong \u9999\u6e2f\n'.encode())
    here = f'cd "/tmp/{work.name}" && '
    for tool in ('groff', 'troff', 'grotty', 'preconv', 'eqn', 'pic', 'tbl', 'soelim'):
        run(root, tool + ' --version', b'1.25.0', shell=shell)
    (work / 'include.1').write_bytes(b'.so local.1\n')
    (work / 'local.1').write_bytes(b'.TH LOCAL 1\n.SH NAME\nlocal input\n')
    run(root, here + 'groff -s -Tascii -man include.1', b'local input', shell=shell)
    # grotty has no line thickness command. Request text for the combined
    # pipeline, then exercise actual terminal lines with pic's -n switch.
    page = run(root, here + 'groff -Kutf8 -Tutf8 -P-cbud -t -e -p -man "local test.1"',
               b'native manual', shell=shell)
    for word in (b'Column', b'Item', b'42', b'Chart', '\u9999\u6e2f'.encode()):
        assert word in page, (word, page[:650])
    (work / 'box.pic').write_bytes(b'.PS\nbox "Box"\n.PE\n')
    drawing = run(root, here + 'pic -n box.pic | groff -Tutf8 -P-cbu', b'Box', shell=shell)
    assert '─'.encode() in drawing, drawing
    run(root, 'groff -Tascii -P-cbu -t -mandoc /usr/share/man/man1/groff.1', b'groff', shell=shell)
    run(root, 'groff -Tutf8 -P-cbu -t -mandoc /usr/share/man/man1/tmux.1', b'tmux', shell=shell)
    data = work / 'long.1'
    data.write_bytes(b'.TH STREAM 1\n.SH TEST\n.nf\n' + b'payload row\n' * 12000 + b'end-of-stream\n')
    page = run(root, here + 'cat long.1 | groff -Kutf8 -Tascii -P-cbu -man', b'end-of-stream', shell=shell)
    assert page.count(b'payload row') == 12000, len(page)
    exe = root / 'bin' / (shell + '.exe')
    options = ['-N', '-P'] if shell == 'fish' else []
    for args in ('-Tmissing', '-Tutf8 -man missing.1', '-Tutf8 -R local.1'):
        failed = subprocess.run([exe, *options, '-c', 'groff ' + args], input=b'', cwd=work,
                                capture_output=True, timeout=20, env=env_for(root, work),
                                creationflags=subprocess.CREATE_NO_WINDOW)
        assert failed.returncode and failed.stderr, (args, failed)
    helpers = ('groff', 'preconv', 'troff', 'grotty')
    wait_helpers(root, helpers, False)
    (work / 'signal.tmac').write_bytes(b'.tm NX_ROFF_STARTED\n')
    term = Terminal(root, work, shell)
    with term.stack:
        def started():
            term.until(b'NX_ROFF_STARTED', 15)
            wait_helpers(root, helpers, True)
        term.interrupt('groff -Kutf8 -Tutf8 -M. -msignal -man', b'130', started)
        wait_helpers(root, helpers, False)


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve(strict=True)
    if not __debug__ or not root.is_relative_to(Path('build').resolve()):
        sys.exit('Use a disposable test installation under build')
    try:
        for shell in ('fish', 'bash'):
            with TemporaryDirectory(prefix='roff test ', dir=root / 'tmp') as tmp:
                smoke(root, Path(tmp), shell)
    finally:
        wait_for_pool(root)
