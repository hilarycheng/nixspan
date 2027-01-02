"""Exercise repeated pack replacement on NTFS using the installed Git."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

import argparse
from pathlib import Path
import shlex
import subprocess
import sys
from tempfile import TemporaryDirectory

sys.path.insert(0, str(Path(__file__).resolve().parent))
from interrupt import env_for


def git(root, repo, args, shell='fish', *, path_file=None, timeout=300):
    env = env_for(root, root / 'tmp')
    env.update(GIT_CONFIG_NOSYSTEM='1', GIT_CONFIG_GLOBAL='/dev/null', GIT_TERMINAL_PROMPT='0')
    command = 'git ' + args
    if path_file is not None:
        assert shell in ('fish', 'zsh') and Path(path_file).name == path_file
        command = f'source /tmp/{path_file}/path.{shell} && ' + command
    launcher = 'bash' if shell == 'zsh' else shell
    if shell == 'zsh':
        command = 'zsh -f -c ' + shlex.quote(command)
    flags = ['-N', '-P'] if launcher == 'fish' else []
    result = subprocess.run([root / 'bin' / (launcher + '.exe'), *flags, '-c', command],
                            cwd=repo, env=env, input=b'', capture_output=True, timeout=timeout,
                            creationflags=subprocess.CREATE_NO_WINDOW)
    if result.returncode or result.stderr:
        detail = (result.stderr or result.stdout).decode(errors='replace').strip()
        raise RuntimeError(f'{shell} git {args[:80]} exit {result.returncode} {detail[-240:]}')
    return result.stdout.strip()


def fixture(root, repo, files=424, shell='fish'):
    repo.mkdir()
    for i in range(files):
        (repo / f'file-{i}').write_bytes(f'fixture {i}\n'.encode())
    git(root, repo, 'init -q -b demo', shell)
    git(root, repo, 'add .', shell)
    git(root, repo, '-c user.name=Tester -c user.email=test@example.invalid commit -qm fixture', shell)


def collect(root, repo, files):
    head = git(root, repo, 'rev-parse HEAD')
    # Each unique blob, one tree and the original commit must survive each repack.
    total = str(files + 2).encode()
    pack = repo / '.git/objects/pack'
    original = None
    for shell in ('fish', 'fish', 'bash', 'zsh'):
        # Identical objects make repack replace the same read-only pack and index.
        git(root, repo, 'gc', shell)
        assert git(root, repo, 'rev-parse HEAD', shell) == head
        assert not git(root, repo, 'status --porcelain', shell)
        assert not git(root, repo, 'fsck --full', shell)
        counts = dict(line.split(b': ', 1) for line in git(root, repo, 'count-objects -v', shell).splitlines())
        assert counts[b'count'] == b'0' and counts[b'in-pack'] == total and counts[b'packs'] == b'1', counts
        [current] = pack.glob('pack-*.pack')
        assert current.with_suffix('.idx').is_file()
        assert original is None or original == current
        original = current
        assert not list(pack.glob('.tmp-*')) and not list((repo / '.git').rglob('*.lock'))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('root', type=Path)
    parser.add_argument('--files', type=int, default=424)
    args = parser.parse_args()
    if args.files < 1:
        parser.error('--files must be positive')
    prefix = args.root.resolve(strict=True)
    if not __debug__ or prefix.parent != Path.cwd() / 'build' or not prefix.name.startswith('pooltest-'):
        sys.exit('Use a disposable test prefix')
    with TemporaryDirectory(dir=prefix / 'tmp', prefix='git gc ') as work:
        repository = Path(work) / 'rustTeam'
        fixture(prefix, repository, args.files)
        collect(prefix, repository, args.files)
