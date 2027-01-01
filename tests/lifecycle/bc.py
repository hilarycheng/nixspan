"""Run both GNU arbitrary-precision calculators through each installed shell."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

import math
import os
from pathlib import Path
import subprocess
import sys
import tempfile


def exercise(root, shell):
    with tempfile.TemporaryDirectory(dir=root / 'tmp', prefix='bc ') as folder:
        env = {k: v for k, v in os.environ.items()
               if k.upper() in ('SYSTEMROOT', 'WINDIR', 'SYSTEMDRIVE', 'USERNAME', 'COMSPEC')}
        env.update(PATH='/bin', TERM='xterm-256color', TEMP=folder, TMP=folder, LANG='C.UTF-8')
        args = [root / 'bin' / (shell + '.exe')]
        if shell == 'fish':
            args.extend(['-N', '-P'])

        def run(command, data='', expected=None):
            p = subprocess.run([*args, '-c', command], cwd=folder, env=env, input=data.encode(),
                               timeout=15, capture_output=True, creationflags=subprocess.CREATE_NO_WINDOW)
            assert not p.returncode and not p.stderr, (shell, command, p.returncode, p.stderr[:300])
            if expected is not None:
                assert p.stdout == (expected + '\n').encode(), (shell, command, p.stdout, expected)
            return p.stdout

        assert b'1.07.1' in run('bc --version')
        assert b'1.4.1' in run('dc --version')
        run('bc', '2^190\n', str(2**190))
        run('bc', 'scale=12; 22/7\n', '3.142857142857')
        run('bc -l', '4*a(1)\n', '3.14159265358979323844')
        run('bc -l', 'scale=8; sqrt(2)\n', '1.41421356')
        run('bc', 'obase=16; 65535\n', 'FFFF')
        run('bc', 'random()\n', '1804289383')
        script = Path(folder, 'factorial test.b')
        script.write_bytes(b'p=1; for (i=1;i<=45;i++) p*=i\np\n')
        run("bc 'factorial test.b'", expected=str(math.factorial(45)))
        run('dc', '10000 123 - 57 * p\n', str((10000 - 123) * 57))
        run('dc', '5 k 9 7 / p\n', '1.28571')
        run("dc -e '[2 *]sa 21 laxp'", expected='42')
        run("echo '6 * 7' | bc", expected='42')


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve(strict=True)
    if not __debug__ or root.parent != Path.cwd() / 'build' or not root.name.startswith('pooltest-'):
        sys.exit('Use a private test installation')
    for shell in ('fish', 'bash'):
        exercise(root, shell)
