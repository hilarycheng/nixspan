"""Exercise the upstream Fish reader and executor through a real SSH PTY.

Pass a launcher for an interactive private Fish session. The optional observer
runs Windows PowerShell through a second connection to the same ordinary user.
"""
import argparse
import errno
import os
import pty
import re
import secrets
import select
import signal
import subprocess
import termios
import time


class Terminal:
    def __init__(self, launcher):
        self.pid, self.fd = pty.fork()
        if not self.pid:
            termios.tcsetwinsize(0, (32, 160))
            os.environ['TERM'] = 'xterm-256color'
            os.execvp(launcher, [launcher])
        self.pending = b''

    def send(self, command):
        data = command.encode() + b'\r'
        while data:
            data = data[os.write(self.fd, data):]

    def read_until(self, pattern, timeout=15):
        deadline = time.monotonic() + timeout
        while len(self.pending) < 1024 * 1024:
            match = re.search(pattern, self.pending)
            if match:
                data, self.pending = self.pending[:match.end()], self.pending[match.end():]
                # Strip VT decorations only after finding the complete prompt.
                return re.sub(rb'\x1b(?:\[[0-?]*[ -/]*[@-~]|\][^\x1b\x07]*(?:\x07|\x1b\\))',
                              b'', data).replace(b'\r', b'').decode('utf-8', 'replace')
            left = deadline - time.monotonic()
            if left <= 0 or not select.select([self.fd], [], [], left)[0]:
                break
            try:
                chunk = os.read(self.fd, 65536)
            except OSError as exc:
                if exc.errno != errno.EIO:
                    raise
                break
            if not chunk:
                break
            self.pending += chunk
        raise RuntimeError(f'Missing {pattern!r}. Last terminal bytes {self.pending[-500:]!r}')

    def command(self, line, expect=None):
        self.send(line)
        data = self.read_until(rb'NS_READY_[0-9]+>')
        if expect and not re.search(expect, data):
            raise RuntimeError(f'Expected {expect!r} after {line!r}. Received {data!r}')
        return data

    def close(self):
        os.close(self.fd)
        if self.pid:
            # Only the local SSH child is ours. Never kill a Windows process by PID.
            try:
                os.kill(self.pid, signal.SIGHUP)
            except ProcessLookupError:
                pass
            os.waitpid(self.pid, 0)

    def exit(self, expected=0, *, marker=None):
        self.send(f'exit {expected}')
        if marker:
            self.read_until(marker, timeout=12)
        until = time.monotonic() + 12
        reply = b''
        confirmed = False
        while time.monotonic() < until:
            if select.select([self.fd], [], [], 0.2)[0]:
                try:
                    chunk = os.read(self.fd, 65536)
                except OSError as exc:
                    if exc.errno != errno.EIO:
                        raise
                    chunk = b''
                # The background job warning can redraw a prompt across reads.
                reply = (reply + chunk)[-1024:]
                if not confirmed and re.search(rb'NS_READY_\d+>', reply):
                    self.send(f'exit {expected}')
                    confirmed = True
            done, status = os.waitpid(self.pid, os.WNOHANG)
            if done:
                self.pid = 0
                code = os.waitstatus_to_exitcode(status)
                if code != expected and not (marker and code == 0):
                    raise RuntimeError(f'Shell exited with {code}, expected {expected}')
                return
        raise RuntimeError(f'The shell did not exit. Last terminal bytes {reply[-300:]!r}')


