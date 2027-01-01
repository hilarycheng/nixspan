"""Run inside an isolated Nixspan installation with the pool enabled."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[3] / 'tests/quiet.py'))['run'](__file__)

import os
from pathlib import Path
import subprocess
import sys
import tempfile


def exercise(prefix, shell):
    env = {k: v for k, v in os.environ.items()
           if k.upper() in ('SYSTEMROOT', 'WINDIR', 'USERNAME', 'COMSPEC', 'SYSTEMDRIVE')}
    env.update(PATH='/bin', GIT_CONFIG_NOSYSTEM='1', GIT_CONFIG_GLOBAL='/dev/null',
               GIT_AUTHOR_NAME='Test', GIT_AUTHOR_EMAIL='user@example.invalid',
               GIT_COMMITTER_NAME='Test', GIT_COMMITTER_EMAIL='user@example.invalid')
    with tempfile.TemporaryDirectory(dir=prefix / 'tmp') as folder:
        root = Path(folder)
        def git(args, expected=0):
            command = [prefix / 'bin' / (shell + '.exe')]
            command += ['-N', '-P'] if shell == 'fish' else []
            result = subprocess.run([*command, '-c', '/bin/git ' + args], cwd=root,
                                    stdin=subprocess.DEVNULL, capture_output=True, timeout=20,
                                    env=env, creationflags=subprocess.CREATE_NO_WINDOW)
            if result.returncode != expected or (not expected and any(
                    word in result.stderr for word in (b'fatal:', b'error:', b'warning:'))):
                raise RuntimeError((args, result.returncode, result.stdout, result.stderr))
            return result.stdout.strip()

        git('init -b main')
        git('config user.name Test')
        git('config user.email user@example.invalid')
        git('config demo.test yes')
        assert git('config demo.test') == b'yes'
        item = root / 'item'
        item.write_bytes(b'initial\n')
        git('add item')
        assert git('status --porcelain') == b'A  item'
        git('commit -m initial')
        git('checkout -b feature')
        item.write_bytes(b'updated\n')
        assert b'+updated' in git('diff')
        lock = root / '.git/index.lock'
        lock.write_bytes(b'held')
        git('add item', 128)
        assert lock.read_bytes() == b'held'
        lock.unlink()
        git('add item')
        git('commit -m feature')
        git('checkout main')
        git('commit --allow-empty -m parallel')
        git('checkout feature')
        git('rebase main')
        git('checkout main')
        git('merge --ff-only feature')
        assert git('log -3 --format=%s').splitlines() == [b'feature', b'parallel', b'initial']
        assert not git('status --porcelain')
        git('clone . copy')
        assert (root / 'copy/item').read_bytes() == b'updated\n'
        git('commit --allow-empty -m fetched')
        git('-C copy fetch origin')
        assert git('-C copy log -1 --format=%s origin/main') == b'fetched'
        git('-C copy pull --ff-only')
        git('-C copy push origin HEAD:refs/heads/test-push')
        assert git('rev-parse test-push') == git('rev-parse main')
        hook = root / '.git/hooks/pre-commit'
        hook.write_bytes(b'#!/bin/bash\nexit 1\n')
        git('commit --allow-empty -m blocked', 1)
        assert git('log -1 --format=%s') == b'fetched'
        print(shell, 'local workflow passed', flush=True)


if __name__ == '__main__':
    for name in ('fish', 'bash'):
        exercise(Path(sys.argv[1]).resolve(strict=True), name)
