"""Final Windows checks against the exact ZIP pair, including the previous installation."""
from concurrent.futures import ThreadPoolExecutor
import json
import math
import os
from pathlib import Path
import shutil
import subprocess as sp
import sys
from tempfile import TemporaryDirectory
import time
from zipfile import ZipFile

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parents[1] / 'tools/packages')]
from fish_input import cursor, search_path, setup, typing
from git_gc import fixture, git
from interrupt import Terminal, env_for, in_use
from leases import settled
from offline import run, wait_for_pool
import developer_repo
import fish_sessions
import native_fish
from process_memory import pool_counters, shell_counters, shell_processes
import rules
import sdk_session
from rules import require


def stats(label, data, count):
    require(len(data) == count, f"{label}: missing samples")
    ordered = sorted(data)
    print(label, 'first, p50, p95, p99, max (ms)', data[0],
          *(ordered[math.ceil(count * p) - 1] for p in (.5, .95, .99, 1)), flush=True)


def zsh_typing(term, row, column):
    # ZLE echoes characters directly. Fish uses cursor positioning instead.
    delays = []
    for key in b'git gc':
        start = time.perf_counter()
        term.write(bytes([key]))
        _, echoed = term.until(bytes([key]), 3)
        require(echoed == bytes([key]), 'Missing ZLE echo')
        delays.append((time.perf_counter() - start) * 1000)
        time.sleep(max(0, .06 - delays[-1] / 1000))
    term.write(b'\x15')
    cursor(term, lambda data, y, x: (y, x) == (row, column))
    return delays


def interactive(root, work, repo, paths, shell, *, switching=False):
    for folder in ('.config/fish/functions', '.config/omf', '.cache/omf', 'bin'):
        (work / folder).mkdir(parents=True)
    require(work.parent == root / 'tmp', 'Fish HOME must map directly under /tmp')
    search_path(work, paths, 25000)
    measure_prompt(root, work, repo, paths, shell, switching=switching)


def switch_sample(term, handle):
    pool = settled(term)
    require(not pool['errors'], pool)
    total, host = pool_counters(pool)
    return (*shell_counters(handle), *total, *host)


def measure_prompt(root, work, repo, paths, shell, *, switching=False):
    print(shell, paths, 'PATH entries', flush=True)
    if shell == 'zsh':
        term = zsh_terminal(root, repo.parent, work, rb'')
    else:
        # Preserve both OMF prompts. Put a distinct marker after each left prompt,
        # then wait for ConPTY to restore the input cursor.
        init = (setup(work) + f'; test (count $PATH) -ge {paths}; or exit 2; '
                'functions -c fish_prompt original_prompt; function fish_prompt; '
                'original_prompt; printf "NX%s>" (path basename $PWD); end')
        cmd = [root / 'bin/fish.exe', '-N', '-P', '-i', '-C', init]
        # Read the first paint directly. Waiting for a READY line can consume
        # the cursor position when ConPTY combines the two in a single read.
        term = Terminal(root, repo.parent, 'fish', command=cmd, ready=rb'')
    with term.stack, ThreadPoolExecutor(1) as jobs:
        def ready(folder, timeout=12):
            marker = f'NX{folder.name}>'.encode()

            def painted(data, y, x):
                require(b'malloc failed' not in data and b'Out of memory' not in data, data[-500:])
                return marker in data and x > 1 and (
                    shell == 'zsh' or folder != repo or (b'demo' in data and b'\xe2\xa8\xaf' in data))
            return cursor(term, painted, timeout)

        # Initial compinit can take longer on a cold Windows installation.
        # Start measuring only after the first interactive prompt appears.
        ready(repo.parent, timeout=60)
        if shell == 'zsh':
            time.sleep(.15)  # Allow the initial ZLE switch to raw mode.
        entering, leaving, keys = [], [], []
        if switching:
            handle = shell_processes(term)
            snapshots = [switch_sample(term, handle)]
        for i in range(100 if switching else 30):
            start = time.perf_counter()
            term.send('cd dirty')
            row, col = ready(repo)
            entering.append((time.perf_counter() - start) * 1000)
            if not switching and i == 1:
                background = jobs.submit(git, root, repo, 'gc', shell, path_file=work.name)
            if not switching:
                keys.extend(zsh_typing(term, row, col) if shell == 'zsh' else typing(term, row, col, .06))
            start = time.perf_counter()
            term.send('cd ..')
            ready(repo.parent)
            leaving.append((time.perf_counter() - start) * 1000)
            if switching:
                snapshots.append(switch_sample(term, handle))
        if switching:
            stats('switch into Git', entering, 100)
            stats('switch out of Git', leaving, 100)
            print('Folder samples', shell, json.dumps(dict(entering=entering, leaving=leaving,
                                                           samples=snapshots)), flush=True)
        else:
            background.result()
            stats('cd dirty', entering, 30)
            stats('cd ..', leaving, 30)
            stats('git gc keys', keys, 180)
        term.send('exit 0')
    wait_for_pool(root)
    if switching:
        rules.folder_switch(entering, leaving, snapshots)
    else:
        rules.prompt_latency(shell, entering, leaving, keys)


