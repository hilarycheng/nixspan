"""Run the packaged Native GNU Bash in a fresh directory through an SSH PTY.

The optional rendering pass starts a separate xterm on a private Xvfb display.
"""
from argparse import ArgumentParser
from importlib import import_module
import os
from pathlib import Path
import re
import select
from terminal_display import check_pixels

terminal = import_module('fish-terminal')
Terminal, observe = terminal.Terminal, terminal.observe


def interrupt(tty, prompt, observer):
    # Use an explicit separator for terminal markers. Verify the actual space
    # from a two-argument echo separately, before rendering can affect it.
    started = prompt('echo first > pulse.in; tail -f pulse.in > pulse.out & echo "SHELL=$$,HEART=$!"',
                     r'\nSHELL=\d+,HEART=\d+\n')
    shell, heart = map(int, re.search(r'SHELL=(\d+),HEART=(\d+)', started).groups())
    prompt(f'test "$(echo SHELL=$$ HEART=$!)" = "SHELL={shell} HEART={heart}"; echo SPACE=$?',
           r'\nSPACE=0\n')
    prompt('echo second >> pulse.in; jobs -p', rf'\n{heart}\n')
    tty.send('sleep 90 | cat')
    ids = set()
    if observer:
        for _ in range(3):
            active = observe(observer, shell, bash=True)
            if (sorted(name for name, _ in active) == ['bash'] * 4 + ['cat', 'sleep', 'tail']
                    and {('bash', shell), ('bash', heart)} <= active):
                break
        else:
            raise RuntimeError(f'Expected two foreground stages and the heartbeat. Saw {active}')
        ids = {pid for _, pid in active}
        background = {('bash', shell), ('bash', heart)} | {p for p in active if p[0] == 'tail'}
    else:
        select.select([], [], [], 1)
    os.write(tty.fd, b'\x03')
    prompt()
    check = 'echo INT=$? "${PIPESTATUS[*]}" SAME=$$; jobs -p'
    expected = rf'\nINT=130 130 130 SAME={shell}\n{heart}\n'
    prompt(check, expected)
    if observer and observe(observer, shell, ids) != background:
        raise RuntimeError('A foreground stage survived or the heartbeat was lost')
    # Interrupt a foreground stage waiting for cooked console input.
    for pipeline in ('cat', 'cat | cat'):
        tty.send(pipeline)
        select.select([], [], [], 0.4)
        for marker in ('INPUT-\u9999\u6e2f', 'SECOND-\u7e41\u4e2d'):
            tty.send(marker)
            # Require both the keyboard echo and the pipeline output before
            # the next input. A serialized channel would stall here.
            tty.read_until((marker + r'\r?\n' + marker + r'\r?\n').encode(), timeout=5)
        os.write(tty.fd, b'\x03')
        prompt()
        stages = ' 130' * (pipeline.count('|') + 1)
        prompt(check, rf'\nINT=130{stages} SAME={shell}\n{heart}\n')
    for eof in (b'\x1a\r', b'\x04\r'):
        tty.send('cat | cat')
        select.select([], [], [], 0.4)
        tty.send('EOF-test')
        tty.read_until(rb'EOF-test\r?\nEOF-test\r?\n', timeout=5)
        os.write(tty.fd, eof)
        prompt()
        prompt(check, rf'\nINT=0 0 0 SAME={shell}\n{heart}\n')
    print('PASS Ctrl+Z and Ctrl+D with Enter produce EOF in cooked input', flush=True)
    prompt('echo third >> pulse.in; sleep 2; cat pulse.out', r'\nfirst\nsecond\nthird\n')
    prompt('echo back | grep back | cat; echo AGAIN="${PIPESTATUS[*]}"', r'\nback\nAGAIN=0 0 0\n')
    print('PASS foreground interrupts, console input, stage statuses, same Bash and separate heartbeat', flush=True)
    tty.exit()
    if observer:
        if observe(observer, shell, ids):
            raise RuntimeError('A tested process survived normal exit')
        print('PASS Windows process cleanup', flush=True)


