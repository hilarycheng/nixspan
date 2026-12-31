"""Exercise libc from packaged shells in a disposable Windows installation."""
from contextlib import contextmanager
import shlex
import ctypes as c
import msvcrt
from pathlib import Path
import shutil
import sys
from tempfile import TemporaryDirectory
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from offline import wait_for_pool
from vi import command, project_mount


def current_user():
    # Read only the test runner's own user SID. The child never gets a token handle.
    query = c.WinDLL('advapi32', use_last_error=True).GetTokenInformation
    buf = c.create_string_buffer(256)
    size = c.c_ulong()
    if not query(c.c_void_p(-4), 1, buf, len(buf), c.byref(size)):
        raise c.WinError(c.get_last_error())
    sid = c.c_void_p.from_buffer(buf).value
    length = 8 + 4 * c.c_ubyte.from_address(sid + 1).value
    assert c.addressof(buf) <= sid and sid + length <= c.addressof(buf) + size.value
    return c.string_at(sid, length).hex()


@contextmanager
def deny_writes(path):
    # FILE_SHARE_READ on our own fixture, without changing its ACL or attributes.
    kernel = c.WinDLL('kernel32', use_last_error=True)
    kernel.CreateFileW.restype = c.c_void_p
    handle = kernel.CreateFileW(str(path), 0x80000000, 1, None, 3, 0, None)
    if handle == c.c_void_p(-1).value:
        raise c.WinError(c.get_last_error())
    try:
        yield
    finally:
        if not kernel.CloseHandle(c.c_void_p(handle)):
            raise c.WinError(c.get_last_error())


@contextmanager
def probe(root):
    staged = []
    try:
        for ext in ('.exe', '.nx.dll'):
            source = Path('build/clang/native/sdk-session' + ext)
            target = root / 'bin' / source.name
            with source.open('rb') as src, target.open('xb') as dest:
                staged.append(target)
                shutil.copyfileobj(src, dest)
        yield
    finally:
        wait_for_pool(root)
        for target in staged:
            target.unlink()


def shell_command(root, shell, text, status=0):
    if shell == 'zsh':
        shell = 'bash'
        text = 'zsh -f -c ' + shlex.quote(text)
    return command(root, root / 'home', shell, text, expected=status)


def allocation(root, shell):
    assert shell_command(root, shell, 'command sdk-session memory').strip() == b'PASS memory'
    print('PASS', shell, '64, 128 and 256 MiB allocation and page checks', flush=True)


def test(root, shells=('fish', 'bash')):
    sid = current_user()
    with project_mount(root) as folder:
        path = folder / 'input'
        path.write_bytes(b'preserved\n')
        drive = '/' + path.drive[0].lower() + path.as_posix()[2:]
        for shell in shells:
            allocation(root, shell)

            def run(text, status=0):
                return shell_command(root, shell, 'cd /projects && ' + text, status)
            for mode in (drive, path.as_posix()):
                probe = f"command sdk-session {sid} '{mode}' "
                with deny_writes(path):
                    assert run(probe + 'held').strip() == b'PASS SDK session'
                assert path.read_bytes() == b'preserved\n' and not (folder / 'output').exists()
                with path.open('r+b', buffering=0) as lock:
                    lock.seek(2)
                    msvcrt.locking(lock.fileno(), msvcrt.LK_NBLCK, 1)
                    try:
                        assert run(probe + 'locked').strip() == b'PASS SDK session'
                    finally:
                        msvcrt.locking(lock.fileno(), msvcrt.LK_UNLCK, 1)
                    lock.seek(0)
                    msvcrt.locking(lock.fileno(), msvcrt.LK_NBLCK, 4)
                    msvcrt.locking(lock.fileno(), msvcrt.LK_UNLCK, 4)
                assert run(probe + 'free').strip() == b'PASS SDK session'
                assert path.read_bytes() == b'preserved\n' and not (folder / 'output').exists()
            assert run('command cat input | command cat | command wc -c').strip() == b'10'
            statuses = 'echo "${PIPESTATUS[@]}"' if shell == 'bash' else 'echo $pipestatus'
            assert run('command yes ok | command head -c 1 > /dev/null; ' + statuses).strip() == b'141 0'
            assert run('command cat input > copy && command mv copy final && command cat final') == b'preserved\n'
            assert (folder / 'final').read_bytes() == b'preserved\n'
            (folder / 'final').unlink()
            run("command bash -c 'exit 37'", 37)
            print('PASS', shell, 'user SID, no elevation, sharing, byte locks, drive, mount, rename, pipe, exit', flush=True)


if __name__ == '__main__':
    source = Path(sys.argv[1]).resolve(strict=True)
    if not __debug__ or source.parent != Path.cwd() / 'build' or not source.name.startswith('releases-'):
        sys.exit('Select a trusted split release under build/releases-*')
    with TemporaryDirectory(dir='build', prefix='pooltest-sdk ') as tmp:
        root = Path(tmp).resolve()
        with ZipFile(source / 'nixspan-base-windows-x64.zip') as archive:
            archive.extractall(root)
        with probe(root):
            test(root)
