"""Exercise an interactive Fish launcher twice with a fresh cwd and HOME per call.

The Linux launcher must allocate an SSH PTY and start the packaged profile.
The optional pixel checks run xterm on a new Xvfb server with no desktop access.
"""
from argparse import ArgumentParser
from importlib import import_module
import os
from pathlib import Path
import re
import subprocess
import sys
import time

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


def rows(window):
    from PIL import ImageGrab
    display = ImageGrab.grab(xdisplay=os.environ['DISPLAY'])
    pixels = display.load()
    width, height = window
    # xterm has 20 rows with a two-pixel internal border on each edge.
    cell = (height - 4) // 20
    lines = [{} for _ in range(20)]
    # Look for actual ink, allowing antialiasing and bold ANSI variants.
    # Retain only the colored glyph positions. No screenshots leave Xvfb.
    start = 2
    for y in range(start, min(display.height, start + 20 * cell)):
        if (y - start) % cell < 2:
            continue  # Ignore the bottom of a preceding block cursor.
        ink = lines[(y - start) // cell]
        for x in range(1, min(display.width, width)):
            r, g, b = pixels[x, y][:3]
            if min(r, g, b) > 205:
                color = 'white'
            elif g > 166 and b > 172 and r < 24 and abs(g - b) < 48:
                color = 'cyan'
            elif r > 207 and g > 150 and b < 21:
                color = 'yellow'
            elif g > 202 and 64 <= b <= 110 and r < 50:
                color = 'green'
            elif b > 240 and 105 < g <= 174 and 24 < r <= 80:
                color = 'blue'
            elif r > 206 and b < 75 and g < 72:
                color = 'red'
            else:
                continue
            ink.setdefault(color, []).append(x)
    while lines and not lines[-1]:
        lines.pop()
    return [{k: v for k, v in row.items() if len(v) >= 6} for row in lines]


def render(launcher):
    def xdo(*args):
        return subprocess.check_output(['xdotool', *args], timeout=10).decode().strip()

    def type_text(text):
        xdo('type', '--delay', '6', '--', text)

    def await_pixels(label, predicate):
        until = time.monotonic() + 16
        while time.monotonic() < until:
            if proc.poll() is not None:
                raise RuntimeError('xterm exited during ' + label)
            lines = rows(size)
            if predicate(lines):
                return lines
            time.sleep(.08)
        raise RuntimeError(f'{label} failed. Rendered colors {[sorted(row) for row in lines]}')

    def ordered(row, *names):
        return all(n in row for n in names) and all(
            max(row[a]) < min(row[b]) for a, b in zip(names, names[1:]))

    def normal(row):
        return set(row) == {'white'} and len(row['white']) >= 30

    # Use a known ANSI palette and a real terminal, independent of desktop settings.
    title = 'Nixspan-isolated-test'
    args = ['xterm', '-b', '2', '-geometry', '100x20+0+0', '-fa', 'DejaVu Sans Mono', '-fs', '14',
            '-fg', '#ececec', '-bg', '#101010', '+sb', '-u8', '-title', title,
            '-xrm', 'XTerm*allowTitleOps: false']
    palette = ('101010', 'e23131', '28a83f', 'f9c300', '2680ff', 'ac4fdc', '00c5d4', 'ececec',
               '808080', 'f93e47', '27fb66', 'ffff00', '48a7ff', 'fe65c6', '28fbfa', 'ffffff')
    for i, rgb in enumerate(palette):
        args.extend(['-xrm', f'XTerm*color{i}: #{rgb}'])
    proc = subprocess.Popen([*args, '-e', launcher])
    try:
        win = xdo('search', '--sync', '--onlyvisible', '--name', f'^{title}$').splitlines()[0]
        xdo('windowfocus', '--sync', win)
        geometry = dict(line.split('=', 1) for line in xdo('getwindowgeometry', '--shell', win).splitlines())
        size = int(geometry['WIDTH']), int(geometry['HEIGHT'])
        await_pixels('prompt', lambda a: len(a) == 1 and ordered(a[0], 'cyan', 'white'))
        type_text("echo 'QUOTE' ARG")
        await_pixels('syntax', lambda a: len(a) == 1 and 'green' in a[0] and 'yellow' in a[0]
                     and max(a[0]['green']) < min(a[0]['yellow']) < max(a[0].get('cyan', [-1])))
        xdo('key', 'Return')
        await_pixels('output reset', lambda a: len(a) == 3 and normal(a[1]) and 'cyan' in a[2])
        print('PASS rendered prompt, command, quote, parameter and reset', flush=True)
        type_text('mkdir BlueDirectory; command ls; echo AFTER')
        xdo('key', 'Return')
        await_pixels('Native ls and reset', lambda a: len(a) == 6 and set(a[3]) == {'blue'}
                     and normal(a[4]) and 'cyan' in a[5])
        type_text('NO_COLOR=1 ls; TERM=dumb ls; command ls | cat')
        xdo('key', 'Return')
        await_pixels('plain output', lambda a: len(a) == 10 and all(normal(row) for row in a[6:9])
                     and 'cyan' in a[9])
        print('PASS rendered Native directory, reset, NO_COLOR, dumb terminal and pipe', flush=True)
        type_text('exit 0')
        xdo('key', 'Return')
        if proc.wait(timeout=15):
            raise RuntimeError('The interactive launcher reported failure')
    finally:
        if proc.poll() is None:
            proc.terminate()
            proc.wait(timeout=10)


if __name__ == '__main__':
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('launcher', type=Path)
    parser.add_argument('--pixels', action='store_true', help='Also test a real xterm on an isolated X server')
    args = parser.parse_args()
    launch = str(args.launcher.resolve(strict=True))
    check_reader(launch)
    if args.pixels:
        # Only this child has keyboard automation. It starts on its own X server.
        run = "import runpy,sys; runpy.run_path(sys.argv[1])['render'](sys.argv[2])"
        subprocess.run(['xvfb-run', '-a', '-s', '-screen 0 1400x720x24 -nolisten tcp',
                        sys.executable, '-B', '-c', run, str(Path(__file__).resolve()), launch],
                       cwd=Path(__file__).parent, check=True, timeout=120)
