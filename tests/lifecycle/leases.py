"""Exercise native image locks and pool resource use in a disposable Full installation."""
from argparse import ArgumentParser
from math import ceil
from pathlib import Path
from statistics import median
import sys
from tempfile import TemporaryDirectory
import time

sys.path.insert(0, str(Path(__file__).resolve().parent))
from interrupt import Terminal, idle_pool, in_use, pool_status
from offline import launch, run, wait_for_pool


def settled(term):
    # The first status request can itself reap old leases. Sample twice
    # outside the timed section so a sweep cannot change a measurement.
    idle_pool(term)
    return idle_pool(term)


def isolation(root, directory):
    """Hold two readers in the same pool with distinct streams, settings and paths."""
    def pipeline(shell):
        path = f'/tmp/{directory.name}/{shell}'
        (directory / shell).mkdir()
        setting = 'set -gx NX_LEASE_CASE fish' if shell == 'fish' else 'export NX_LEASE_CASE=bash'
        command = (f'cd {path} && {setting} && command printenv NX_LEASE_CASE && '
                   'command pwd && command cat > captured')
        return launch(root, shell, command)

    def finish(child, shell):
        data = (shell + '-\u9999\u6e2f').encode() + b'\0end\n'
        out, err = child.communicate(data, timeout=10)
        assert not child.returncode and not err, (child.returncode, err)
        assert out.decode().splitlines() == [shell, f'/tmp/{directory.name}/{shell}'], out
        target = directory / shell / 'captured'
        assert not in_use(target) and target.read_bytes() == data

    paths = [directory / shell / 'captured' for shell in ('fish', 'bash')]
    with pipeline('fish') as first, pipeline('bash') as second:
        end = time.monotonic() + 15
        while not all(path.is_file() and in_use(path) for path in paths):
            for proc in (first, second):
                if proc.poll() is not None:
                    raise AssertionError((proc.returncode, proc.communicate()))
            if time.monotonic() > end:
                raise TimeoutError(paths)
            time.sleep(.01)
        finish(first, 'fish')
        assert second.poll() is None and in_use(paths[1])
        finish(second, 'bash')
    for shell in ('fish', 'bash'):
        with launch(root, shell, 'command printenv NX_LEASE_CASE') as fresh:
            assert fresh.communicate(b'', timeout=10) == (b'', b'') and fresh.returncode == 1
    print('PASS concurrent shells have independent pipes, output files, environments and cwd', flush=True)


def check_locks(term, command, answer, expected, count):
    root, shell = term.root, term.shell
    tool = command.split()[0]
    images = [root / 'bin' / (tool + ext) for ext in ('.nx.dll', '.exe')]
    samples = []
    settled(term)
    for index in range(count or 1):
        with launch(root, shell, command) as child:
            # The only active lease belongs to the blocked reader. Poll
            # before the timed region, never while waiting for release.
            # An exclusive open before pin_tool could block the loader.
            deadline = time.monotonic() + 10
            while not (status := pool_status(term))['active']:
                if child.poll() is not None:
                    raise AssertionError((shell, command, child.returncode, child.communicate()))
                if time.monotonic() > deadline:
                    raise TimeoutError((shell, command, status))
                time.sleep(.01)
            assert status['active'] == 1, status
            if count:
                # Vary the phase of the baseline's periodic cleanup.
                time.sleep(.121 + index % 3 * .015)
            locks = [in_use(image) for image in images]
            assert child.poll() is None and all(locks), (shell, command, locks, status)
            out, err = child.communicate(answer, timeout=15)
            assert not child.returncode and not err and out.strip() == expected, (command, out, err)
        start = time.perf_counter()
        delay = 0
        while any(in_use(image) for image in images):
            if time.perf_counter() - start > 5:
                raise TimeoutError(command)
            time.sleep(.001)
            delay = (time.perf_counter() - start) * 1000
        if not count:
            print('PASS', shell, tool, 'active images locked, released after exit', flush=True)
            return
        samples.append(delay)
    p95 = sorted(samples)[ceil(.95 * count) - 1]
    print(f'{shell} {tool} n={count} free on first probe={samples.count(0)} '
          f'P50={median(samples):.3f} ms P95={p95:.3f} ms max={max(samples):.3f} ms', flush=True)
    return median(samples)


def resources(term):
    root, shell = term.root, term.shell
    # Exercise both ordinary jobs and jobs that can run helpers.
    before = settled(term)
    snapshots = []
    for _ in range(8):
        run(root, 'for n in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16' +
            ('; ' if shell == 'fish' else '; do ') +
            'command rev /etc/nixspan.conf > /dev/null; git --version > /dev/null; ' +
            ('end' if shell == 'fish' else 'done'), shell=shell)
        current = settled(term)
        assert current['errors'] == before['errors'], current
        assert current['leased'] - before['leased'] == 32, (before, current)
        snapshots.append((current['handles'], current['private_kib']))
        before = current
    print('PASS', shell, '256 leases, idle handles and private KiB', snapshots, flush=True)
    # Allow lazy thread-pool initialization. A leaked handle per lease
    # would otherwise accumulate by 128 in the last four batches.
    assert snapshots[-1][0] <= snapshots[3][0] + 8, snapshots


def check(root, rounds, baseline):
    wait_for_pool(root)
    for shell in ('fish', 'bash'):
        with TemporaryDirectory(dir=root / 'tmp') as work:
            # Keep the pool alive after each short-lived caller exits.
            term = Terminal(root, Path(work), shell)
            try:
                with term.stack:
                    settled(term)
                    isolation(root, Path(work))
                    for args in [('rev', b'abc\n', b'cba'),
                                 ('git hash-object --stdin', b'a\n', b'78981922613b2afb6025042ff6bd878ac1994e85')]:
                        elapsed = check_locks(term, *args, rounds)
                        if rounds and not baseline:
                            assert elapsed < 100, (shell, args[0], elapsed)
                    resources(term)
            finally:
                wait_for_pool(root)


if __name__ == '__main__':
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('prefix', type=Path)
    parser.add_argument('--rounds', type=int, help='Opt in to repeated timing samples per command')
    parser.add_argument('--baseline', action='store_true', help='Report the old polling time without a latency limit')
    args = parser.parse_args()
    prefix = args.prefix.resolve(strict=True)
    if not __debug__ or prefix.parent != Path.cwd() / 'build' or not prefix.name.startswith('pooltest-'):
        parser.error('Use a disposable Full installation under build/pooltest-*')
    if args.rounds is not None and not 3 <= args.rounds <= 100:
        parser.error('Use 3..100 samples per command')
    if args.baseline and args.rounds is None:
        parser.error('--baseline requires --rounds')
    check(prefix, args.rounds, args.baseline)
