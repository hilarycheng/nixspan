"""Check Oh My Fish package operations against two offline Git repositories."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

from hashlib import sha256
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

sys.path.insert(0, str(Path(__file__).resolve().parent))
from interrupt import env_for
from offline import wait_for_pool


def snapshot(root):
    shared = root / 'usr/share/omf'
    return {p.relative_to(shared): sha256(p.read_bytes()).digest()
            for p in shared.rglob('*') if p.is_file()}


def exercise(root, work):
    initial = snapshot(root)
    base = '/tmp/' + work.name
    home = work / 'user'
    user = home / '.config/omf'
    user.mkdir(parents=True)
    (home / '.config/fish/functions').mkdir(parents=True)
    (home / '.cache/omf').mkdir(parents=True)
    repo = work / 'index'
    (repo / 'packages').mkdir(parents=True)
    # Absolute paths for a realistic repository exceed a single Windows
    # command line. Match across the first and last entries, too.
    for i in range(384):
        (repo / f'packages/sample-plugin-{i:03}').write_text(
            f'type = plugin\ndescription = example plugin {i}\n', encoding='ascii', newline='\n')
    theme = work / 'theme'
    (theme / 'functions').mkdir(parents=True)
    # Only file transport can be used by this test. Resolve the supplied
    # default index locally without changing any packaged repository list.
    (work / 'gitconfig').write_text(
        f'[url "file://{base}/index"]\n\tinsteadOf = https://github.com/oh-my-fish/packages-main\n'
        '[user]\n\tname = Nixspan Test\n\temail = test@example.invalid\n', encoding='ascii')
    env = env_for(root, work)
    env.update(GIT_CONFIG_NOSYSTEM='1', GIT_CONFIG_GLOBAL=base + '/gitconfig',
               GIT_ALLOW_PROTOCOL='file', GIT_TERMINAL_PROMPT='0')

    def run(cmd, expected=b'', *, interactive=True, reject=False):
        args = [root / 'bin/fish.exe', '-N']
        if interactive:
            args.extend(['-i', '-C', f'set -gx HOME {base}/user; source /etc/fish/nixspan.fish'])
        else:
            args.append('-P')
        result = subprocess.run([*args, '-c', cmd], input=b'', capture_output=True, env=env,
                                creationflags=subprocess.CREATE_NO_WINDOW, timeout=60, cwd=work)
        ok = 0 < result.returncode < 125 if reject else result.returncode == 0
        assert ok and expected in result.stdout + result.stderr, (
            cmd, result.returncode, result.stdout[:550], result.stderr[:820])
        if not reject:
            assert not result.stderr, (cmd, result.stderr[:750])
        return result.stdout

    def publish(directory, version):
        if not (directory / '.git').exists():
            run('git -C ' + directory.name + ' init -q -b master', interactive=False)
        run(f'git -C {directory.name} add . && git -C {directory.name} commit -q -m release-{version}',
            interactive=False)

    def update(version):
        (theme / 'functions/fish_prompt.fish').write_text(
            f'function fish_prompt\n    echo NXTHEME{version}\nend\n', encoding='ascii', newline='\n')
        publish(theme, version)
        (repo / 'packages/nxdemo').write_text(
            f'type = theme\nrepository = file://{base}/theme\nbranch = master\n'
            f'description = offline theme {version}\n', encoding='ascii', newline='\n')
        publish(repo, version)

    run('echo $OMF_CONFIG', f'{base}/user/.config/omf'.encode())
    run('omf --help', b'fish shell framework')
    run('omf help theme', b'Activate theme by name')
    run('omf --version', b'043699af')
    run('omf channel', b'pacman')
    run('omf channel dev', b'pacman', reject=True)
    run('omf destroy', b'pacman', reject=True)
    run('omf list; test "$PATH" = /bin', b'bobthefish')
    run('omf theme bobthefish; functions --details fish_prompt', b'/themes/bobthefish/functions/')
    run('omf theme default; functions --details fish_prompt', b'/themes/default/functions/')
    update(1)
    run('omf search nxdemo', b'offline theme 1')
    result = run('omf search "sample-plugin-(000|383)"', b'example plugin 0')
    assert b'example plugin 383' in result and b'example plugin 20' not in result
    run('omf install nxdemo', b'nxdemo')
    installed = user / 'themes/nxdemo'
    assert (installed / '.git').is_dir() and not (root / 'usr/share/omf/themes/nxdemo').exists()
    run('omf theme nxdemo; functions --details fish_prompt', b'/.config/omf/themes/nxdemo/')
    run('fish_prompt', b'NXTHEME1')
    update(2)
    run('omf update nxdemo')
    run('omf search nxdemo', b'offline theme 2')
    run('fish_prompt', b'NXTHEME2')
    repo.rename(work / 'index-offline')
    theme.rename(work / 'theme-offline')
    run('fish_prompt', b'NXTHEME2')
    run('omf list', b'nxdemo')
    run('omf remove bobthefish', b'pacman', reject=True)
    run('omf update omf', b'pacman', reject=True)
    run('omf update ../pkg', b'Invalid user package name', reject=True)
    run('omf theme default; omf remove nxdemo', b'nxdemo')
    assert not installed.exists()
    assert (user / 'theme').read_text().strip() == 'default'
    assert b'nxdemo' not in run('omf list', b'bobthefish')
    assert initial == snapshot(root)


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve(strict=True)
    if not __debug__ or root.parent != Path.cwd() / 'build' or not root.name.startswith('pooltest-'):
        sys.exit('Use a disposable pooltest prefix')
    with TemporaryDirectory(prefix='omf-', dir=root / 'tmp') as folder:
        try:
            exercise(root, Path(folder))
        finally:
            wait_for_pool(root)
