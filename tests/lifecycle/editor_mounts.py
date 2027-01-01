"""Open a mapped file in real editors, directly and inside an isolated tmux."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

import os
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import time

sys.path.insert(0, str(Path(__file__).resolve().parent))
from interrupt import Terminal, in_use
from offline import wait_for_pool
from tmux import eventually, finish
from vi import command, project_mount


EDITORS = {
    'vi': 'vi -Nu NONE -i NONE -n',
    'nano': 'nano -w',
    'vim': 'vim -Nu NONE -i NONE -n',
    'nvim': 'nvim -u NONE -n -i NONE',
}


def exercise(root, cwd, project, editor, pane):
    label = f'editor-{os.getpid()}-{editor}'
    start = 'tmux -L ' + label + ' '
    target = project / 'test file.txt'
    target.write_bytes(b'NXFIXTURE\n')
    launch = EDITORS[editor] + " '/projects/test file.txt'"
    shell = 'bash' if pane else 'fish'
    dims = project / 'size'
    rows = 25 if pane else 26
    try:
        term = Terminal(root, cwd, shell)
        with term.stack:
            if pane:
                term.send(start + 'new-session -s edit -c /projects "' + launch + '"')
            else:
                term.run('cd /projects')
                term.send(launch)
            term.until(b'NXFIXTURE', 18)
            if editor != 'nano':
                term.send(':autocmd VimResized * call writefile([string(&columns),string(&lines)], "size")')
                term.send(':call writefile(["ready"], "input")')
                eventually(lambda: (project / 'input').is_file(), 12)
            term.resize(98, 26)
            if pane:
                query = start + "display-message -p -t edit:0.0 '#{pane_width}x#{pane_height}'"
                eventually(lambda: command(root, cwd, shell, query).strip() == b'98x25')
            if editor == 'nano':
                term.until(b'NXFIXTURE', 12)
                term.write('\u9999\u6e2f '.encode())
                term.write(b'\x13')
                term.until(rb'Wrote .*line')
                term.write(b'\x18')
            else:
                eventually(lambda: dims.is_file() and dims.read_bytes().splitlines() == [b'98', str(rows).encode()], 12)
                term.send(':set ff=unix')
                term.write('I\u9999\u6e2f '.encode())
                # Leave insert mode without sending an ambiguous Alt-key
                # sequence through tmux's Escape timer.
                term.write(b'\x1c\x0e')
                term.send(':wq')
            term.until(term.prompt, 18)
            term.send('echo EDIT-RC-$status' if shell == 'fish' else 'echo EDIT-RC-$?')
            term.until(b'EDIT-RC-0')
            term.until(term.prompt)
            finish(term)
        assert target.read_bytes() == '\u9999\u6e2f NXFIXTURE\n'.encode(), target.read_bytes()
    finally:
        if pane:
            try:
                eventually(lambda: not in_use(root / 'bin/tmux.nx.dll'), 6)
            except AssertionError:
                command(root, cwd, shell, start + 'kill-server')
                raise
        wait_for_pool(root)
        for name in ('size', 'input'):
            (project / name).unlink(missing_ok=True)
    assert list(project.iterdir()) == [target]
    assert not list((root / 'tmp').glob('tmux-*/' + label + '*'))


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve(strict=True)
    if not __debug__ or root.parent != Path.cwd() / 'build' or not root.name.startswith('pooltest-'):
        sys.exit('Use a disposable test prefix')
    with project_mount(root) as project, TemporaryDirectory(dir=root / 'tmp', prefix='editor test ') as td:
        for editor in sys.argv[2:] or EDITORS:
            for pane in (False, True):
                exercise(root, Path(td), project, editor, pane)
