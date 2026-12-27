"""Time complete installed OMF prompt functions on a populated Git repository."""
from argparse import ArgumentParser
from pathlib import Path
import re
from statistics import median
import subprocess
import sys
from tempfile import TemporaryDirectory

sys.path.insert(0, str(Path(__file__).resolve().parent))
from interrupt import env_for
from offline import wait_for_pool

WARMUP = 3


def exercise(root, count, rounds):
    with TemporaryDirectory(dir=root / 'tmp', prefix='prompt-') as folder:
        workspace = Path(folder)
        repo = workspace / 'repo'
        repo.mkdir()
        home = workspace / 'user'
        for sub in ('.config/omf', '.config/fish/functions', '.cache/omf', '.local/share/fish'):
            (home / sub).mkdir(parents=True)
        env = env_for(root, workspace)
        env.update(GIT_CONFIG_NOSYSTEM='1', GIT_CONFIG_GLOBAL='/dev/null', GIT_TERMINAL_PROMPT='0')

        def run(args, command):
            p = subprocess.run([root / 'bin/fish.exe', '-N', *args, '-c', command], cwd=repo,
                               env=env, input=b'', capture_output=True, timeout=240,
                               creationflags=subprocess.CREATE_NO_WINDOW)
            if p.returncode or p.stderr:
                raise RuntimeError((command, p.returncode, p.stderr[:450]))
            return p.stdout

        for i in range(count):
            (repo / f'file-{i:06}.txt').write_bytes(b'nixspan\n')
        run(['-P'], 'git init -q -b nxbranch && git add . && git -c user.name=Test '
                    '-c user.email=test@example.invalid commit -qm fixture')
        assert len(run(['-P'], 'git ls-files').splitlines()) == count
        assert not run(['-P'], 'git status --porcelain')
        repeats = WARMUP + rounds
        script = ('function nx_render; fish_prompt; fish_right_prompt; end; for i in ' +
                  ' '.join(map(str, range(repeats))) + '; nx_render; echo; end')
        setup = f'set -gx HOME /tmp/{workspace.name}/user; source /etc/fish/nixspan.fish'
        for theme in ('default', 'bobthefish'):
            (home / '.config/omf/theme').write_bytes((theme + '\n').encode())
            profile = '.git/' + theme + '.tsv'
            rendered = run(['-i', '--profile=' + profile, '-C', setup], script)
            if rendered.count(b'nxbranch') != repeats:
                raise RuntimeError((theme, rendered[:350]))
            # Column two includes the total time in nested builtins and Git.
            data = (repo / profile).read_text(encoding='utf8')
            times = [int(m[1]) / 1000 for line in data.splitlines()
                     if (m := re.match(r'^\s*\d+\s+(\d+) -*> nx_render$', line))]
            if len(times) != repeats:
                raise ValueError((len(times), [l for l in data.splitlines() if 'nx_render' in l][:4]))
            times = sorted(times[WARMUP:])
            p90 = times[(9 * len(times) - 1) // 10]
            print(f'{count} files, {theme}, n={rounds}, P50 {median(times):.3f} ms, P90 {p90:.3f} ms', flush=True)
        assert not run(['-P'], 'git status --porcelain')


if __name__ == '__main__':
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('prefix', type=Path)
    parser.add_argument('--rounds', type=int, default=21)
    parser.add_argument('--files', type=int, nargs='+', default=[32, 1000, 10000])
    args = parser.parse_args()
    root = args.prefix.resolve(strict=True)
    if not __debug__ or root.parent != Path.cwd() / 'build' or not root.name.startswith('pooltest-'):
        sys.exit('Use a disposable full installation under build/pooltest-*')
    if not 1 <= args.rounds <= 100 or any(not 1 <= n <= 10000 for n in args.files):
        parser.error('Use 1..100 rounds and 1..10000 tracked files')
    try:
        for count in args.files:
            exercise(root, count, args.rounds)
    finally:
        wait_for_pool(root)