def zsh_terminal(root, cwd, work, ready):
    # Load the shipped prompt, key bindings and completion system in a private home.
    rc = (root / 'home/.zshrc').read_bytes()
    (work / '.zshrc').write_bytes(rc + b"""
[[ -o zle && -o monitor ]] || exit 1
if [[ -f $ZDOTDIR/path.zsh ]]; then source "$ZDOTDIR/path.zsh" || exit 2; fi
PROMPT+='NX%1~>'
""")
    return Terminal(root, cwd, 'zsh', command=[
        root / 'bin/bash.exe', '-c', f'ZDOTDIR=/tmp/{work.name} zsh -i'], ready=ready)


def memory(root, repo, shell):
    term = (Terminal(root, repo, 'fish') if shell == 'fish' else
            zsh_terminal(root, repo, repo.parent, b'NXdirty>'))
    with term.stack:
        if shell == 'zsh':
            time.sleep(.15)  # ZLE enters raw mode after the initial prompt.
        require(b'git version' in term.run('git --version'), 'Git launch failed')
        require(in_use(root / 'bin/nxpool.exe'), 'Incorrect pool image')
        # Batch the builtin. Wait for each external process separately so the
        # terminal never needs to distinguish nearly identical progress lines.
        for command, repeat, batch, limit in [('cd ..; and cd dirty', 100, 1, 5),
                                              ('git status >/dev/null', 1, 10, 10)]:
            script = repo.parent / ('memory.' + shell)
            if shell == 'fish':
                body = (f'for i in {" ".join(map(str, range(repeat)))}\n'
                        f'    {command}; or return 1\nend\necho NXOK-$fish_pid\n')
            else:
                action = command.replace('; and ', ' && ')
                body = f'repeat {repeat} do {action} || return 1; done\nprint NXOK-$$\n'
            script.write_bytes(body.encode())
            snapshots = [settled(term)]
            for index in range(10):
                start = time.monotonic()
                for step in range(batch):
                    term.send(f'source /tmp/{repo.parent.name}/{script.name}')
                    out = term.until(term.prompt, 300 if batch > 1 else 120)[0]
                    require(b'malloc failed' not in out and b'Out of memory' not in out
                            and b'NXOK-' in out, out[-500:])
                    if batch > 1:
                        print(command, index * batch + step + 1, flush=True)
                snapshots.append(settled(term))
                print(command, 'batch', index + 1, 'seconds', round(time.monotonic() - start, 2),
                      'private KiB', snapshots[-1]['private_kib'], 'handles', snapshots[-1]['handles'], flush=True)
            print('Idle pool samples', command, 'private KiB', [s['private_kib'] for s in snapshots],
                  'handles', [s['handles'] for s in snapshots], flush=True)
            rules.growth([s['private_kib'] for s in snapshots], limit)
            require(all(not s['errors'] for s in snapshots), 'Pool errors')
            require(snapshots[-1]['handles'] <= snapshots[0]['handles'], 'Leaked handles')
        term.send('exit 0')
    wait_for_pool(root)
    for _ in range(100):
        git(root, repo, 'rev-parse HEAD', shell)
    wait_for_pool(root)


