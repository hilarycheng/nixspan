"""Exercise Byobu through its launcher, actual function keys and the installed tmux."""
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from interrupt import Terminal, env_for, in_use
from offline import wait_for_pool
from tmux import eventually, finish


def interrupt_menu(root, cwd, shell):
    t = Terminal(root, cwd, shell)
    result = '$status' if shell == 'fish' else '$?'
    with t.stack:
        for index, (key, expected) in enumerate(((b'\x03', 130), (b'\x1b', 0), (b'\x03', 130))):
            # ConPTY repaints earlier output when it exits the alternate screen.
            marker = f'NX_CFG_{index}_'
            t.send('byobu-config; echo ' + marker + result)
            t.until(b'Toggle status notifications', 18)
            t.write(key)
            screen, code = t.until(marker.encode() + rb'[0-9]+')
            assert code == (marker + str(expected)).encode(), code
            assert b'Traceback' not in screen and b'KeyboardInterrupt' not in screen
            t.until(t.prompt)
            t.send('echo NX-ALIVE-(math 6 x 7)' if shell == 'fish' else 'echo NX-ALIVE-$((6*7))')
            t.until(b'NX-ALIVE-42')
            t.until(t.prompt)
        finish(t)
    wait_for_pool(root)
    print('PASS', shell, 'byobu-config Ctrl+C, Escape and terminal restoration', flush=True)


def settings(root, cwd, tmux, config):
    """Change two settings through newt, then check a new server."""
    def screen(text):
        eventually(lambda: text in tmux('capture-pane -p'), 18)

    def stop(t):
        tmux('kill-server')
        t.until(t.prompt, 12)
        finish(t)

    keys = config / 'keybindings.tmux'
    status = config / 'status'
    saved = {p: p.read_bytes() if p.exists() else None for p in (keys, status)}
    try:
        t = Terminal(root, cwd, 'fish')
        with t.stack:
            t.send('byobu')
            t.until(rb'Byobu 0', 24)
            assert b'%Y' in tmux('show-options -gv status-right')
            t.write(b'\x1b[20~')  # F9
            screen(b'Help -- Quick Start Guide')
            t.write(b'\x1b[B\r')
            screen(b'cpu_count')
            # Byobu 7.25 sorts the notification list, with date in row 9.
            t.write(b'\x1b[B' * 8 + b' \t\r')
            screen(b'Help -- Quick Start Guide')
            assert b' #date time' in status.read_bytes()
            t.write(b'\x1b[B\x1b[B\r')
            screen(b'Escape key')
            t.write(b'\x7fK\r')
            screen(b'Help -- Quick Start Guide')
            assert b'set -g prefix ^K' in keys.read_bytes()
            t.write(b'\x1b')
            eventually(lambda: len(tmux('list-windows').splitlines()) == 1, 12)
            stop(t)
        wait_for_pool(root)
        t = Terminal(root, cwd, 'bash')
        with t.stack:
            t.send('byobu')
            t.until(rb'Byobu 0', 24)
            assert tmux('show-options -gv prefix') == b'C-k'
            assert tmux('show-options -gv prefix2') == b'F12'
            clock = tmux('show-options -gv status-right')
            assert b'%Y' not in clock and b'%H' in clock, clock
            t.write(b'\x0bc')  # Ctrl+K, then c
            eventually(lambda: len(tmux('list-windows').splitlines()) == 2)
            stop(t)
        print('PASS F9 settings, new session, date and live Ctrl+K prefix', flush=True)
    finally:
        if in_use(root / 'bin/tmux.nx.dll'):
            tmux('kill-server', False)
        wait_for_pool(root)
        for path, content in saved.items():
            if content is None:
                path.unlink(missing_ok=True)
            else:
                path.write_bytes(content)


