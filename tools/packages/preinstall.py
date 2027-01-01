"""Create a second portable ZIP with the full offline catalogue installed."""
import json
from pathlib import Path
import subprocess
import time
import sys
from contextlib import contextmanager
from tempfile import TemporaryDirectory
from zipfile import ZipFile

HERE = Path(__file__).resolve()
sys.path.insert(0, str(HERE.parent))
from release import bundle, checksum
import rules
sys.path.insert(0, str(HERE.parents[2] / 'tests/lifecycle'))
from offline import run, ssh_prompt, wait_for_pool
import cpython
import neovim


def probe_startup(root):
    """Retry a cold daemon connection before starting any package transaction."""
    for attempt in range(3):
        probe = subprocess.run([root / 'bin/fish.exe', '-N', '-P', '-c', 'true'],
                               cwd=root / 'home', input=b'', capture_output=True,
                               creationflags=subprocess.CREATE_NO_WINDOW, timeout=30)
        if not probe.returncode and not probe.stderr:
            return
        if (attempt == 2 or probe.returncode != 125 or
                probe.stderr.strip() != b'nixspan: session daemon unavailable'):
            raise RuntimeError(probe)
        print('Session daemon unavailable during startup probe, retrying', flush=True)
        time.sleep(2)


@contextmanager
def installation(archive, work, *, flat=False):
    with TemporaryDirectory(dir='build', prefix='pooltest-zip ') as tmp:
        root = Path(tmp).resolve()
        archive.extractall(work)
        stage = work if flat else work / 'nixspan'
        for item in stage.iterdir():
            item.rename(root / item.name)
        try:
            probe_startup(root)
            yield root
        finally:
            wait_for_pool(root)


def verify(root, manifest):
    expected = {name + ' ' + info['VERSION'] for key in ('base', 'packages')
                for name, info in manifest[key].items()}
    actual = set(run(root, 'pacman -Q').decode().splitlines())
    if actual != expected:
        raise ValueError(actual ^ expected)
    images = {p.relative_to(root).as_posix().lower() for p in root.rglob('*')
              if p.suffix.lower() in ('.exe', '.dll')}
    if images != set(manifest['executables']):
        raise ValueError(images ^ set(manifest['executables']))
    print('PASS', len(actual), 'installed packages and', len(images), 'images', flush=True)


def build(folder):
    info = rules.identity()
    rules.verify_runtime()
    rules.require(json.loads((folder / 'manifest.json').read_bytes())['release'] == info,
                  'Only preinstall the active MINI build')
    source = folder / 'nixspan-windows-x64.zip'
    target = folder / 'nixspan-full-windows-x64.zip'
    if target.exists() or folder.parent != Path.cwd() / 'build' or not folder.name.startswith('releases'):
        raise ValueError('Use a completed release under build/releases* without an existing full ZIP')
    hashes = {name: sha for sha, name in (line.split() for line in
              (folder / 'SHA256SUMS').read_text().splitlines())}
    if checksum(source) != hashes[source.name]:
        raise ValueError(source)
    with TemporaryDirectory(dir='build', prefix='pooltest-full ') as tmp:
        work = Path(tmp).resolve()
        with ZipFile(source) as archive, installation(archive, work) as root:
            if checksum(root / 'manifest.json') != hashes['manifest.json']:
                raise ValueError('Embedded manifest mismatch')
            manifest = json.loads((root / 'manifest.json').read_bytes())
            if 'neovim' in manifest['packages']:
                neovim.transaction(root)
            if 'python' in manifest['packages']:
                cpython.transaction(root)
            run(root, 'pacman -S --noconfirm nixspan-tools', b'installing nixspan-tools', timeout=360)
            verify(root, manifest)
            # Restore the original home and empty cache, logs and temporary directory.
            for directory in ('home', 'tmp', 'var/log', 'var/cache'):
                sub = root / directory
                if sub.exists():
                    sub.rename(work / directory.replace('/', '-'))
                prefix = 'nixspan/' + directory + '/'
                for item in archive.infolist():
                    if item.filename.startswith(prefix):
                        archive.extract(item, work)
                (work / 'nixspan' / directory).rename(sub)
            if 'man-db' in manifest['packages']:
                # Build from the final installed set. Only portable manual paths
                # belong in the index. Verify it again after moving the ZIP.
                run(root, 'mandb -qc', timeout=300)
                run(root, 'whatis groff', b'front end')
                wait_for_pool(root)
            output = work / target.name
            bundle(root, output, 'nixspan')
        with ZipFile(output) as archive, installation(archive, work) as moved:
            if archive.testzip() is not None:
                raise ValueError('Invalid ZIP')
            verify(moved, manifest)
            run(moved, 'pacman -Syu --noconfirm', b'nothing to do', shell='bash')
            run(moved, 'git --version', b'git version')
            peer = HERE.parents[2] / 'ports/openssh/10.6p2/verify.py'
            subprocess.run([sys.executable, '-B', peer, moved], check=True, timeout=600)
            run(moved, 'tmux -V', b'tmux', shell='bash')
            run(moved, 'functions --details fish_prompt', b'/usr/share/omf/', interactive=True)
            ssh_prompt(moved)
            if (moved / 'usr/libexec/omf/query.awk').is_file():
                run(moved, 'omf list', b'bobthefish', interactive=True)
            if 'man-db' in manifest['packages']:
                run(moved, 'man -w groff', b'/usr/share/man/man1/groff.1')
                run(moved, 'apropos multiplexer', b'tmux', shell='bash')
            if 'nixspan-man-pages' in manifest['packages']:
                run(moved, 'man -w 1fish echo', b'/usr/share/man/man1/echo.1fish')
                run(moved, 'whatis ls', b'list directory contents', shell='bash')
                if manifest['packages']['nixspan-man-pages']['VERSION'] != '1-1':
                    run(moved, 'man -w 7 nixspan', b'/usr/share/man/man7/nixspan.7')
            if 'neovim' in manifest['packages']:
                neovim.smoke(moved)
            if 'vi' in manifest['packages']:
                run(moved, 'vi --version', b'Vi IMproved 9.1')
            if 'python' in manifest['packages']:
                cpython.smoke(moved)
            if 'python-installer' in manifest['packages']:
                run(moved, 'nxwheel --version', b'PyPA installer 1.1.0', shell='bash')
        digest = checksum(output)
        sums = folder / 'SHA256SUMS'
        updated = work / 'checks'
        updated.write_bytes(sums.read_bytes().rstrip() + f'\n{digest}  {target.name}\n'.encode())
        output.rename(target)
        try:
            updated.replace(sums)
        except OSError:
            target.unlink()
            raise
    print('PASS relocated full installation and cleanup')


if __name__ == '__main__':
    import runpy
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tools/quiet_build.py'))['quiet_build']()
    build(Path(sys.argv[1]).resolve(strict=True))