def check_prompt(root, work):
    # Compare the default and title shortcuts with the full formatter.
    with TemporaryDirectory(dir=work, prefix='path with spaces ') as tmp:
        folder = Path(tmp) / '.hidden' / 'last'
        folder.mkdir(parents=True)
        script = f'set -gx HOME /tmp/{work.name}; source /etc/fish/nixspan.fish\n' + """
for dir in "$PWD" "$HOME" / /tmp "$PWD"
    cd "$dir"; or exit 1
    set -l expected (prompt_pwd -d 1 -D 1 "$PWD")
    test (count $expected) = 1; or exit 2
    test (prompt_pwd) = "$expected"; or exit 3
    test (prompt_pwd -d 1 -D 1) = "$expected"; or exit 4
    set -g fish_prompt_pwd_dir_length 0
    test (prompt_pwd) = (prompt_pwd -d 0 "$PWD"); or exit 5
    set -e fish_prompt_pwd_dir_length
end
"""
        result = sp.run([root / 'bin/fish.exe', '-N', '-P', '-c', script],
                        cwd=folder, env=env_for(root, root / 'tmp'), input=b'',
                        creationflags=sp.CREATE_NO_WINDOW, capture_output=True, timeout=30)
        require(not result.returncode and not result.stderr, result)

    repo = work / 'prompt'
    fixture(root, repo, 3)
    (repo / 'nested').mkdir()

    def check(branch='demo', dirty=False, folder=repo):
        result = sp.run([root / 'bin/fish.exe', '-N', '-P', '-i', '-C',
                         'source /etc/fish/nixspan.fish', '-c', 'fish_prompt'],
                        cwd=folder, env=env_for(root, root / 'tmp'), input=b'',
                        creationflags=sp.CREATE_NO_WINDOW, capture_output=True, timeout=30)
        require(not result.returncode and not result.stderr and branch.encode() in result.stdout
                and (b'\xe2\xa8\xaf' in result.stdout) == dirty, (branch, dirty, result))

    check()
    (repo / 'file-1').write_bytes(b'changed\n')
    check(dirty=True)
    git(root, repo, 'add file-1')
    check(dirty=True, folder=repo / 'nested')
    check(dirty=True)
    git(root, repo, 'reset --hard -q HEAD')
    check()
    git(root, repo, 'checkout -q --detach')
    check(git(root, repo, 'rev-parse --short HEAD').decode('ascii'))
    git(root, repo, 'checkout -qb feature/path')
    check('feature/path')
    print('PASS OMF clean, unstaged, staged, nested, detached and new branch', flush=True)


def large_index(root, work, shell):
    large = work / 'large'
    fixture(root, large, 1, shell)
    blob = git(root, large, 'rev-parse HEAD:file-0', shell).decode('ascii')
    with (large / 'index-input').open('w', newline='\n') as f:
        for i in range(360000):
            f.write(f'100644 {blob}\tentry-{i:06}\n')
    git(root, large, 'update-index --index-info < index-input', shell)
    require(len(git(root, large, 'ls-files', shell).splitlines()) == 360001, 'Large index incomplete')
    for args in ('status --porcelain', 'gc', 'fsck --full'):
        git(root, large, args, shell)
    print('PASS', shell, '360001 index entries, status, gc and fsck', flush=True)


def stress(root, shell):
    with TemporaryDirectory(dir=root / 'tmp', prefix='stress-') as tmp:
        work = Path(tmp)
        if shell == 'fish':
            check_prompt(root, work)
        repo = work / 'dirty'
        def command(text):
            return git(root, repo, text, shell)

        # Creating tens of thousands of loose objects is setup, outside all timing samples.
        developer_repo.populate(repo, lambda text: git(root, repo, text, shell, timeout=900))
        branches = developer_repo.verify(command)
        dirty = command('status --porcelain --untracked-files=all')
        require(dirty.count(b' M file-') + dirty.startswith(b'M file-') == 2000
                and dirty.count(b'?? src/') == 5000, 'Dirty fixture incomplete')
        head = command('rev-parse HEAD')
        for args in ('status', 'diff', 'diff --stat', 'log -20', 'branch', 'ls-files', 'add .', 'reset -q',
                     'repack -ad', 'fsck --full'):
            command(args)
        with ThreadPoolExecutor(3) as jobs:
            require(all(data == dirty for data in jobs.map(command, ['status --porcelain --untracked-files=all'] * 3)),
                    'Concurrent status mismatch')
        wait_for_pool(root)
        failures = []
        with TemporaryDirectory(dir=root / 'tmp', prefix='switch-') as home:
            try:
                interactive(root, Path(home), repo, 100, shell, switching=True)
            except Exception as error:
                error.add_note('100 interactive Git folder round trips')
                failures.append(error)
        for paths in rules.PATH_COUNTS:
            with TemporaryDirectory(dir=root / 'tmp', prefix='path-') as home:
                try:
                    interactive(root, Path(home), repo, paths, shell)
                except Exception as error:
                    error.add_note(f'PATH length {paths}')
                    failures.append(error)
        for _ in range(2):
            command('gc')
        try:
            memory(root, repo, shell)
        except Exception as error:
            failures.append(error)
        require(command('rev-parse HEAD') == head and command('status --porcelain --untracked-files=all') == dirty, 'Git data changed')
        command('fsck --full')
        require(not list((repo / '.git').rglob('*.lock')), 'Git locks remain')

        require(developer_repo.verify(command) == branches, 'Branch tips changed')
        large_index(root, work, shell)
        if failures:
            raise ExceptionGroup('Performance checks failed', failures)
    wait_for_pool(root)