def check_reader(launcher, observer, fd_test=False):
    tty = Terminal(launcher)

    def prompt(line=None, expect=None):
        if line is not None:
            tty.send(line)
        data = tty.read_until(rb'\x1b\[(?:0)?m ?\$', timeout=25)
        if 'bash-5.3' not in data or (expect and not re.search(expect, data)):
            raise RuntimeError(f'Expected {expect!r} after {line!r}. Received {data!r}')
        return data

    try:
        prompt()
        prompt('base=$PWD; echo "$BASH_VERSION $- $PWD"; command -v cat',
               r'\n5\.3\.20\(1\)-release [a-zA-Z]*i[a-zA-Z]* /c/[^\n]+\n/bin/cat\n')
        initial = 'fd-test.exe' if fd_test else ''
        prompt(f'test "$(ls -A)" = "{initial}" && mkdir "\u9999\u6e2f \u76ee\u9304" "Dotted Dir"; echo NEW=$?', r'\nNEW=0\n')
        if fd_test:
            probe = './fd-test.exe --tty-reader'
            for command in (f'{probe} input', f'{probe} output </dev/null',
                            f'echo pipe | {probe} output', f'{probe} alias 3<&0 </dev/null',
                            f'{probe} cloexec'):
                prompt(command + '; echo FDS=$?', r'\nFDS=0\n')
            print('PASS terminal input event follows dup, pipe, close and FD_CLOEXEC', flush=True)
        # Type an extra CJK scalar, erase it, and check the executed command.
        prompt('echo \u9999\u6e2f\u6e2c\x7f', '\\n\u9999\u6e2f\\n')
        for prefix, name in [('\u9999', '\u9999\u6e2f \u76ee\u9304'), ('Dott', 'Dotted Dir')]:
            prompt('cd ' + prefix + '\t')
            prompt('echo CD=$?; test "$(pwd)" = "$base/' + name + '"; echo MATCH=$?; cd "$base"',
                   r'\nCD=0\nMATCH=0\n')
        prompt('echo SESSION-HISTORY', r'\nSESSION-HISTORY\n')
        prompt('\x1b[A', r'\nSESSION-HISTORY\n')
        prompt("specword () { echo \"WORD=$1\"; }; complete -W 'branch-ready other' specword; echo DEF=$?",
               r'\nDEF=0\n')
        prompt('specword br\t', r'\nWORD=branch-ready\n')
        print('PASS GNU Bash, prompt, history, UTF-8 erase, programmable and directory Tab, cd', flush=True)

        prompt('echo MATCHED | gr\tMATCH; echo TAB=$?', r'\nMATCHED\nTAB=0\n')
        prompt('echo DIRECTORY | /bin/gr\tDIR; echo ABS=$?', r'\nDIRECTORY\nABS=0\n')
        prompt('compgen -c gr; compgen -f /bin/gr; echo /bin/gr*',
               r'\ngrep\n/bin/grep\n/bin/grep\n')
        print('PASS command Tab and executable-only /bin listing', flush=True)
        prompt('echo READY | grep READY | cat; echo RC=$?', r'\nREADY\nRC=0\n')
        prompt('echo READY | grep absent; echo RC=$?', r'\nRC=1\n')
        prompt('false | true; echo OFF=$? "${PIPESTATUS[*]}"', r'\nOFF=0 1 0\n')
        prompt('set -o pipefail; echo ready | grep absent | cat; echo ON=$? "${PIPESTATUS[*]}"',
               r'\nON=1 0 1 0\n')
        prompt('(exit 17) | (exit 23) | true; echo LAST=$? "${PIPESTATUS[*]}"; set +o pipefail',
               r'\nLAST=23 17 23 0\n')
        prompt('(exit 28) & bg=$!; wait "$bg"; echo WAIT=$?', r'\nWAIT=28\n')
        print('PASS GNU Bash per-stage status, pipefail and background wait', flush=True)
        prompt("test \"$(command ls -d 'Dotted Dir' | cat)\" = 'Dotted Dir'; echo PIPE=$?", r'\nPIPE=0\n')
        prompt("command ls -d 'Dotted Dir' > capture; read -r name < capture; "
               "test \"$name\" = 'Dotted Dir'; echo FILE=$?", r'\nFILE=0\n')
        prompt('set -C; echo wrong > capture; echo OVERWRITE=$?; cat capture',
               r'\nOVERWRITE=1\nDotted Dir\n')
        muted = prompt('command echo HIDDEN >/dev/null && cat </dev/null; echo NULL=$?', r'\nNULL=0\n')
        if '\nHIDDEN\n' in muted or 'Permission denied' in muted:
            raise RuntimeError('Unexpected output from /dev/null')
        prompt('bash -c "exit 37" 2>/dev/null; echo INNER=$?', r'\nINNER=37\n')
        print('PASS Native pipeline, exit status, real /dev/null redirects, plain output and noclobber', flush=True)

        prompt('ls ..; echo PARENT=$?', r'Permission denied\nPARENT=1\n')
        prompt('cd ..; echo ESCAPE=$?; test "$PWD" = "$base"; echo SAME=$?',
               r'Permission denied\nESCAPE=1\nSAME=0\n')
        prompt('test -x /bin/bash; echo X=$?; test -w /bin/bash; echo W=$?; test -r /bin/bash; echo R=$?',
               r'\nX=0\nW=1\nR=1\n')
        prompt('cat /bin/bash; echo READ=$?', r'Permission denied\nREAD=1\n')
        prompt('ls /bin; echo EXTERNAL=$?', r'Permission denied\nEXTERNAL=1\n')
        prompt('test -x /bin/../bash; echo EXEC=$?', r'\nEXEC=1\n')
        prompt("bash -c 'echo NESTED | grep NES | cat'; echo CHILD=$?", r'\nNESTED\nCHILD=0\n')
        prompt('test -x /bin/' + 'n' * 69 + '; echo LONG=$?', r'\nLONG=1\n')
        prompt('test -x /bin/cat:other; echo ADS=$?', r'\nADS=1\n')
        print('PASS Native boundary, nested shell and executable-only /bin lookup', flush=True)

        os.write(tty.fd, b'echo CANCELLED\x03')
        if '\nCANCELLED\n' in prompt():
            raise RuntimeError('A cancelled command ran')
        prompt('echo SURVIVED=$?', r'\nSURVIVED=130\n')
        print('PASS Ctrl+C while editing, status 130 and same shell', flush=True)
        interrupt(tty, prompt, observer)
    finally:
        tty.close()


if __name__ == '__main__':
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('launcher', type=Path)
    parser.add_argument('--observer', help='Use this separate Windows SSH entry to verify process lifetimes')
    parser.add_argument('--fd-test', action='store_true', help='Expect only the Native fd-test.exe in the starting directory')
    parser.add_argument('--pixels', action='store_true', help='Also check actual xterm glyph colors on Xvfb')
    args = parser.parse_args()
    launch = str(args.launcher.resolve(strict=True))
    check_reader(launch, args.observer, args.fd_test)
    if args.pixels:
        check_pixels(launch, 'bash')