def exercise(root, cwd):
    env = env_for(root, cwd)

    def tmux(cmd, check=True):
        p = subprocess.run([root / 'bin/fish.exe', '-N', '-P', '-c',
                            'set -gx TMUX_TMPDIR /tmp/byobu; tmux ' + cmd],
                           env=env, cwd=cwd, input=b'', capture_output=True, timeout=30,
                           creationflags=subprocess.CREATE_NO_WINDOW)
        if check:
            assert not p.returncode and not p.stderr, (cmd, p)
        return p.stdout.strip()

    def count(kind):
        return len(tmux('list-' + kind).splitlines())

    def pane():
        return tmux("display-message -p '#{pane_id}'")

    config = root / 'home/.config/byobu'
    original = (root / 'home/.bashrc').read_bytes()
    assert not tmux('list-sessions', False)
    try:
        t = Terminal(root, cwd, 'fish')
        with t.stack:
            t.send('byobu')
            t.until(rb'Byobu 0', 24)
            assert tmux('show-options -gv prefix') == b'F12'
            assert b'#(' not in tmux('show-options -gv status-right')
            assert b'new-window' in tmux('list-keys -T root F2')
            t.send('echo "BYO-$TMUX_PANE"')
            t.until(rb'BYO-%0')
            assert pane() == b'%0'
            print('PASS Byobu startup and server-rendered status', flush=True)
            t.write(b'\x1bOQ')  # F2
            eventually(lambda: count('windows') == 2)
            t.send('echo "SECOND-$TMUX_PANE"')
            t.until(rb'SECOND-%1')
            t.write(b'\x1bOR')  # F3
            eventually(lambda: pane() == b'%0')
            print('PASS F2 new window, F3 previous window', flush=True)
            t.write(b'\x1b[1;2Q')  # Shift+F2
            eventually(lambda: count('panes') == 2)
            t.send('echo "SPLIT-$TMUX_PANE"')
            t.until(rb'SPLIT-%2')
            t.write(b'\x1b[1;2R')  # Shift+F3
            eventually(lambda: pane() == b'%0')
            t.resize(102, 29)
            eventually(lambda: tmux("display-message -p '#{window_width}'") == b'102')
            print('PASS Shift+F2 split, Shift+F3 navigate and resize', flush=True)
            t.write(b'\x1b[17~')  # F6
            t.until(t.prompt, 12)
            finish(t)
        assert count('windows') == 2
        assert b'SPLIT-%2' in tmux('capture-pane -t %2 -p')
        saved = (config / 'profile.tmux').read_bytes()
        print('PASS F6 detach and close original terminal', flush=True)
        t = Terminal(root, cwd, 'bash')
        with t.stack:
            t.send('byobu')
            t.until(rb'Byobu 0', 22)
            assert pane() == b'%0' and count('windows') == 2
            assert (config / 'profile.tmux').read_bytes() == saved
            t.send('echo "RETURN-$TMUX_PANE"')
            t.until(rb'RETURN-%0')
            print('PASS Bash reattaches to the existing Fish session', flush=True)
            t.send("PS1='NX-ZS> ' zsh -f -i")
            t.until(rb'NX-ZS>')
            t.send('print -r -- "BYOBU-ZSH-$ZSH_VERSION-$TMUX_PANE"')
            t.until(rb'BYOBU-ZSH-5\.9\.2-%0')
            t.send('exit 0')
            t.send('echo "BACK-$TMUX_PANE"')
            t.until(rb'BACK-%0')
            print('PASS interactive Zsh and return to pane', flush=True)
            # The upstream selector can attach a grouped client (0-1).
            # Closing the shared windows ends both views of this session.
            tmux('kill-window -t 0:1')
            tmux('kill-window -t 0:0')
            t.until(t.prompt, 12)
            finish(t)
        wait_for_pool(root)
        settings(root, cwd, tmux, config)
        for shell in ('fish', 'bash'):
            interrupt_menu(root, cwd, shell)
        assert (root / 'home/.bashrc').read_bytes() == original
        assert not (root / 'home/.byoburc').exists()
    finally:
        if in_use(root / 'bin/tmux.nx.dll'):
            tmux('kill-server', False)
        wait_for_pool(root)
        for name in ('nxpool.exe', 'nxworker.exe', 'bash.nx.dll', 'tmux.nx.dll', 'fish.exe', 'fish.nx.dll',
                     'python3.nx.dll'):
            eventually(lambda: not in_use(root / 'bin' / name), 15)
    assert not list((root / 'tmp/byobu').rglob('*.lock'))
    print('PASS Byobu shutdown, shell profile and resource cleanup', flush=True)


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve(strict=True)
    if not __debug__ or root.parent != Path.cwd() / 'build' or not root.name.startswith('pooltest-'):
        raise SystemExit('Use a disposable installation')
    with tempfile.TemporaryDirectory(dir=root / 'tmp', prefix='byobu test ') as tmp:
        exercise(root, Path(tmp))