def observe(connect, shell, ids=None, *, bash=False):
    # Restrict discovery to this installation or the exact PIDs already observed.
    if ids:
        script = f'Get-Process -Id {",".join(map(str, ids))} -ErrorAction SilentlyContinue'
    elif bash:
        script = (
            f'$base=Split-Path -Parent (Get-Process -Id {shell}).Path; '
            'Get-Process -Name bash,sleep,cat,tail -ErrorAction SilentlyContinue | '
            "Where-Object { $_.Path -eq ($base + '\\' + $_.Name + '.exe') }"
        )
    else:
        script = (
            f'$base=Split-Path -Parent (Get-Process -Id {shell}).Path; '
            'Get-Process -Name fish,sleep,cat,tail,git -ErrorAction SilentlyContinue | '
            'Where-Object { $_.Path -eq ($base + \'\\fish.exe\') -or '
            '$_.Path -eq ($base + \'\\interop\\git\\ucrt64\\bin\\git.exe\') -or '
            '$_.Path -eq ($base + \'\\sbase\\\' + $_.Name + \'.exe\') }'
        )
    script += " | ForEach-Object { '{0} {1}' -f $_.Name,$_.Id }; exit 0"
    result = subprocess.run([connect, f'powershell.exe -NoProfile -NonInteractive -Command "{script}"'],
                            check=True, timeout=25, capture_output=True)
    return {(name, int(pid)) for name, pid in
            re.findall(r'(?m)^(fish|bash|cat|sleep|tail|git) (\d+)\r?$', result.stdout.decode())}


PROMPT = rb'\x1b\]133;B(?:\x07|\x1b\\)'


