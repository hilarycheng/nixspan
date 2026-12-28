"""Time complete installed OMF prompt functions on a populated Git repository."""
from argparse import ArgumentParser
from pathlib import Path
import re
from statistics import median
import subprocess
import sys
from tempfile import TemporaryDirectory
import time

sys.path.insert(0, str(Path(__file__).resolve().parent))
from interrupt import env_for
from offline import wait_for_pool

WARMUP = 3


def report(label, samples):
    times = sorted(samples[WARMUP:])
    p90 = times[(9 * len(times) - 1) // 10]
    print(f'{label}, n={len(times)}, P50 {median(times):.3f} ms, P90 {p90:.3f} ms', flush=True)


def git_times(profile, totals, label):
    """Compare individual commands with the slowest tenth of complete prompts."""
    groups = []
    for line in profile.splitlines():
        match = re.match(r'^\s*\d+\s+(\d+) -*> (.*)$', line)
        if not match:
            continue
        if match[2] == 'nx_render':
            groups.append([])
        elif groups and match[2].startswith('command git '):
            groups[-1].append((match[2], int(match[1]) / 1000))
    groups = groups[WARMUP:]
    times = totals[WARMUP:]
    if not groups or not groups[0] or len(groups) != len(times):
        raise ValueError((label, 'Missing Git commands'))
    slow = sorted(range(len(times)), key=times.__getitem__)[9 * len(times) // 10:]
    print(label, 'slowest', len(slow), 'prompts, P50', median(times[i] for i in slow), 'ms')
    for calls in zip(*groups, strict=True):
        commands, samples = zip(*calls)
        if len(set(commands)) != 1:
            raise ValueError((label, set(commands)))
        print(f'  P50 {median(samples):.3f} ms, slow P50 {median(samples[i] for i in slow):.3f} ms, '
              f'{commands[0]}', flush=True)


def exercise(root, count, rounds, startup=False, breakdown=False):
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
        setup = f'set -gx HOME /tmp/{workspace.name}/user; source /etc/fish/nixspan.fish'

        def measure(name, command, markers):
            script = (f'function nx_render; {command}; end; for i in ' +
                      ' '.join(map(str, range(repeats))) + '; nx_render; echo; end')
            profile = '.git/' + name + '.tsv'
            output = run(['-i', '--profile=' + profile, '-C', setup], script)
            if any(output.count(marker) != repeats for marker in markers):
                raise RuntimeError((name, output[:350]))
            # Column two includes all nested commands and builtins.
            data = (repo / profile).read_text(encoding='utf8')
            times = [int(m[1]) / 1000 for line in data.splitlines()
                     if (m := re.match(r'^\s*\d+\s+(\d+) -*> nx_render$', line))]
            if len(times) != repeats:
                raise ValueError((len(times), [l for l in data.splitlines() if 'nx_render' in l][:4]))
            if breakdown and name != 'list':
                git_times(data, times, f'{count} files, {name}')
            return times

        prompt = 'fish_prompt; fish_right_prompt'
        for theme in ('default', 'bobthefish'):
            (home / '.config/omf/theme').write_bytes((theme + '\n').encode())
            report(f'{count} files, {theme}', measure(theme, prompt, [b'nxbranch']))
            if startup and theme == 'default':
                # Include process launch, shell initialization and exit. Wait
                # for the previous pool to disappear outside the timed region.
                starts = []
                for _ in range(repeats):
                    wait_for_pool(root)
                    start = time.perf_counter_ns()
                    out = run(['-i', '-C', setup], prompt)
                    starts.append((time.perf_counter_ns() - start) / 1e6)
                    assert b'nxbranch' in out, out[:200]
                report(f'{count} files, fresh Fish + OMF + prompt + exit', starts)
                listing = measure('list', 'command ls -la', [b'file-000000.txt', b'.git'])
                report(f'{count} files, warm ls -la', listing)
        assert not run(['-P'], 'git status --porcelain')


if __name__ == '__main__':
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('prefix', type=Path)
    parser.add_argument('--rounds', type=int, default=21)
    parser.add_argument('--files', type=int, nargs='+', default=[32, 1000, 10000])
    parser.add_argument('--startup', action='store_true', help='Also measure a fresh shell and warm ls -la')
    parser.add_argument('--git-times', action='store_true', help='Break down prompt time by nested Git command')
    args = parser.parse_args()
    root = args.prefix.resolve(strict=True)
    if not __debug__ or root.parent != Path.cwd() / 'build' or not root.name.startswith('pooltest-'):
        sys.exit('Use a disposable full installation under build/pooltest-*')
    if not 1 <= args.rounds <= 100 or any(not 1 <= n <= 10000 for n in args.files):
        parser.error('Use 1..100 rounds and 1..10000 tracked files')
    try:
        for count in args.files:
            exercise(root, count, args.rounds, args.startup, args.git_times)
    finally:
        wait_for_pool(root)
