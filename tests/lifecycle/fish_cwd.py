"""Run on a disposable Windows installation with Git, coreutils and OMF."""
from argparse import ArgumentParser
from pathlib import Path
import subprocess as sp
import sys
from tempfile import TemporaryDirectory
import time

sys.path.insert(0, str(Path(__file__).resolve().parent))
from interrupt import env_for, in_use
from offline import wait_for_pool


def drive(path):
    return '/' + path.drive[0].lower() + path.as_posix()[2:]


def exercise(root, shell, rounds, external):
    env = env_for(root, root / 'tmp')
    env.update(GIT_CONFIG_NOSYSTEM='1', GIT_CONFIG_GLOBAL='/dev/null', GIT_TERMINAL_PROMPT='0')
    setup = 'source /etc/fish/nixspan.fish'
    args = [root / 'bin' / shell, '-N', '-i', '-C', setup, '-c']

    def fish(script, timeout=90):
        p = sp.run([*args, script], cwd=root / 'home', env=env, capture_output=True,
                   input=b'', timeout=timeout, creationflags=sp.CREATE_NO_WINDOW)
        assert not p.returncode and not p.stderr, (p.returncode, p.stderr[:600], p.stdout[-350:])
        return p.stdout

    config = root / 'etc/fstab'
    original = config.read_bytes()
    with (TemporaryDirectory(dir=root.parent, prefix='cwd \u9999\u6e2f ') as folder,
          TemporaryDirectory(dir=external or root.parent, prefix='external \u9999\u6e2f ') as outside):
        work = Path(folder)
        first, second = work / 'mounted' / 'inside', Path(outside) / 'outside'
        first.mkdir(parents=True)
        second.mkdir()
        try:
            for n in (1, 12):
                wait_for_pool(root)
                # Four built-ins plus twelve entries fill the table exactly.
                target = first.parent.as_posix().replace(' ', r'\040')
                config.write_bytes(''.join(f'{target} /work{i} ntfs defaults 0 0\n'
                                           for i in range(n)).encode())
                if n == 1:
                    for repo in (first, second):
                        (repo / 'marker').write_bytes(repo.name.encode())
                        env['NX_REPO'] = drive(repo)
                        fish(f'cd "$NX_REPO" && git init -q -b {repo.name} && git add marker && '
                             'git -c user.name=Test -c user.email=x@example.invalid commit -qm fixture')
                env['NX_REPO'] = drive(second)
                pairs = rounds if n == 12 else 1
                script = f"""
                    cd /work0; and command ls -lA >/dev/null; and git --version; or exit 9
                    for i in (seq 1 {pairs})
                        for branch in inside outside
                            if test $branch = inside
                                cd /work0/inside; or exit 10
                            else
                                cd "$NX_REPO"; or exit 11
                            end
                            command ls -la >/dev/null; or exit 12
                            test (command cat marker) = $branch; or exit 13
                            test (git symbolic-ref --short HEAD) = $branch; or exit 14
                            git status --short --branch; or exit 15
                            fish_prompt; fish_right_prompt; echo
                        end
                    end
                    cd /{second.drive[0].lower()}; and git --version
                """
                out = fish(script, timeout=max(90, pairs * 2))
                for branch in (b'inside', b'outside'):
                    assert out.count(b'## ' + branch + b'\n') == pairs, out[-350:]
                assert out.count(b' on ') == pairs * 2, out[-350:]
                assert out.count(b'git version') == 2
                print('PASS mounts', n, 'repo changes', pairs * 2, flush=True)
        finally:
            config.write_bytes(original)
            wait_for_pool(root)

    # A write handle blocks the launcher's read-only image pin.
    # The trace must identify the failed operation without printing argv.
    trace = dict(env, NIXSPAN_POOL_TRACE='1')
    with (root / 'bin/ls.exe').open('r+b'):
        p = sp.run([*args, 'command ls trace-private; echo rc=$status; git --version'],
                   cwd=root / 'home', env=trace, input=b'', capture_output=True,
                   timeout=60, creationflags=sp.CREATE_NO_WINDOW)
    assert b'pool-fail ls stage=tool-open errno=16 win32=32 ' in p.stderr, p.stderr[-800:]
    assert all(b'trace-private' not in line for line in p.stderr.splitlines() if line.startswith(b'pool-fail'))
    assert p.stdout.startswith(b'rc=1\n') and b'git version' in p.stdout, p.stdout
    print('PASS sharing violation and next command', flush=True)
    wait_for_pool(root)

    # Stop the daemon with a worker blocked on stdin. Fish must recover
    # without replaying cat or executing the next append twice.
    with TemporaryDirectory(dir=root / 'tmp') as name:
        here = Path(name)
        with sp.Popen([*args, 'git --version; command cat > captured; read -l next; '
                       'command echo once >> ran; git --version'], env=env, cwd=here,
                      stdin=sp.PIPE, stdout=sp.PIPE, stderr=sp.PIPE, creationflags=sp.CREATE_NO_WINDOW) as p:
            try:
                deadline = time.monotonic() + 30
                while not ((here / 'captured').exists() and in_use(root / 'bin/cat.exe')):
                    if p.poll() is not None or time.monotonic() > deadline:
                        raise RuntimeError('Fish did not reach the restart test')
                    time.sleep(.02)
                pool = root / 'bin/nxpool.exe'
                sp.run([pool, 'stop'], env=env, cwd=here, capture_output=True, check=True, timeout=15)
                while sp.run([pool, 'status'], env=env, cwd=here, capture_output=True, timeout=8).returncode != 125:
                    if time.monotonic() > deadline:
                        raise TimeoutError('Pool did not stop')
                    time.sleep(.05)
                out, err = p.communicate(b'go\n', timeout=45)
                assert not p.returncode and not err and out.count(b'git version') == 2, (out, err)
                assert not (here / 'captured').read_bytes()
                assert (here / 'ran').read_bytes() == b'once\n'
                print('PASS worker loss, session recovery and single execution', flush=True)
            finally:
                if p.poll() is None:
                    p.kill()
                    p.communicate(timeout=10)


if __name__ == '__main__':
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('prefix', type=Path)
    parser.add_argument('--launcher', choices=['fish.exe', 'fish-pool.exe'], default='fish.exe')
    parser.add_argument('--rounds', type=int, default=5)
    parser.add_argument('--external', type=Path, help='Scratch directory on a second local NTFS drive')
    args = parser.parse_args()
    root = args.prefix.resolve(strict=True)
    if not __debug__ or root.parent != Path.cwd() / 'build' or not root.name.startswith('pooltest-'):
        parser.error('Use an isolated installation under build/pooltest-*')
    if not 1 <= args.rounds <= 1000:
        parser.error('Use 1..1000 rounds')
    try:
        exercise(root, args.launcher, args.rounds, args.external)
    finally:
        wait_for_pool(root)