def exercise_theme(tty, observer, light):
    """The launcher must provide a disposable empty directory and a private HOME."""
    def prompt(line=None, expected=None):
        if line is not None:
            tty.send(line)
        data = tty.read_until(PROMPT, timeout=35)
        if ('⋊>' not in data or re.search(r'Unknown command|Failed to execute|panicked', data)
                or (expected and not re.search(expected, data))):
            raise RuntimeError(f'Unexpected prompt after {line!r}: {data[-600:]!r}')
        return data

    prompt()
    ready = prompt('status is-interactive; echo READY=$status SHELL=$fish_pid VERSION=$version; pwd',
                   'READY=0 SHELL=\\d+ VERSION=4\\.9\\.3\\n/[a-z]/.+/\u9999\u6e2f git\\n')
    shell = int(re.search(r'SHELL=(\d+)', ready)[1])
    if light:
        prompt('functions --details fish_prompt', r'/prompt\.fish\n')
    else:
        prompt('functions --details fish_prompt', r'/omf/themes/default/functions/fish_prompt\.fish\n')
        prompt('omf.command ls; omf --version', r'\nlist\nOh My Fish version [^\n]+\n')
    prompt('set files (ls -A); echo TREE=$status COUNT=(count $files)', r'TREE=0 COUNT=0\n')
    prompt('git rev-parse --git-dir >/dev/null 2>&1; echo OUTSIDE=$status', r'OUTSIDE=128\n')
    prompt('echo edix\x7fting', r'\nediting\n')
    prompt('\x1b[A', r'\nediting\n')
    prompt('echo first >? completed.txt; echo NEW=$status', r'NEW=0\n')
    prompt('cat compl\t', r'\nfirst\n')
    theme = 'Lightweight' if light else 'Oh My Fish'
    print(f'PASS {theme} prompt, interactive editing, history recall and tab completion', flush=True)
    prompt('git init -q -b test-prompt; echo INIT=$status', r'INIT=0\n.* on test-prompt')
    prompt('git add -- completed.txt; echo ADD=$status', r'ADD=0\n')
    clean = prompt('git -c user.name=Nixspan -c user.email=test@example.invalid commit -q -m first; echo SAVE=$status',
                   r'SAVE=0\n.* on test-prompt')
    if '⨯' in clean.rsplit('\n', 1)[-1]:
        raise RuntimeError('Clean repository marked dirty')
    prompt('git log -1 --oneline; echo LOG=$status', r'\n[0-9a-f]{7,} .*first\nLOG=0\n')
    prompt('git status --short --branch; echo CLEAN=$status', r'\n## test-prompt\nCLEAN=0\n')
    if light:
        hidden = prompt('set -g NIXSPAN_GIT_PROMPT 0; git branch --show-current', r'\ntest-prompt\n')
        if ' on test-prompt' in hidden.rsplit('⋊>', 1)[-1]:
            raise RuntimeError('The disabled Git prompt still shows the branch')
        prompt('set -g NIXSPAN_GIT_PROMPT 1', r'\n.* on test-prompt')
        if ' on test-prompt' in prompt('set -e NIXSPAN_GIT_PROMPT').rsplit('⋊>', 1)[-1]:
            raise RuntimeError('Erasing the opt-in should turn off Git lookup')
        prompt('set -g NIXSPAN_GIT_PROMPT 1', r'\n.* on test-prompt')
        print('PASS session Git prompt off and on in the same working tree', flush=True)
    prompt('echo changed >> completed.txt; git diff --quiet; echo DIRTY=$status',
           r'DIRTY=1\n.* on test-prompt .*⨯')
    prompt('git status --short | grep -F completed.txt; echo PIPE=$pipestatus',
           r'\n M completed.txt\nPIPE=0 PIPE=0\n')
    print('PASS Git for Windows, clean and dirty branch prompts and Native grep', flush=True)
    if 'PORT=0\n' in prompt('command -q awk; echo PORT=$status'):
        prompt('printf "\u9999\u6e2f 4\\nHK 8\\n\u9999\u6e2f 11\\n" | awk \'$1=="\u9999\u6e2f"{s+=$2} END{print "\u9999\u6e2f",s}\'; echo A=$pipestatus',
               '\\n\u9999\u6e2f 15\\nA=0 A=0\\n')
        prompt('awk \'BEGIN{print "\u4e2d\u6587 pipe"}\' | cat; echo A=$pipestatus', '\\n\u4e2d\u6587 pipe\\nA=0 A=0\\n')
        tty.send("""awk 'BEGIN{print "WAIT" "2026"; fflush()} {print "READ=" length($0) ":" $0 "."; exit}'""")
        tty.read_until(rb'WAIT2026')
        prompt('\u9999\u6e2f', '\\nREAD=2:\u9999\u6e2f\\.\\n')
        print('PASS Awk UTF-8 console input, output and Native pipe', flush=True)
    if observer:
        tty.send('sleep 90 | git check-ignore --stdin')
        # The observer opens a different connection. It can arrive before
        # the reader dispatches the command on the terminal connection.
        for _ in range(3):
            procs = observe(observer, shell)
            if len(procs) == 3 and {a for a, _ in procs} == {'fish', 'sleep', 'git'} and ('fish', shell) in procs:
                break
        else:
            raise RuntimeError(f'Missing client pipeline {procs}')
        os.write(tty.fd, b'\x03')
        prompt()
        prompt('echo INT=$pipestatus; echo ALIVE=$fish_pid', rf'INT=130 INT=130\nALIVE={shell}\n')
        ids = [pid for _, pid in procs]
        if observe(observer, shell, ids) != {('fish', shell)}:
            raise RuntimeError('Client pipeline cleanup failed')
        print('PASS mixed Native and Windows foreground interrupt', flush=True)
    tty.exit()
    if observer and observe(observer, shell, ids):
        raise RuntimeError('A tested client process remained after exit')


