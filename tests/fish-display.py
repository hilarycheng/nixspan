"""Exercise an interactive Fish launcher twice with a fresh cwd and HOME per call.

The Linux launcher must allocate an SSH PTY and start the packaged profile.
The optional pixel checks run xterm on a new Xvfb server with no desktop access.
"""
from argparse import ArgumentParser
from importlib import import_module
import os
from pathlib import Path
import re
from terminal_display import check_pixels

terminal = import_module('fish-terminal')


def check_reader(launcher):
    tty = terminal.Terminal(launcher)

    def prompt(line=None, expect=None):
        if line is not None:
            tty.send(line)
        data = tty.read_until(terminal.PROMPT, timeout=25)
        if ('⋊>' not in data or re.search(r'Unknown command|Failed to execute|panicked|source: ', data)
                or (expect and not re.search(expect, data))):
            raise RuntimeError(f'Unexpected Fish response. Expected {expect!r}')
        return data

    def verify_cd(target):
        prompt('echo CD=$status; test (pwd) = "' + target + '"; echo MATCH=$status; cd "$base"',
               r'\nCD=0\nMATCH=0\n')

    try:
        prompt()
        prompt('status is-interactive; echo ON=$status FISH=$version; set -g base (pwd); echo BASE=$base',
               r'\nON=0 FISH=4\.9\.3\nBASE=/c/')
        prompt('test (count (ls -A)) = 0; echo EMPTY=$status COLOR=$CLICOLOR', r'\nEMPTY=0 COLOR=1\n')
        os.write(tty.fd, b'cd /c/\t')
        try:
            tty.read_until(rb'(?:^|\s|\x1b\[[\d;]*m)Users/', timeout=10)
        except RuntimeError:
            raise RuntimeError('The /c/ completion menu did not show Users') from None
        prompt('Use\t')
        verify_cd('/c/Users')
        prompt('mkdir "\u9999\u6e2f \u76ee\u9304" "Dotted Dir"; echo NEW=$status', r'\nNEW=0\n')
        for prefix, name in [('\u9999', '\u9999\u6e2f \u76ee\u9304'), ('Dott', 'Dotted Dir')]:
            prompt('cd "$base"/' + prefix + '\t')
            verify_cd('$base/' + name)
        prompt('ls .. >/dev/null 2>&1; echo PARENT=$status', r'\nPARENT=1\n')
        print('PASS Fish /c/ Tab menu, /c/Users, space and Unicode completions, cd, Native confinement', flush=True)

        # Fish compares the bytes before any terminal can interpret ANSI.
        prompt("set text (command ls -d 'Dotted Dir' | cat); test \"$text\" = 'Dotted Dir'; echo PIPE=$status",
               r'\nPIPE=0\n')
        prompt("command ls -d 'Dotted Dir' >? capture; and test (cat capture) = 'Dotted Dir'; echo FILE=$status",
               r'\nFILE=0\n')
        prompt('set -g fish_color_quote magenta; source $NIXSPAN_STYLE; echo QUOTE=$fish_color_quote',
               r'\nQUOTE=magenta\n')
        print('PASS escape-free pipe and redirect, existing Fish color preserved', flush=True)
        tty.exit()
    finally:
        tty.close()


if __name__ == '__main__':
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('launcher', type=Path)
    parser.add_argument('--pixels', action='store_true', help='Also test a real xterm on an isolated X server')
    args = parser.parse_args()
    launch = str(args.launcher.resolve(strict=True))
    check_reader(launch)
    if args.pixels:
        check_pixels(launch, 'fish')
