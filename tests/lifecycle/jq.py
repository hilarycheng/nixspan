"""Exercise jq's interpreter and bundled dependencies through the SDK."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

import hashlib
import os
from pathlib import Path
import subprocess
import sys
import tarfile
import tempfile


def exercise(root, shell):
    with tempfile.TemporaryDirectory(dir=root / 'tmp', prefix='json ') as folder:
        cwd = Path(folder)
        env = {k: v for k, v in os.environ.items()
               if k.upper() in ('SYSTEMROOT', 'WINDIR', 'SYSTEMDRIVE', 'USERNAME', 'COMSPEC')}
        env.update(PATH='/bin', TERM='xterm-256color', TEMP=folder, TMP=folder, LANG='C.UTF-8')
        args = [root / 'bin' / (shell + '.exe')]
        if shell == 'fish':
            args.extend(['-N', '-P'])
        (cwd / 'a b.json').write_bytes(b'{"a":[3,4,5]}')
        for command, data, code, expected in [
                ('jq --version', '', 0, 'jq-1.8.2'),
                ("jq -c '.a|map(.+1)' 'a b.json'", '', 0, '[4,5,6]'),
                ("jq -c '[.[]|select(.active)|.id]'", '[{"active":true,"id":4},{"id":0}]', 0, '[4]'),
                ("jq -er 'test(\"^\u591c.+$\")'", '"\u591c\u665a"', 0, 'true'),
                ("jq -r 'capture(\"(?<n>[0-9]+)\").n'", '"n42"', 0, '42'),
                ("jq -c '.'", '1234567890123456789.00123', 0, '1234567890123456789.00123'),
                ("jq -n '[3,4]|map(. * .)|add|sqrt'", '', 0, '5'),
                ("jq -r -s 'add'", '1.25 2.25', 0, '3.5'),
                ("jq -e '.ok'", '{"ok":false}', 1, 'false'),
                ("jq -c '.'", '{"a":', 5, '')]:
            p = subprocess.run([*args, '-c', command], cwd=cwd, input=data.encode(), capture_output=True,
                               env=env, timeout=20, creationflags=subprocess.CREATE_NO_WINDOW)
            assert p.returncode == code and p.stdout.strip() == expected.encode(), (
                shell, command, p.returncode, p.stdout[:240], p.stderr[:240])
            assert (b'parse error' in p.stderr) if code == 5 else not p.stderr, p.stderr

        source = Path('build/win-tools-src/jq_1.8.2.orig.tar.gz')
        digest = '71b8d6e8f5fe81f6c6d0d110e3892251f6ce76ed095abd315e26e6e1193af3af'
        assert hashlib.sha256(source.read_bytes()).hexdigest() == digest
        with tarfile.open(source) as tar:
            files = [m for m in tar if m.isfile() and m.name.startswith('jq-1.8.2/tests/')]
            tar.extractall(cwd, files, filter='data')
        for suite, count in [('onig', 47), ('manonig', 19), ('base64', 10), ('uri', 20),
                             ('optional', 2), ('man', 231), ('jq', 550)]:
            command = f'LC_ALL=C PAGER=less jq -L modules --run-tests {suite}.test'
            p = subprocess.run([*args, '-c', command], cwd=cwd / 'jq-1.8.2/tests', input=b'',
                               capture_output=True, env=env, timeout=70,
                               creationflags=subprocess.CREATE_NO_WINDOW)
            expected = f'{count} of {count} tests passed (0 malformed, 0 skipped)'
            failures = [s for s in p.stdout.splitlines() if s.startswith(b'***')]
            assert not p.returncode and expected.encode() in p.stdout, (
                suite, p.returncode, failures[:5], p.stdout[-250:], p.stderr[:240])


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve(strict=True)
    if not __debug__ or root.parent != Path.cwd() / 'build' or not root.name.startswith('pooltest-'):
        sys.exit('Use an isolated test installation')
    for shell in ('fish', 'bash'):
        exercise(root, shell)
