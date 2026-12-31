"""Exercise an installed upstream tmux in separate Windows terminals."""
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, str(Path(__file__).resolve().parent))
from interrupt import K, Terminal, env_for, in_use


def eventually(check, timeout=8):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        if check():
            return
        time.sleep(.08)
    raise AssertionError(check)


def finish(term):
    term.send('exit 0')
    assert K.WaitForSingleObject(term.process, 6000) == 0


def detach(term):
    term.write(b'\x02d')
    term.until(term.prompt, 10)
    finish(term)


def exercise(root, cwd):
    label = 'test-' + str(os.getpid())
    start = f'tmux -L {label} '
    env = env_for(root, cwd)

    def run(command, shell='bash', expect=0):
        options = ['-N', '-P'] if shell == 'fish' else []
        p = subprocess.run([root / 'bin' / (shell + '.exe'), *options, '-c', start + command],
                           env=env, cwd=cwd, input=b'', capture_output=True, timeout=35,
                           creationflags=subprocess.CREATE_NO_WINDOW)
        if expect is not None:
            assert p.returncode == expect and not p.stderr, (command, p.returncode, p.stdout, p.stderr)
        return p.stdout

    def capture(target='demo:0.0'):
        return run('capture-pane -e -p -t ' + target)

    def dimensions():
        return run("display-message -p -t demo:0.0 '#{pane_width}x#{pane_height}'").strip()

    assert run('-V').strip() == b'tmux 3.8a'
    try:
        # Run two installed interpreters before the tmux client. A missing
        # session connection used to turn socket(AF_UNIX) into EAGAIN.
        script = cwd / 'nested'
        script.write_bytes(b'#!/bin/sh -e\nexec tmux -L "$1" new-session -d -s nested\n')
        for shell in ('bash', 'fish'):
            options = ['-N', '-P'] if shell == 'fish' else []
            cmd = f"bash -c './nested {label}'"
            result = subprocess.run([root / 'bin' / (shell + '.exe'), *options, '-c', cmd],
                                    env=env, cwd=cwd, input=b'', capture_output=True, timeout=35,
                                    creationflags=subprocess.CREATE_NO_WINDOW)
            assert not result.returncode and not result.stderr, (shell, result)
            run('has-session -t nested')
            run('kill-session -t nested')
            eventually(lambda: not in_use(root / 'bin/tmux.nx.dll'), 15)
            print('PASS', shell, 'nested shell session and server cleanup', flush=True)
        term = Terminal(root, cwd, 'bash')
        with term.stack:
            term.send(start + 'new-session -s demo')
            term.until(rb'\[demo\]', 15)
            assert b'/dev/pts/' in run('list-clients')
            term.send('echo "PANE-$TMUX_PANE"')
            term.until(rb'PANE-%0')
            term.send("tmux display-message -p 'ACTIVE#{session_name}-#{pane_id}'")
            term.until(rb'ACTIVEdemo-%0')
            term.send("printf '\\033[31m%s %d\\033[0m\\n' '\u9999\u6e2f' 37")
            term.until('\u9999\u6e2f 37'.encode(), 10)
            first = capture()
            assert re.search(rb'\x1b\[[;0-9]*31m' + '\u9999\u6e2f 37'.encode(), first), first[:350]
            assert dimensions() == b'120x31'
            term.resize(100, 28)
            eventually(lambda: dimensions() == b'100x27')
            term.send('sleep 20 >active')
            active = cwd / 'active'
            eventually(lambda: active.exists() and in_use(active))
            time.sleep(.45)
            term.write(b'\x03')
            eventually(lambda: not in_use(active), 6)
            term.send('echo PANE-RC-$?')
            term.until(rb'PANE-RC-130', 8)
            term.send("PS1='ZS-PANE> ' zsh -f -i")
            term.until(rb'ZS-PANE> ')
            term.send('print -r -- "ZSH-$ZSH_VERSION-$TMUX_PANE"')
            term.until(rb'ZSH-5\.9\.2-%0')
            term.send('exit 0')
            term.send('echo BACK-$((6+9))')
            term.until(rb'BACK-15')
            detach(term)
        print('PASS Bash terminal, Unicode, color, resize, Ctrl+C, detach and shell exit', flush=True)
        # No launching terminal remains. A new Fish client must reach the same server.
        time.sleep(.8)
        assert b'demo:' in run('list-sessions', 'fish')
        assert b'PANE-RC-130' in capture()
        run('split-window -h -t demo:0 -c . /bin/bash -i')
        assert len(run('list-panes').splitlines()) == 2
        run("send-keys -t demo:0.1 'echo RIGHT$((18+2))' Enter")
        eventually(lambda: b'RIGHT20' in capture('demo:0.1'))
        term = Terminal(root, cwd, 'fish')
        with term.stack:
            term.send(start + 'attach -t demo')
            term.until(rb'RIGHT20')
            term.send('echo SECOND$((12+34))')
            term.until(rb'SECOND46')
            run('new-window -n other -t demo:1 /bin/fish -i')
            assert len(run('list-windows').splitlines()) == 2
            time.sleep(.6)
            term.send('echo FISH-(math 12 + 5)')
            term.until(rb'FISH-17')
            assert b'FISH-17' in capture('demo:1.0')
            term.send('exit 0')
            eventually(lambda: len(run('list-windows').splitlines()) == 1)
            run('select-pane -t demo:0.1')
            term.send('exit 0')
            eventually(lambda: len(run('list-panes').splitlines()) == 1)
            term.send('exit 0')
            term.until(term.prompt)
            finish(term)
        print('PASS Fish reattach, split, send-keys, multiple shells and final pane exit', flush=True)
        eventually(lambda: not in_use(root / 'bin/tmux.nx.dll'))
        run('new-session -d -s cleanup "sleep 30 > interrupted"')
        lock = cwd / 'interrupted'
        eventually(lambda: lock.exists() and in_use(lock))
        run('kill-server', 'fish')
        eventually(lambda: not in_use(lock))
        eventually(lambda: not in_use(root / 'bin/tmux.nx.dll'))
        print('PASS explicit server shutdown with a running pane', flush=True)
    finally:
        if in_use(root / 'bin/tmux.nx.dll'):
            run('kill-server', expect=None)
        for file in ('tmux.nx.dll', 'nxworker.exe', 'nxpool.exe', 'bash.exe', 'bash.nx.dll', 'fish.exe', 'fish.nx.dll'):
            eventually(lambda: not in_use(root / 'bin' / file), 15)
    assert not list((root / 'tmp').glob('tmux-*/' + label + '*'))
    print('PASS server, worker, shell, PTY and lock cleanup', flush=True)


if __name__ == '__main__':
    prefix = Path(sys.argv[1]).resolve(strict=True)
    if not __debug__ or prefix.parent != Path.cwd() / 'build' or not prefix.name.startswith('pooltest-'):
        sys.exit('Use a disposable test prefix')
    with tempfile.TemporaryDirectory(dir=prefix / 'tmp', prefix='terminal test ') as tmp:
        exercise(prefix, Path(tmp))
