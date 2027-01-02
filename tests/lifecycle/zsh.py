"""Run installed Zsh in each interactive Windows shell and in redirected jobs."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, str(Path(__file__).resolve().parent))
from interrupt import K, Terminal, env_for, in_use


def scripts(root, cwd, shell):
    args = [root / 'bin' / (shell + '.exe')]
    if shell == 'fish':
        args.extend(['-N', '-P'])
    (cwd / 'sample-data').write_bytes(b'ABCD\n')
    (cwd / 'from file.zsh').write_text('''set -e
[[ $ZSH_VERSION == 5.9.2 && $+commands[cat] == 1 ]]
[[ $(whence -p cat) == /bin/cat ]]
[[ ${#:-\u9999\u6e2f} == 2 ]]
print -r -- "${(U)1}"
zmodload zsh/stat zsh/mathfunc zsh/regex zsh/system zsh/zselect
[[ -n $(zstat +size sample-data) ]]
print -r -- $((int(sqrt(81))))
[[ abc47 =~ ^abc[[:digit:]]+$ ]]
print -rl -- sample-*
cat sample-data | tr A-Z a-z
print "${pipestatus[*]}"
value=$(cat sample-data)
print -r -- "$value"
unsetopt BG_NICE
sleep 0.1 & child=$!
wait $child
print DONE
''', encoding='utf-8', newline='\n')
    p = subprocess.run([*args, '-c', "zsh -f 'from file.zsh' 'hello \u9999\u6e2f'"], cwd=cwd,
                       env=env_for(root, cwd), creationflags=subprocess.CREATE_NO_WINDOW,
                       input=b'', capture_output=True, timeout=20)
    if p.returncode or p.stderr:
        detail = p.stderr.decode('utf-8', 'replace').strip()
        raise AssertionError(f'{shell} -> zsh script exit {p.returncode}, stderr={detail[:320]!r}, '
                             f'stdout tail={p.stdout[-60:]!r}')
    assert p.stdout.splitlines() == ['HELLO \u9999\u6e2f'.encode(), b'9', b'sample-data', b'abcd',
                                    b'0 0', b'ABCD', b'DONE'], p.stdout


def until_file(path, expected, timeout=5):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        if path.exists() and in_use(path) == expected:
            return
        time.sleep(.025)
    raise AssertionError((path, expected))


def clean(text):
    assert not re.search(rb"zsh:|locking failed|can't set tty pgrp|comp(init|def|audit):|\.zshrc:", text), text[-750:]


def prompt(term):
    text, match = term.until(rb'ZSH_READY[%#]>|' + term.prompt, 14)
    assert match != term.prompt, text[-450:]
    clean(text)
    # ConPTY can display the prompt before ZLE switches from cooked to raw input.
    time.sleep(.15)
    return text


def start(root, cwd, shell):
    term = Terminal(root, cwd, shell)
    try:
        term.send('ZDOTDIR=. zsh -i')
        data = prompt(term)
        result = re.search(rb'RC-yes-on-on-([0-9]+)-END', data)
        assert result and int(result[1]) > 1000, data[-440:]
        return term
    except BaseException:
        term.stack.close()
        raise


def finish(term):
    term.send('exit 0')
    out = term.until(term.prompt)[0]
    assert b'failed' not in out and b'zsh:' not in out, out[-440:]
    term.send('exit 0')
    assert K.WaitForSingleObject(term.process, 6000) == 0


def interactive(root, cwd, shell):
    (cwd / '.zshenv').write_bytes(b'NX_RC=yes\n')
    (cwd / '.zshrc').write_bytes((root / 'home/.zshrc').read_bytes() + b"""
