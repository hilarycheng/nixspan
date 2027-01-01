if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[3] / 'tests/quiet.py'))['run'](__file__)

from pathlib import Path
import json
import os
import shutil
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
os.environ.setdefault('NIXSPAN_LIBDIR', '.')
from probe import ROOT, QUERIES


def verify(image, shell, reference):
    if os.name != 'nt':
        raise SystemExit('Run with an ordinary Windows account')
    import ctypes
    if ctypes.windll.shell32.IsUserAnAdmin():
        raise SystemExit('Do not run elevated')
    lab = Path(tempfile.mkdtemp(prefix='git-check-', dir=ROOT / 'build'))
    for name in ['bin', 'tmp', 'etc', 'home', 'repo']:
        (lab / name).mkdir()
    shutil.copyfile(image, lab / 'bin/git.exe')
    shutil.copyfile(image.with_suffix('.nx.dll'), lab / 'bin/git.nx.dll')
    fish = lab / 'bin/fish.exe'
    shutil.copyfile(shell, fish)
    (lab / 'etc/fstab').write_text('# isolated\n')
    (lab / 'etc/nixspan.conf').write_text('[user]\nhome = /home\n')
    root = lab / 'repo'
    env = {k: v for k, v in os.environ.items() if k.upper() in
           ('SYSTEMROOT', 'WINDIR', 'COMSPEC', 'SYSTEMDRIVE', 'USERNAME')}
    env.update(HOME=str(lab / 'home'), TEMP=str(lab / 'tmp'), TMP=str(lab / 'tmp'),
               PATH=str(reference.parent) + ';' + os.environ['SYSTEMROOT'] + '\\System32',
               GIT_CONFIG_NOSYSTEM='1', GIT_CONFIG_GLOBAL=str(lab / 'home/config'),
               GIT_CEILING_DIRECTORIES=str(lab), GIT_TERMINAL_PROMPT='0',
               GIT_OPTIONAL_LOCKS='0', LC_ALL='C', TERM='xterm-256color')
    cwd = root

    def run(args, native=False, check=False):
        e = dict(env, PATH='/bin', GIT_CONFIG_GLOBAL='/dev/null') if native else env
        r = subprocess.run(args, cwd=cwd, env=e, stdin=subprocess.DEVNULL,
                           capture_output=True, text=True, encoding='utf-8', errors='replace')
        if check and r.returncode:
            raise SystemExit(f'{args}: {r.stderr}')
        return r

    def git(*args):
        run([reference, *args], check=True)

    def scenarios():
        nonlocal cwd
        git('init', '-q', '-b', 'main')
        git('config', 'user.name', 'Fixture')
        git('config', 'user.email', 'fixture@example.invalid')
        git('config', 'init.defaultBranch', 'main')
        git('config', 'bash.showDirtyState', 'true')
        git('config', 'core.autocrlf', 'false')
        sub = root / 'sub'
        sub.mkdir()
        item = sub / 'item'
        item.write_bytes(b'base\n')
        git('add', '.')
        git('commit', '-qm', 'base')
        yield 'clean'
        git('branch', 'base')
        git('branch', '--set-upstream-to=base', 'main')
        item.write_bytes(b'stash\n')
        git('stash', 'push', '-q')
        item.write_bytes(b'committed\n')
        git('commit', '-qam', 'next')
        git('tag', 'v1')
        item.write_bytes(b'staged\n')
        git('add', '.')
        item.write_bytes(b'dirty\n')
        cwd = sub
        yield 'dirty'
        cwd = root
        git('checkout', '--detach', '-q')
        git('repack', '-ad')
        cwd = sub
        yield 'detached-packed'

    checks = []
    print(lab, flush=True)
    for state in scenarios():
        for query in QUERIES:
            ref = run([reference, *query.split()])
            cmd = '/bin/git ' + ' '.join("'" + a + "'" for a in query.split())
            actual = run([fish, '-N', '-P', '-c', cmd], True)
            expected = ref.stdout.replace(root.as_posix(), '/repo')
            ok = (ref.returncode, expected) == (actual.returncode, actual.stdout)
            row = dict(state=state, query=query, ok=ok, expected=[ref.returncode, expected],
                       actual=[actual.returncode, actual.stdout], stderr=actual.stderr)
            checks.append(row)
            if not ok:
                print(row, flush=True)
    run([fish, '-N', '-P', '-c', '/bin/git config demo.test changed'], True, True)
    if run([reference, 'config', 'demo.test'], check=True).stdout.strip() != 'changed':
        raise SystemExit('Git configuration did not persist')
    passed = sum(r['ok'] for r in checks)
    print(f'{passed}/{len(checks)}')
    return passed == len(checks)


if __name__ == '__main__':
    raise SystemExit(not verify(*[Path(arg).resolve(strict=True) for arg in sys.argv[1:]]))
