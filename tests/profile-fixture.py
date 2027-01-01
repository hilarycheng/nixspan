"""Populate the isolated installation used by the Windows profiling builds."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[1] / 'tests/quiet.py'))['run'](__file__)

from pathlib import Path
import os
import subprocess as sp

root = Path('build/newinstall').resolve(strict=True)
repo = root / 'home/case-io/repo'
repo.mkdir(parents=True)
git = Path('build/clang/interop/git/ucrt64/bin/git.exe').resolve(strict=True)
env = dict(os.environ, GIT_CONFIG_NOSYSTEM='1', GIT_CONFIG_GLOBAL='NUL',
           GIT_TERMINAL_PROMPT='0', HOME=str(root/'home'))
for i in range(32):
    (repo / f'entry{i}').write_bytes(b'one\n')
for args in [('init', '-q', '-b', 'nxbranch'), ('add', '.'),
             ('-c', 'user.name=Test', '-c', 'user.email=test@example.invalid', 'commit', '-qm', 'fixture'),
             ('status', '--porcelain')]:
    result = sp.run([git, *args], cwd=repo, env=env, capture_output=True, timeout=30, check=True)
if result.stdout:
    raise ValueError('Dirty profiling fixture')