PROMPT='ZSH_READY%#>'
print -r -- RC-$NX_RC-$options[zle]-$options[monitor]-${#_comps}-END
""")
    term = start(root, cwd, shell)
    with term.stack:
        term.write(b'cat sample-d\t\r')
        assert b'ABCD' in prompt(term)
        term.send('autoload -Uz compaudit; compaudit; print AUDIT-$?')
        assert b'AUDIT-0' in prompt(term)
        term.send('unsetopt BG_NICE; sleep .25 & pid=$!; wait $pid; print WAIT-$?')
        assert b'WAIT-0' in prompt(term)
        for seq, command in enumerate(('sleep 20', 'cat', 'sleep 20 | cat')):
            path = cwd / f'active-{seq}'
            term.send(command + ' > ' + path.name)
            until_file(path, True)
            # Give the child time to enter its wait or read after opening stdout.
            time.sleep(.45)
            if command == 'cat':
                term.send('input-before-cancel')
                end = time.monotonic() + 5
                while not path.stat().st_size and time.monotonic() < end:
                    time.sleep(.01)
                assert path.read_bytes() == b'input-before-cancel\n'
            term.write(b'\x03')
            prompt(term)
            until_file(path, False)
            term.send('print -r -- INTERRUPTED-$?-$options[monitor]')
            output = prompt(term)
            assert b'INTERRUPTED-130-on' in output, (shell, command, output[-400:])
        term.send('print history-' + shell)
        assert b'history-' + shell.encode() in prompt(term)
        finish(term)
    history = cwd / '.zsh_history'
    assert b'print history-' + shell.encode() in history.read_bytes()
    assert not list(cwd.glob('.zsh_history.*'))


def launcher(root, shell):
    """Start the actual .cmd, including the user's default prompt and settings."""
    zprompt = rb'nixspan:~%'
    parent = rb'\xe2\x8b\x8a> ~' if shell == 'fish' else rb'\$'
    term = Terminal(root, root, shell, command=[os.environ['COMSPEC'], '/d', '/c', shell + '.cmd'],
                    ready=zprompt if shell == 'zsh' else parent)
    with term.stack:
        clean(term.startup)
        if shell != 'zsh':
            term.send('zsh' if shell == 'fish' else 'zsh -i')
            clean(term.until(zprompt, 25)[0])

        def check(keys, expected):
            time.sleep(.12)
            term.write(keys + b'\r')
            text = term.until(zprompt)[0]
            clean(text)
            assert expected in text.splitlines(), (shell, keys, text[-500:])

        check(b'print READY-$USERNAME-$options[monitor]-$options[zle]', b'READY-nixspan-on-on')
        check(b'print -r -- A | read v; print PIPE-$v', b'PIPE-A')
        check(b'HOME\x1b[Hprint \x1b[F-END', b'HOME-END')
        check(b'SS3\x1bOHprint \x1bOF-END', b'SS3-END')
        check(b'CTRL\x01print \x05-END', b'CTRL-END')
        check(b'print DELXETE\x1b[D\x1b[D\x1b[D\x1b[D\x1b[3~', b'DELETE')
        check(b'print drop-me\x17WRITTEN', b'WRITTEN')
        check(b'print NEXT\x01\x1b[1;5CWORD-', b'WORD-NEXT')
        check(b'print BACK\x1b[1;5DGO-', b'GO-BACK')
        check(b'print OLD\x15print NEW-$((6*7))', b'NEW-42')
        check(b'\x1b[A', b'NEW-42')
        check(b'\x12NEW-\x1b[F', b'NEW-42')
        check(b'cat /etc/nixspan.con\t', b'home = /home')
        term.send('exit 0')
        if shell != 'zsh':
            clean(term.until(parent)[0])
            term.send('exit 0')
        assert K.WaitForSingleObject(term.process, 6000) == 0


def shared_history(root, cwd):
    (cwd / '.zshenv').write_bytes(b'NX_RC=yes\n')
    (cwd / '.zshrc').write_bytes((root / 'home/.zshrc').read_bytes() + b"""
setopt appendhistory
PROMPT='ZSH_READY%#>'
print -r -- RC-$NX_RC-$options[zle]-$options[monitor]-${#_comps}-END
""")
    left = start(root, cwd, 'fish')
    with left.stack:
        right = start(root, cwd, 'bash')
        with right.stack:
            for term in (left, right):
                term.send('print shared-' + term.shell)
                prompt(term)
            for term in (left, right):
                term.send('exit 0')
            for term in (left, right):
                data = term.until(term.prompt)[0]
                assert b'failed' not in data and b'zsh:' not in data, data[-400:]
                term.send('exit 0')
                assert K.WaitForSingleObject(term.process, 6000) == 0
    history = (cwd / '.zsh_history').read_bytes()
    assert all(history.count(b'print shared-' + name) == 1 for name in (b'fish', b'bash')), history
    assert not list(cwd.glob('.zsh_history.*'))


if __name__ == '__main__':
    prefix = Path(sys.argv[1]).resolve(strict=True)
    if not __debug__ or prefix.parent != Path.cwd() / 'build' or not prefix.name.startswith('pooltest-'):
        sys.exit('Use a disposable test prefix')
    for name in ('fish', 'bash', 'zsh'):
        launcher(prefix, name)
    for name in ('fish', 'bash'):
        with tempfile.TemporaryDirectory(dir=prefix / 'tmp', prefix='zsh ') as directory:
            scripts(prefix, Path(directory), name)
            interactive(prefix, Path(directory), name)
    with tempfile.TemporaryDirectory(dir=prefix / 'tmp', prefix='zsh history ') as directory:
        shared_history(prefix, Path(directory))
