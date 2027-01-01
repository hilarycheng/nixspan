"""Exercise the offline command manuals from both installed shells."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

from pathlib import Path
import sys
from tempfile import TemporaryDirectory

sys.path.insert(0, str(Path(__file__).resolve().parent))
from interrupt import Terminal, in_use
from offline import run, wait_for_pool


def check(root, shell):
    # Check exact paths. In particular, a Fish builtin must never clobber
    # the corresponding GNU manual when the index is regenerated.
    for section, names in (
        ('1', 'ls echo cp chmod mkdir git git-status fish fish-tutorial bash zsh'),
        ('1', 'ssh scp sftp top ps htop free grep sed find jq vim make less rsync nano'),
        ('1', 'curl wget file tree gawk pkgconf bc dc python fd fzf bzip2 dos2unix'),
        ('1fish', 'echo'),
        ('5', 'ssh_config gitignore magic rsyncd.conf nanorc pc'),
        ('7', 'gitcli gittutorial nixspan'),
    ):
        pages = run(root, f'man -w {section} {names}', shell=shell).decode().splitlines()
        for name in names.split():
            path = f'/usr/share/man/man{section[0]}/{name}.{section}'
            assert path in pages, (shell, path, pages)
    for name, text in (
        ('ls', b'list directory contents'),
        ('fish', b'friendly interactive shell'),
        ('1fish echo', b'display'),
        ('top', b'processes'),
        ('htop', b'process viewer'),
        ('ssh', b'OpenSSH'),
        ('curl', b'transfer'),
        ('7 nixspan', b'offline packages for Windows'),
    ):
        output = run(root, 'man ' + name, shell=shell)
        assert text.lower() in output.lower(), (name, output[:350])
    run(root, 'whatis ls', b'list directory contents', shell=shell)
    run(root, 'whatis nixspan', b'offline packages for Windows', shell=shell)
    run(root, 'apropos git-status', b'git-status', shell=shell)
    run(root, 'man -f top', b'top', shell=shell)
    # Complex tables and long examples can produce layout diagnostics.
    # Like man-db, keep those outside the pager unless explicitly requested.
    with TemporaryDirectory(prefix='reading ', dir=root / 'tmp') as folder:
        term = Terminal(root, Path(folder), shell)
        with term.stack:
            for name, pattern in (('git-status', b'working tree'), ('wget', b'network downloader'),
                                  ('python', b'interpreted, interactive')):
                term.send('man ' + name)
                page, _ = term.until(pattern, 20)
                assert b'warning:' not in page and in_use(root / 'ports/less.exe'), page[:500]
                term.write(b'q')
                rest, _ = term.until(term.prompt)
                assert b'warning:' not in rest, rest[-400:]
                term.send('echo NX_READ ' + ('$status' if shell == 'fish' else '$?'))
                term.until(b'NX_READ 0')
                term.until(term.prompt)
                assert not in_use(root / 'ports/less.exe')


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve(strict=True)
    if not __debug__ or not root.is_relative_to(Path('build').resolve()):
        sys.exit('Use a disposable test installation under build')
    try:
        run(root, 'man -w git', b'/usr/share/man/man1/git.1', interactive=True)
        for shell in ('fish', 'bash'):
            check(root, shell)
    finally:
        wait_for_pool(root)