def installed(root, report):
    rules.check_install(root, report)
    records = report['base'] | report['packages']
    for name in ('nixspan-runtime', 'coreutils', 'git', 'bash', 'fish', 'oh-my-fish', 'zsh'):
        run(root, 'pacman -Q ' + name, (name + ' ' + records[name]['VERSION']).encode())
    wait_for_pool(root)


def extract(folder, root):
    for name in (rules.BASE, rules.REPO):
        with ZipFile(folder / name) as archive:
            archive.extractall(root)


def check(candidate, report):
    failures = []
    for upgrade in (False, True):
        with TemporaryDirectory(dir='build', prefix='pooltest-release-') as tmp:
            root = Path(tmp).resolve()
            try:
                if upgrade:
                    extract(Path('previous'), root)
                    run(root, 'pacman -S --noconfirm git zsh oh-my-fish nc telnet')
                    wait_for_pool(root)
                    (root / 'home/keep').write_bytes(b'keep')
                    # The runtime belongs to Base. Replace the base-owned files
                    # and its local DB entries before updating the optional tools.
                    rules.retire_shells(root, Path('previous'))
                    shutil.rmtree(root / 'repo')
                    for name in report['preinstalled']:
                        for directory in (root / 'var/lib/pacman/local').glob(name + '-[0-9]*'):
                            shutil.rmtree(directory)
                extract(candidate, root)
                if upgrade:
                    for _ in range(2):
                        run(root, 'pacman -Syu --noconfirm')
                        installed(root, report)
                        require((root / 'home/keep').read_bytes() == b'keep', 'Lost user data')
                else:
                    run(root, 'pacman -S --noconfirm awk', b'installing gawk')
                    run(root, 'pacman -S --noconfirm git zsh oh-my-fish nc telnet')
                    installed(root, report)
                for test in (awk_commands, network_clients, stty_commands, native_fish.check,
                             fish_sessions.check, shell_tests, maven):
                    try:
                        test(root)
                    except Exception as error:
                        error.add_note(f'{test.__name__}, upgrade={upgrade}')
                        failures.append(error)
                    wait_for_pool(root)
            finally:
                if (root / 'bin/nxpool.exe').exists():
                    wait_for_pool(root)

    if failures:
        raise ExceptionGroup('Release blocked', failures)


def shell_tests(root):
    def check_shell(shell):
        with sdk_session.probe(root):
            sdk_session.test(root, (shell,))
        stress(root, shell)
    rules.both_shells(check_shell)


def awk_commands(root):
    require(not (root / 'ports/awk.exe').exists(), 'Stale console awk')
    require(not any((root / 'var/lib/pacman/local').glob('awk-[0-9]*')), 'Stale awk package')
    for cmd in ('awk', 'gawk'):
        for ext in ('.exe', '.nx.dll'):
            run(root, 'pacman -Qo /bin/' + cmd + ext, b'owned by gawk ')
    sp.run([sys.executable, '-B', HERE / 'gawk.py', root], check=True, timeout=600)


def network_clients(root):
    sp.run([sys.executable, '-B', HERE / 'clients.py', root], check=True, timeout=300)
    sp.run([sys.executable, '-B', HERE.parent / 'fish-client-lookup.py',
            root / 'bin/fish.exe', root / 'ports'], check=True, timeout=300)


def stty_commands(root):
    for ext in ('.exe', '.nx.dll'):
        run(root, 'pacman -Qo /bin/stty' + ext, b'owned by coreutils ')
    sp.run([sys.executable, '-B', HERE / 'stty.py', root], check=True, timeout=180)


def maven(root):
    sp.run([sys.executable, '-B', HERE / 'maven_build.py', root], check=True, timeout=1800)


def main():
    info = json.loads(Path('build/identity.json').read_bytes())
    os.environ.update(NIXSPAN_RELEASE_TAG=rules.current(), NIXSPAN_BUILD_ID=info['build'])
    info = rules.identity()
    folder = Path('build') / ('releases-' + rules.current() + '-split')
    rules.checksums(Path('previous'))
    previous = json.loads(Path('previous/manifest.json').read_bytes())
    report = rules.inspect_pair(folder, info, previous)
    rules.verify_runtime(report['image_sha256'])
    rules.verify_clients(report['image_sha256'])
    rules.verify_stty(report['image_sha256'])
    rules.verify_awk(report)
    check(folder, report)
    require(info == rules.identity(), 'Build identity changed during acceptance')
    rules.verify_runtime(rules.inspect_pair(folder, info, previous)['image_sha256'])
    folder.rename('verified')


if __name__ == '__main__':
    main()
