"""Resolve real pkg-config dependencies using the Nixspan filesystem."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

import os
from pathlib import Path
import subprocess
import sys
import tempfile


def exercise(root, shell):
    with tempfile.TemporaryDirectory(dir=root / 'tmp', prefix='pkg config ') as folder:
        cwd = Path(folder)
        env = {k: v for k, v in os.environ.items()
               if k.upper() in ('SYSTEMROOT', 'WINDIR', 'SYSTEMDRIVE', 'USERNAME', 'COMSPEC')}
        env.update(PATH='/bin', TERM='xterm-256color', TEMP=folder, TMP=folder)
        (cwd / 'pc').mkdir()
        for name, depends in [('nxbase', ''), ('nxsample', 'Requires: nxbase >= 1.2\n')]:
            text = (f'prefix=/opt/{name}\nName: {name}\nDescription: test library\nVersion: 1.3.2\n'
                    f'{depends}Libs: -L${{prefix}}/lib -l{name}\nCflags: -I${{prefix}}/include\n')
            (cwd / 'pc' / (name + '.pc')).write_bytes(text.encode())
        args = [root / 'bin' / (shell + '.exe')]
        if shell == 'fish':
            args.extend(['-N', '-P'])
        for cmd, code, expected in [
                ('pkgconf --version', 0, [b'2.5.1']),
                ('pkg-config --modversion nxsample', 0, [b'1.3.2']),
                ('pkgconf --cflags --libs nxsample', 0,
                 [b'-I/opt/nxsample/include', b'-I/opt/nxbase/include', b'-lnxsample', b'-lnxbase']),
                ('pkg-config --variable=prefix nxbase', 0, [b'/opt/nxbase']),
                ("pkg-config --exists 'nxbase >= 2.0'", 1, []),
                ('pkgconf --exists missing', 1, [])]:
            # Bash starts with a private environment. Set the search path in
            # each shell just as an interactive user would.
            command = 'PKG_CONFIG_PATH=missing:./pc PKG_CONFIG_LIBDIR=./pc ' + cmd
            p = subprocess.run([*args, '-c', command], cwd=cwd, env=env, input=b'', timeout=20,
                               capture_output=True, creationflags=subprocess.CREATE_NO_WINDOW)
            assert p.returncode == code and all(x in p.stdout for x in expected), (
                shell, cmd, p.returncode, p.stdout[:260], p.stderr[:260])


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve(strict=True)
    if not __debug__ or root.parent != Path.cwd() / 'build' or not root.name.startswith('pooltest-'):
        sys.exit('Use an isolated test installation')
    for shell in ('fish', 'bash'):
        exercise(root, shell)
