"""Exercise installed Win32 editor operands through both Nixspan shells."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

from pathlib import Path
import sys
from tempfile import TemporaryDirectory

sys.path.insert(0, str(Path(__file__).resolve().parent))
from offline import wait_for_pool
from vi import command, project_mount


def exercise(root, cwd, project, nested, shell, editor):
    target = '\u9999\u6e2f example.txt'
    local = project / target
    child = nested / target
    hidden = project / 'sub' / target
    hidden.write_bytes(b'shadow\n')
    local.write_bytes(b'first\nprojects\n')
    child.write_bytes(b'nested\n')
    script = cwd / 'check.vim'
    script.write_bytes(b'''set encoding=utf-8
call writefile([string(line(".")), getline(1), getline(2)], "cursor")
set fileformat=unix
call append('$', 'edited')
write
next
call writefile([getline(1)], 'other')
set fileformat=unix
call append('$', 'child edited')
wq
''')
    args = 'vim -Nu NONE -U NONE -i NONE -n -es' if editor == 'vim' else 'nvim --headless -u NONE -i NONE -n -es'
    # The search command looks like an exact mount. It must remain literal.
    command(root, cwd, shell, f"{args} -c /projects -S check.vim -- "
            f"'/projects/{target}' '/projects/sub/{target}'")
    assert (cwd / 'cursor').read_bytes().splitlines() == [b'2', b'first', b'projects']
    assert (cwd / 'other').read_bytes().splitlines() == [b'nested']
    assert local.read_bytes() == b'first\nprojects\nedited\n', local.read_bytes()
    assert child.read_bytes() == b'nested\nchild edited\n', child.read_bytes()
    assert hidden.read_bytes() == b'shadow\n'
    # A word following -- is a filename even if it looks like a flag.
    (cwd / '-c').write_bytes(b'dash\n')
    script.write_bytes(b"""let first = getline(1)
next
call writefile([first, getline(1)], 'result')
qa!
""")
    command(root, cwd, shell, f"{args} -S check.vim -- -c '/projects/sub/{target}'")
    assert (cwd / 'result').read_bytes().splitlines() == [b'dash', b'nested']
    # Ambiguous operands must fail before the editor runs. All paths stay
    # inside the temporary fixture, even in the event of a regression.
    script.write_bytes(b"call writefile(['started'], 'marker')\nqa!\n")
    for part in ('sub/deep/../', 'sub//', 'sub./', 'sub\\\\'):
        text = f"{args} -S check.vim -- '/projects/{part}{target}'"
        command(root, cwd, shell, text, expected=126)
        assert not (cwd / 'marker').exists(), part


def run(root):
    fstab = root / 'etc/fstab'
    original = fstab.read_bytes()
    with TemporaryDirectory(dir=root.parent, prefix='nested mount ') as sub, project_mount(root) as project:
        nested = Path(sub).resolve()
        (project / 'sub').mkdir()
        source = nested.as_posix().replace(' ', r'\040')
        with fstab.open('ab') as handle:
            handle.write(f'{source} /projects/sub ntfs defaults 0 0\n'.encode())
        for shell in ('fish', 'bash'):
            for editor in ('vim', 'nvim'):
                with TemporaryDirectory(dir=root / 'tmp', prefix='editor names ') as folder:
                    exercise(root, Path(folder), project, nested, shell, editor)
    assert fstab.read_bytes() == original
    wait_for_pool(root)


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve(strict=True)
    if not __debug__ or root.parent != Path.cwd() / 'build' or not root.name.startswith('pooltest-'):
        sys.exit('Use a disposable test prefix')
    run(root)
