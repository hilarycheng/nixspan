"""Verify GNU stty on a private Windows pseudoconsole for each shell."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

from pathlib import Path
import re
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from interrupt import K, Terminal
from offline import wait_for_pool


def exercise(root, shell):
    # GNU stty checks tcgetattr after each successful tcsetattr. Also read
    # line and echo state from separate invocations through the launcher.
    cases = ('--version', 'size', 'sane', '-g', '-echo', '-g', 'echo', '-g',
             'raw', '-raw', 'raw -echo', 'sane', '-g', '-echo', 'cooked',
             '-g', 'erase x', 'cs7', '-g', 'sane', '-g')
    status = '$status' if shell == 'fish' else '$?'
    script = '; '.join(f'command stty {arg}; echo RC_{i}_{status}' for i, arg in enumerate(cases))
    script += '; echo STTY_DONE; exit 0'
    if shell == 'fish':
        command = [root / 'bin/fish.exe', '-N', '-P', '-c', script]
    else:
        if shell == 'zsh':
            script = "zsh -f -c '" + script + "'"
        command = [root / 'bin/bash.exe', '-c', script]
    term = Terminal(root, root / 'tmp', shell, command=command, ready=b'STTY_DONE')
    with term.stack:
        output = term.startup
        assert K.WaitForSingleObject(term.process, 6000) == 0, (shell, output)
    expected = [(i, int(arg in ('erase x', 'cs7'))) for i, arg in enumerate(cases)]
    actual = [(int(i), int(rc)) for i, rc in re.findall(rb'RC_(\d+)_(\d+)', output)]
    assert actual == expected, (shell, output)
    assert b'stty (GNU coreutils) 9.7' in output and b'32 120' in output, (shell, output)
    modes = [tuple(int(field, 16) for field in line.split(b':'))
             for line in re.findall(rb'(?:[0-9a-f]+:){15}[0-9a-f]+', output)]
    sane, quiet, echo, restored, cooked, rejected, final = modes
    assert sane[3] & 0xa == 0xa, (shell, sane)  # ICANON | ECHO
    assert quiet == (*sane[:3], sane[3] & ~8, *sane[4:]), (shell, modes)
    assert cooked[3] & 0xa == 2 and rejected == cooked, (shell, modes)
    assert echo == restored == final == sane, (shell, modes)


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve(strict=True)
    if not __debug__ or root.parent != Path.cwd() / 'build' or not root.name.startswith('pooltest-'):
        raise SystemExit('Use a disposable installation')
    try:
        for shell in ('fish', 'bash', 'zsh'):
            exercise(root, shell)
    finally:
        wait_for_pool(root)
