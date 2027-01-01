"""Test pacman against a freshly unpacked release, with no host search path."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

from contextlib import contextmanager
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'tools/cross'))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from pair import verify
from interrupt import env_for, in_use


def wait_for_pool(root):
    """Do not remove a disposable installation while its programs are exiting."""
    images = [root / 'bin' / name for name in
              ('nxpool.exe', 'nxworker.exe', 'bash.nx.dll', 'fish.nx.dll', 'bash.exe', 'fish.exe')]
    deadline = time.monotonic() + 25
    while time.monotonic() < deadline:
        status = subprocess.run([images[0], 'status'], cwd=root / 'tmp',
                                input=b'', capture_output=True, timeout=8)
        if status.returncode == 125:
            # The pipe can disappear before the last worker releases its image.
            if not any(in_use(image) for image in images if image.exists()):
                return
        time.sleep(.1)
    raise AssertionError('Session pool or shell is still in use')


@contextmanager
def launch(root, shell, command):
    flags = ['-N', '-P'] if shell == 'fish' else []
    with subprocess.Popen([root / 'bin' / (shell + '.exe'), *flags, '-c', command], cwd=root / 'home',
                          env=env_for(root, root / 'tmp'), stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                          stderr=subprocess.PIPE, creationflags=subprocess.CREATE_NO_WINDOW) as process:
        try:
            yield process
        finally:
            if process.poll() is None:
                process.kill()
                process.communicate(timeout=15)


def run(root, command, expected=b'', shell='fish', interactive=False, timeout=90):
    env = {k: v for k, v in os.environ.items()
           if k.upper() in ('SYSTEMROOT', 'WINDIR', 'SYSTEMDRIVE', 'USERNAME', 'COMSPEC')}
    env.update(PATH='/bin', TERM='xterm-256color', LANG='C.UTF-8',
               TMP=str(root / 'tmp'), TEMP=str(root / 'tmp'))
    args = [root / 'bin' / (shell + '.exe')]
    if interactive:
        args.extend(['-N', '-i', '-C', 'source /etc/fish/nixspan.fish'])
    elif shell == 'fish':
        args.extend(['-N', '-P'])
    result = subprocess.run([*args, '-c', command], cwd=root / 'home', input=b'', capture_output=True,
                            env=env, timeout=timeout, creationflags=subprocess.CREATE_NO_WINDOW)
    display = command if command.isascii() else ascii(command)
    if result.returncode or expected not in result.stdout + result.stderr or result.stderr:
        print(display, result.returncode, repr(result.stdout[-500:]), repr(result.stderr[:1200]), flush=True)
        raise RuntimeError(command)
    return result.stdout


def ssh_prompt(root):
    # A dotted name catches accidental forwarding of -s to GNU hostname.
    setup = 'set -gx COMPUTERNAME nxhost.example; '
    for option in ('-s', '--short'):
        reply = run(root, setup + 'hostname ' + option, interactive=True)
        if reply.strip() != b'nxhost':
            raise ValueError(reply)
    run(root, setup + 'hostname --help', b'Usage:', interactive=True)
    for variable in ('SSH_CLIENT', 'SSH_TTY'):
        run(root, setup + 'set -gx ' + variable + ' test; fish_prompt', b'@nxhost', interactive=True)


def smoke(root):
    base = run(root, 'pacman -Q', b'pacman 7.1.0-3')
    assert all(item in base.splitlines() for item in (b'bash 5.3.20-10', b'fish 4.9.3-10', b'nixspan-runtime 1-12'))
    run(root, 'pacman -Qo /bin/pacman.exe', b'owned by pacman')
    run(root, 'pacman -Sl', b'nixspan coreutils 9.7-6')
    assert not (root / 'bin/ls.exe').exists()
    run(root, 'pacman -S --noconfirm coreutils procps-ng htop telnet', b'installing htop')
    run(root, 'ls -la /', b'bin')
    run(root, 'top -b -n 1', b'Tasks:', shell='bash')
    run(root, 'pacman -Qo /bin/ls.nx.dll', b'owned by coreutils')
    run(root, 'pacman -Qo /bin/dd.nx.dll', b'owned by coreutils 9.7-6')
    run(root, 'pacman -Qo /bin/install.exe', b'owned by coreutils 9.7-6')
    run(root, 'command arch', b'x86_64')
    run(root, 'printf abc | base32 | base32 -d', b'abc', shell='bash')
    run(root, 'pacman -S --noconfirm groff', b'installing groff')
    run(root, 'groff --version', b'1.25.0', shell='bash')
    run(root, 'pacman -Qo /usr/share/groff/font/devutf8/DESC', b'owned by groff 1.25.0-2')
    run(root, 'pacman -Qo /ports/troff.exe', b'owned by groff')
    run(root, 'pacman -S --noconfirm man-db', b'installing man-db')
    run(root, 'pacman -Qo /bin/man', b'owned by man-db 2.13.3-2')
    run(root, 'pacman -Qo /bin/mandb.nx.dll', b'owned by man-db')
    run(root, 'man 1 groff', b'front end')
    run(root, 'pacman -S --noconfirm nixspan-man-pages', b'installing nixspan-man-pages')
    for page in ('ls.1', 'git.1', 'echo.1', 'echo.1fish'):
        run(root, 'pacman -Qo /usr/share/man/man1/' + page, b'owned by nixspan-man-pages')
    run(root, 'man -w git-status', b'/usr/share/man/man1/git-status.1')
    run(root, 'pacman -Qo /usr/share/man/man7/nixspan.7', b'owned by nixspan-man-pages')
    run(root, 'pacman -R --noconfirm nixspan-man-pages', b'removing nixspan-man-pages')
    assert not (root / 'usr/share/man/man1/ls.1').exists()
    assert not (root / 'usr/share/man/man7/nixspan.7').exists()
    assert (root / 'usr/share/man/man1/groff.1').exists()
    run(root, 'pacman -R --noconfirm man-db', b'removing man-db')
    for path in ('bin/man', 'bin/man-db.exe', 'bin/mandb.nx.dll', 'etc/man_db.conf', 'usr/share/man/man1/man.1'):
        assert not (root / path).exists(), path
    run(root, 'pacman -R --noconfirm groff', b'removing groff')
    for path in ('bin/groff.exe', 'bin/groff.nx.dll', 'ports/troff.exe', 'usr/share/groff/tmac/man.tmac'):
        assert not (root / path).exists(), path
    profile = root / 'home/.zshrc'
    saved = profile.read_bytes()
    run(root, 'pacman -S --noconfirm zsh', b'installing zsh')
    run(root, 'zsh --version', b'zsh 5.9.2', shell='bash')
    run(root, 'pacman -Qo /bin/zsh.nx.dll', b'owned by zsh')
    run(root, 'pacman -R --noconfirm zsh', b'removing zsh')
    run(root, 'pacman -S --noconfirm tmux', b'installing tmux')
    run(root, 'tmux -V', b'tmux 3.8a', shell='bash')
    run(root, 'pacman -Qo /bin/tmux.nx.dll', b'owned by tmux')
    run(root, 'pacman -R --noconfirm tmux', b'removing tmux')
    assert not (root / 'bin/tmux.exe').exists() and not (root / 'bin/tmux.nx.dll').exists()
    assert not (root / 'bin/zsh.exe').exists() and not (root / 'bin/zsh.nx.dll').exists()
    assert profile.read_bytes() == saved
    run(root, 'pacman -S --noconfirm rsync', b'installing openssh')
    run(root, 'pacman -Q rsync', b'rsync 3.5.2-4')
    for name in ('openssl', 'zlib'):
        run(root, 'pacman -Qo /usr/share/licenses/openssh/' + name, b'owned by openssh 10.6p2-4')
    run(root, 'ssh -G -T -F /dev/null localhost', b'compression no')
    # The upstream 10.6p2 formatter only knows the config value for delayed
    # compression. verify.py tests the -C flag against a real SSH peer.
    run(root, 'ssh -G -T -o Compression=yes -F /dev/null localhost', b'compression yes', shell='bash')
    run(root, 'pacman -R --noconfirm rsync openssh', b'removing openssh')
    assert not (root / 'bin/ssh.nx.dll').exists() and not (root / 'bin/rsync.exe').exists()
    run(root, 'pacman -S --noconfirm vi', b'installing vim')
    run(root, 'pacman -Qo /bin/vi.nx.dll', b'owned by vi 9.1.1230-2')
    run(root, 'pacman -Qo /ports/vim91/syntax/python.vim', b'owned by vim 9.1.1230-3')
    run(root, 'vi --version', b'Vi IMproved 9.1', shell='bash')
    run(root, 'pacman -R --noconfirm vi', b'removing vi')
    assert not (root / 'bin/vi.exe').exists() and not (root / 'bin/vi.nx.dll').exists()
    run(root, 'vim --version', b'Vi IMproved 9.1')
    run(root, 'pacman -R --noconfirm vim', b'removing vim')
    assert not (root / 'ports/vim91').exists()
    run(root, 'pacman -S --noconfirm python-installer', b'installing python-installer', timeout=240)
    run(root, 'pacman -Qo /bin/nxwheel', b'owned by python-installer 1.1.0-1')
    run(root, 'pacman -Qo /usr/libexec/nxwheel/installer/_core.py', b'owned by python-installer')
    run(root, 'nxwheel --version', b'PyPA installer 1.1.0')
    run(root, 'pacman -R --noconfirm python-installer', b'removing python-installer')
    assert not (root / 'bin/nxwheel').exists() and not (root / 'usr/libexec/nxwheel').exists()
    run(root, 'python -B --version', b'Python 3.14.11', shell='bash')
    run(root, 'pacman -S --noconfirm byobu', b'installing byobu', timeout=240)
    run(root, 'pacman -Qo /bin/byobu', b'owned by byobu 7.25-2')
    run(root, 'pacman -Qo /usr/libexec/byobu/byobu', b'owned by byobu 7.25-2')
    run(root, 'pacman -Qo /usr/lib/python3.14/snack.py', b'owned by python 3.14.11-2')
    run(root, 'pacman -Q tmux python', b'tmux 3.8a-5')
    run(root, 'pacman -R --noconfirm byobu', b'removing byobu')
    assert not (root / 'bin/byobu').exists() and not (root / 'usr/libexec/byobu/byobu').exists()
    run(root, 'pacman -S --noconfirm oh-my-fish', b'installing oh-my-fish')
    run(root, 'pacman -Qo /usr/libexec/omf/query.awk', b'owned by oh-my-fish 1.043699af-5')
    run(root, 'omf list', b'bobthefish', interactive=True)
    with tempfile.TemporaryDirectory(dir=root / 'home/.config/omf') as folder:
        marker = Path(folder) / 'personal'
        marker.write_bytes(b'user-owned')
        run(root, 'pacman -R --noconfirm oh-my-fish', b'removing oh-my-fish')
        assert marker.read_bytes() == b'user-owned'
        for path in ('usr/share/omf/init.fish', 'usr/libexec/omf/query.awk', 'etc/fish/omf/omf.fish'):
            assert not (root / path).exists(), path
    run(root, 'pacman -S --noconfirm nixspan-tools', b'installing nixspan-tools', timeout=360)
    run(root, 'pacman -Q', b'oh-my-fish', shell='bash')
    run(root, 'pacman -Syu --noconfirm', b'nothing to do', shell='bash')
    for path in (root / 'bin').glob('*.nx.dll'):
        verify(path.with_name(path.name[:-7] + '.exe'), path)
    for leaf in ('nxpool', 'nxworker', 'fish', 'bash', 'pacman', 'git', 'ssh'):
        assert (root / 'bin' / (leaf + '.exe')).is_file()
    assert (root / 'usr/share/omf/repositories').is_file()
    assert not (root / 'var/lib/pacman/db.lck').exists()
    ssh_prompt(root)
    prompt = 'functions --details fish_prompt; fish_prompt; fish_right_prompt'
    run(root, prompt, b'/usr/share/omf/themes/default/functions/fish_prompt.fish', interactive=True)
    run(root, 'git init -q -b nixspan-test')
    run(root, prompt, b'nixspan-test', interactive=True)
    theme = root / 'home/.config/omf/theme'
    theme.write_bytes(b'bobthefish\n')
    run(root, prompt, b'nixspan-test', interactive=True)
    run(root, 'set -g theme_display_git_untracked no; source /etc/fish/precreate.fish; ' + prompt,
        b'nixspan-test', interactive=True)
    theme.unlink()
    run(root, 'pacman -R --noconfirm nixspan-tools')
    run(root, 'pacman -R --noconfirm telnet')
    assert not (root / 'bin/telnet.exe').exists() and not (root / 'ports/telnet.exe').exists()
    run(root, 'pacman -S --noconfirm nixspan-tools')


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve(strict=True)
    if not __debug__ or root.parent != Path.cwd() / 'build' or not root.name.startswith('pooltest-'):
        sys.exit('Use a fresh isolated pooltest- installation under build')
    try:
        smoke(root)
    finally:
        wait_for_pool(root)