def exercise(tty, observer):
    initial = tty.read_until(PROMPT, timeout=35)
    if re.search(r'Unknown command|Failed to execute|panicked', initial):
        raise RuntimeError(f'Unexpected error at the default prompt {initial!r}')
    first = tty.command("function fish_prompt; printf 'NS_READY_%s>' $fish_pid; end")
    shell = int(re.search(r'NS_READY_(\d+)>', first)[1])
    tty.command('status is-interactive; echo ACTIVE=$status VERSION=$version; pwd',
                r'ACTIVE=0 VERSION=4\.9\.3\n/[a-z]/')
    tty.command('cd (pwd); and ls; echo PLAIN=$status; ls .; echo DOT=$status',
                r'PLAIN=0(?:.|\n)*DOT=0')
    details = tty.command('ls -la; echo LONG=$status', r'LONG=0')
    if 'Permission denied' in details or re.search(r'(?m)^d[-]{9} .* \.\.$', details):
        raise RuntimeError(f'Unexpected confined parent or error {details!r}')
    tty.command('ls ..; echo PARENT=$status', r'ls: lstat \.\.: Permission denied\nPARENT=1')
    tty.command("printf '%s\\n' skip \u9999\u6e2f | cat | grep \u9999\u6e2f; echo RESULT=$pipestatus",
                '\\n\u9999\u6e2f\\nRESULT=0 RESULT=0 RESULT=0')
    tty.command('echo fail | grep absent; echo NO_MATCH=$pipestatus',
                r'NO_MATCH=0 NO_MATCH=1')
    print(f'PASS Fish {shell} default prompt, input, Unix cwd, ls, confinement and pipelines', flush=True)

    # The command names and argument values are generated here. No user file is overwritten.
    name = 'ns-heartbeat-' + secrets.token_hex(8)
    tty.command(f'echo first >? {name}.in; and tail -f {name}.in >? {name}.out &')
    started = tty.command('echo HEART=$last_pid; jobs -p', r'HEART=\d+')
    heartbeat = int(re.search(r'HEART=(\d+)', started)[1])
    tty.command(f'echo second >> {name}.in')
    tty.send('sleep 90 | cat')
    if observer:
        procs = observe(observer, shell)
        active = {pid for app, pid in procs if app in ('sleep', 'cat')}
        if (('fish', shell) not in procs or ('tail', heartbeat) not in procs or
                len(active) != 2 or {a for a, _ in procs} != {'fish', 'tail', 'sleep', 'cat'}):
            raise RuntimeError(f'Expected one foreground pair and a live background job. Got {procs}')
        print('PASS simultaneous processes', sorted(procs), flush=True)
    else:
        select.select([], [], [], 1)
    os.write(tty.fd, b'\x03')
    tty.read_until(rb'NS_READY_[0-9]+>')
    tty.command('echo INTERRUPT=$pipestatus; echo ALIVE=$fish_pid',
                rf'INTERRUPT=130 INTERRUPT=130\nALIVE={shell}')
    tty.command('jobs -p', rf'\n{heartbeat}\n')
    tty.command(f'echo third >> {name}.in; sleep 2; cat {name}.out', r'\nfirst\nsecond\nthird\n')
    tty.command('echo ready | cat | grep ready; echo AGAIN=$pipestatus', r'AGAIN=0 AGAIN=0 AGAIN=0')
    if observer:
        ids = [shell, heartbeat, *active]
        alive = observe(observer, shell, ids)
        if alive != {('fish', shell), ('tail', heartbeat)}:
            raise RuntimeError(f'Unexpected survivors {alive}')
    print('PASS Ctrl+C, both stage statuses, same Fish and independent heartbeat', flush=True)
    tty.command(f'command rm {name}.in {name}.out; echo CLEAN=$status', r'CLEAN=0')
    tty.exit()
    if observer and observe(observer, shell, ids):
        raise RuntimeError('A tested process remained after exit')
    print('PASS normal exit' + (' and Windows process cleanup' if observer else ''))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('launcher')
    parser.add_argument('--observer')
    themes = parser.add_mutually_exclusive_group()
    themes.add_argument('--omf', action='store_true', help='Test the default Oh My Fish theme in a fresh fixture')
    themes.add_argument('--light', action='store_true', help='Test the lightweight prompt in a fresh fixture')
    args = parser.parse_args()
    terminal = Terminal(args.launcher)
    try:
        if args.omf or args.light:
            exercise_theme(terminal, args.observer, args.light)
        else:
            exercise(terminal, args.observer)
    finally:
        terminal.close()
