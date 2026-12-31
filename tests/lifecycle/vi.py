"""Check the SDK Vim, swap recovery and Git editor in an isolated installation."""
from contextlib import contextmanager
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
import time

sys.path.insert(0, str(Path(__file__).resolve().parent))
from interrupt import Terminal, env_for, in_use
from offline import wait_for_pool
from tmux import eventually, finish


def command(root, here, shell, text, *, expected=0):
    args = [root / 'bin' / (shell + '.exe')]
    if shell == 'fish':
        args.extend(['-N', '-P'])
    proc = subprocess.run([*args, '-c', text], cwd=here, env=env_for(root, here),
                          input=b'', capture_output=True, timeout=35,
                          creationflags=subprocess.CREATE_NO_WINDOW)
    if proc.returncode != expected or (not expected and proc.stderr):
        raise AssertionError((shell, text, proc.returncode, proc.stdout[:240], proc.stderr[:500]))
    return proc.stdout


def recovery(root, shell, editor):
    with TemporaryDirectory(dir=root / 'tmp', prefix='swap test ') as folder:
        here = Path(folder)
        source = here / 'test file.txt'
        source.write_bytes(b'original line\n')
        # Save a real, flushed swap without killing a process or racing a writer.
        (here / 'preserve.vim').write_bytes("""set encoding=utf-8
set directory=. updatecount=1
call append(1, 'unsaved \u9999\u6e2f')
preserve
let s = swapname(bufnr('%'))
call writefile([fnamemodify(s, ':t')], 'swap-name')
call writefile(readblob(s), 'snapshot')
qa!
""".encode())
        (here / 'recover.vim').write_bytes(b"""set encoding=utf-8
call writefile(getline(1, '$'), 'result')
qa!
""")
        base = editor + ' -Nu NONE -U NONE -i NONE -es '
        command(root, here, shell, base + "-S preserve.vim 'test file.txt'")
        name = (here / 'swap-name').read_text(encoding='utf8').strip()
        assert name in ('test file.txt.swp', '.test file.txt.swp'), name
        swap = here / name
        assert not swap.exists() and (here / 'snapshot').stat().st_size
        (here / 'snapshot').rename(swap)
        command(root, here, shell, base + "-S recover.vim -r 'test file.txt'")
        assert (here / 'result').read_bytes() == 'original line\nunsaved \u9999\u6e2f\n'.encode()
        assert source.read_bytes() == b'original line\n'
        print('PASS', shell, editor, 'recovered the preserved swap without changing the source', flush=True)


@contextmanager
def project_mount(root):
    fstab = root / 'etc/fstab'
    original = fstab.read_bytes()
    wait_for_pool(root)
    with TemporaryDirectory(dir=root.parent, prefix='mapped project ') as project:
        folder = Path(project).resolve()
        source = folder.as_posix().replace(' ', r'\040')
        try:
            fstab.write_bytes(original + f'\n{source} /projects ntfs defaults 0 0\n'.encode())
            yield folder
        finally:
            try:
                wait_for_pool(root)
            finally:
                fstab.write_bytes(original)


def interactive(root, here, project, shell):
    target = project / 'test file.txt'
    target.write_bytes(b'start text\n')
    term = Terminal(root, here, shell)
    with term.stack:
        term.send("vi -Nu NONE -i NONE -n '/projects/test file.txt'")
        term.until(b'start text')
        # Rendering the first line may precede the first wait for input.
        term.send(":autocmd VimResized * call writefile([string(&columns),string(&lines),$VIMRUNTIME], 'dimensions')")
        term.send(":call writefile([string(&columns),string(&lines)], 'initial')")
        initial = here / 'initial'
        eventually(lambda: initial.is_file() and initial.stat().st_size > 3)
        assert initial.read_bytes().splitlines() == [b'120', b'32']
        term.resize(99, 27)
        dimensions = here / 'dimensions'
        eventually(lambda: dimensions.is_file() and dimensions.stat().st_size > 6)
        assert dimensions.read_bytes().splitlines() == [b'99', b'27', b'/ports/vim91'], dimensions.read_bytes()
        term.write('I\u9999\u6e2f '.encode() + b'\x1b')
        time.sleep(.2)
        term.send(':wq')
        term.until(term.prompt)
        term.send('echo VI-RC-$status' if shell == 'fish' else 'echo VI-RC-$?')
        term.until(b'VI-RC-0')
        term.until(term.prompt)
        assert target.read_bytes() == '\u9999\u6e2f start text\n'.encode(), target.read_bytes()
        assert list(project.iterdir()) == [target]
        print('PASS', shell, 'vi keyboard, resize, mapped UTF-8 save and terminal restore', flush=True)

        term.send('git init -q -b main')
        term.until(term.prompt)
        commit = ('git -c user.name=Test -c user.email=test@example.invalid '
                  '-c core.editor=vi commit --allow-empty')
        term.send(commit)
        term.until(rb'Please enter|COMMIT_EDITMSG', 20)
        term.write(b'ieditor commit\x1b')
        time.sleep(.25)
        term.send(':wq')
        term.until(rb'root-commit.*editor commit', 20)
        term.until(term.prompt)
        term.send(commit)
        term.until(rb'Please enter|COMMIT_EDITMSG', 20)
        term.send(':cq')
        term.until(rb'problem with the editor', 20)
        term.until(term.prompt)
        term.send('echo GIT-RC-$status' if shell == 'fish' else 'echo GIT-RC-$?')
        term.until(rb'GIT-RC-[1-9][0-9]*')
        term.until(term.prompt)
        finish(term)
    assert command(root, here, shell, 'git log -1 --format=%s').strip() == b'editor commit'
    assert command(root, here, shell, 'git rev-list --count HEAD').strip() == b'1'
    assert not (here / '.git/index.lock').exists()
    assert not list((here / '.git').glob('*.sw?'))
    print('PASS', shell, 'vi saved and cancelled Git commits and released both locks', flush=True)


def timer_check(root):
    with TemporaryDirectory(dir=root / 'tmp', prefix='timer-') as tmp:
        here = Path(tmp)
        (here / 'timer.vim').write_bytes(b"""if !has('timers') || !has('reltime')
  cquit 70
endif
function! RecordTimer(id) abort
  call writefile(['fired'], 'timer-result')
endfunction
let id = timer_start(5, 'RecordTimer')
for i in range(100)
  if filereadable('timer-result')
    break
  endif
  sleep 10m
endfor
qa!
""")
        command(root, here, 'fish', 'vi -Nu NONE -U NONE -i NONE -es -S timer.vim')
        assert (here / 'timer-result').read_bytes().splitlines() == [b'fired']
        print('PASS vi timers and relative clock', flush=True)


def run(root):
    timer_check(root)
    for shell in ('fish', 'bash'):
        for editor in ('vi', 'vim'):
            recovery(root, shell, editor)
    with project_mount(root) as project:
        for shell in ('fish', 'bash'):
            with TemporaryDirectory(dir=root / 'tmp', prefix='vi terminal ') as folder:
                interactive(root, Path(folder), project, shell)
    for image in ('vi.exe', 'vi.nx.dll', 'git.nx.dll', 'vim.nx.dll'):
        assert not in_use(root / 'bin' / image), image


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve(strict=True)
    if not __debug__ or root.parent != Path.cwd() / 'build' or not root.name.startswith('pooltest-'):
        sys.exit('Use a disposable test prefix')
    try:
        run(root)
    finally:
        wait_for_pool(root)
