"""Render Fish's upstream Sphinx manuals using its own locked dependencies."""
from hashlib import file_digest
import os
from pathlib import Path
import subprocess
import sys
import tarfile
import tomllib
from zipfile import ZipFile

PORT = Path(__file__).resolve().parents[1] / 'fish/4.9.3'
sys.path.insert(0, str(PORT))
from build import FISH_SHA256, VERSION


def verify(path, sha):
    with path.open('rb') as source:
        if file_digest(source, 'sha256').hexdigest() != sha:
            raise ValueError(path)


def dependencies(lock):
    packages = {p['name']: p for p in tomllib.loads(lock)['package']}
    selected = {}

    def select(name):
        if name in selected:
            return
        package = packages[name]
        # The lock lists binary wheels for newer CPython versions.
        # Use MarkupSafe's pure Python fallback on the 3.12 build host.
        dist = package['sdist'] if name == 'markupsafe' else next(
            w for w in package['wheels'] if w['url'].endswith('-none-any.whl'))
        if not dist['url'].startswith('https://files.pythonhosted.org/packages/'):
            raise ValueError(dist['url'])
        selected[name] = (dist['url'], dist['hash'].removeprefix('sha256:'))
        for dep in package.get('dependencies', []):
            select(dep['name'])
    select('sphinx')
    return selected


def sphinx(lock, cache, site):
    for name, (url, digest) in dependencies(lock.read_text('utf8')).items():
        path = cache / url.rsplit('/', 1)[1]
        verify(path, digest)
        if name == 'markupsafe':
            with tarfile.open(path) as arc:
                for member in arc:
                    if member.isfile() and '/src/markupsafe/' in member.name and member.name.endswith('.py'):
                        dst = site / 'markupsafe' / Path(member.name).name
                        dst.parent.mkdir(parents=True, exist_ok=True)
                        dst.write_bytes(arc.extractfile(member).read())
        else:
            with ZipFile(path) as arc:
                arc.extractall(site)


def manuals(build, work, destination):
    archive = build / f'fish/fish-{VERSION}.tar.xz'
    verify(archive, FISH_SHA256)
    with tarfile.open(archive) as source:
        for member in source:
            if not member.isfile():
                continue
            _, rel = member.name.split('/', 1)
            if rel.startswith('doc_src/') or rel in ('uv.lock', 'Cargo.toml', 'CONTRIBUTING.rst',
                                                      'CHANGELOG.rst', 'build_tools/git_version_gen.sh'):
                source.extract(member, work, filter='data')
    fish = work / f'fish-{VERSION}'
    site = work / 'site'
    sphinx(fish / 'uv.lock', build / 'win-tools-src/sphinx', site)
    # Route upstream's Unix version probe through the same Windows host
    # adapter used by the shell build. Leave the original script intact.
    script = fish / 'build_tools/git_version_gen.sh'
    script.rename(script.with_suffix('.orig.sh'))
    launcher = work / 'version.exe'
    subprocess.run(['rustc', PORT / 'version.rs', '-o', launcher], check=True)
    launcher.rename(script)
    env = dict(os.environ, SOURCE_DATE_EPOCH='1704067200', PYTHONUTF8='1')
    subprocess.run([sys.executable, '-B', '-S', Path(__file__).resolve(), site, fish / 'doc_src',
                    destination, work / 'cache'], env=env, cwd=fish, check=True)
    for rst in (fish / 'doc_src/cmds').glob('*.rst'):
        if not rst.name.endswith('.inc.rst') and not (destination / rst.with_suffix('.1').name).is_file():
            raise ValueError('Missing manual for ' + rst.name)
    if not (destination / 'fish-tutorial.1').is_file():
        raise ValueError('Missing Fish tutorial')


if __name__ == '__main__':
    if sys.argv[1:] == ['--list-inputs']:
        archive = Path(f'build/fish/fish-{VERSION}.tar.xz')
        verify(archive, FISH_SHA256)
        with tarfile.open(archive) as source:
            lock = source.extractfile(f'fish-{VERSION}/uv.lock').read().decode('utf8')
        for url, digest in dependencies(lock).values():
            print(digest, url)
        sys.exit(0)
    site, source, out, cache = map(Path, sys.argv[1:])
    sys.path.insert(0, str(site))
    from sphinx.application import Sphinx
    app = Sphinx(source, source, out, cache, 'man', status=None, warningiserror=True)
    # Sphinx document names always use POSIX separators, even when
    # upstream obtains the command list using a Windows glob.
    app.config.man_pages = [(name.replace(os.sep, '/'), *rest)
                            for name, *rest in app.config.man_pages]
    app.build()
    sys.exit(app.statuscode)
