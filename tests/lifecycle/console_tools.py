"""Exercise installed console tools through the same command paths as a user."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

import os
from pathlib import Path
import subprocess
import sys
import tempfile


def fd(run, here):
    assert b'fd 10.5.2' in run('fd --version')
    folder = here / 'test files'
    folder.mkdir()
    (folder / '\u9999\u6e2f.txt').write_bytes(b'yes')
    (folder / '.hidden.txt').write_bytes(b'hidden')
    (folder / 'skip.log').write_bytes(b'skip')
    found = run("fd --color never -t f -e txt . 'test files'").decode().splitlines()
    assert len(found) == 1 and Path(found[0]).name == '\u9999\u6e2f.txt', found
    found = run("fd --hidden --color never -e txt . 'test files'").decode().splitlines()
    assert sorted(Path(f).name for f in found) == ['.hidden.txt', '\u9999\u6e2f.txt'], found
    run("fd '['", reject=True)


def fzf(run, here):
    assert b'0.74.5' in run('fzf --version')
    text = 'item1\nnew file\n\u9999\u6e2f\n'.encode()
    assert run('fzf -f \u6e2f', text).splitlines() == ['\u9999\u6e2f'.encode()]
    assert run("printf 'one\\ntwo\\nthree\\n' | fzf --filter=tw").splitlines() == [b'two']
    run('fzf --filter=absent', text, reject=True)


def dos2unix(run, here):
    lf = 'a\n\u9999\u6e2f\nb\n'.encode()
    crlf = lf.replace(b'\n', b'\r\n')
    assert run('dos2unix', crlf) == lf
    assert run('unix2dos', lf) == crlf
    path = here / 'dos text'
    path.write_bytes(crlf)
    run("dos2unix 'dos text'")
    assert path.read_bytes() == lf
    run("unix2dos 'dos text'")
    assert path.read_bytes() == crlf
    run("dos2unix 'no input'", reject=True)


def sevenzip(run, here):
    assert b'26.06' in run('7z i')
    path = here / 'binary data'
    block = bytes(range(256)) * 113
    path.write_bytes(block)
    run("7z a -t7z 'test archive.7z' 'binary data'")
    run("7z t 'test archive.7z'")
    assert run("7z x -so 'test archive.7z'") == block
    path.unlink()
    run("7z x 'test archive.7z'")
    assert path.read_bytes() == block
    archive = here / 'test archive.7z'
    archive.write_bytes(archive.read_bytes()[:32])
    run("7z t 'test archive.7z'", reject=True)


def vim(run, here, editor='vim'):
    assert b'Vi IMproved 9.1' in run(editor + ' --version')
    target = here / 'test script.py'
    target.write_bytes('def test():\n    return "\u9999\u6e2f"\n'.encode())
    (here / 'edit.vim').write_bytes(b'''set encoding=utf-8
syntax on
set filetype=python
call writefile([$VIMRUNTIME, synIDattr(synID(1, 1, 1), "name")], "syntax.txt")
normal! Goadded
undo
call writefile(getline(1, "$"), "undo.txt")
normal! Goadded
set fileformat=unix
wq
''')
    run(editor + " -Nu NONE -U NONE -i NONE -n -es -S edit.vim 'test script.py'")
    runtime, group = (here / 'syntax.txt').read_text(encoding='utf-8').splitlines()
    assert Path(runtime).name == 'vim91' and group == 'pythonStatement', (runtime, group)
    assert (here / 'undo.txt').read_bytes() == 'def test():\n    return "\u9999\u6e2f"\n'.encode()
    assert target.read_bytes() == 'def test():\n    return "\u9999\u6e2f"\nadded\n'.encode()


def exercise(root, shell, tool):
    with tempfile.TemporaryDirectory(dir=root / 'tmp', prefix='tools ') as folder:
        env = {k: v for k, v in os.environ.items()
               if k.upper() in ('SYSTEMROOT', 'WINDIR', 'SYSTEMDRIVE', 'USERNAME', 'COMSPEC')}
        env.update(PATH='/bin', TERM='xterm-256color', LANG='C.UTF-8', TEMP=folder, TMP=folder)
        args = [root / 'bin' / (shell + '.exe')]
        if shell == 'fish':
            args.extend(['-N', '-P'])

        def run(command, payload=b'', reject=False):
            p = subprocess.run([*args, '-c', command], cwd=folder, env=env, input=payload,
                               timeout=25, capture_output=True, creationflags=subprocess.CREATE_NO_WINDOW)
            ok = 0 < p.returncode < 125 if reject else p.returncode == 0
            assert ok, (shell, command, p.returncode, p.stdout[:250], p.stderr[:320])
            return p.stdout

        tool(run, Path(folder))


if __name__ == '__main__':
    tools = {'fd': fd, 'fzf': fzf, 'dos2unix': dos2unix, '7z': sevenzip, 'vim': vim,
             'vi': lambda run, here: vim(run, here, 'vi')}
    root = Path(sys.argv[1]).resolve(strict=True)
    if not __debug__ or root.parent != Path.cwd() / 'build' or not root.name.startswith('pooltest-'):
        sys.exit('Use a private test installation')
    for shell in ('fish', 'bash'):
        for name in sys.argv[2:] or tools:
            exercise(root, shell, tools[name])
