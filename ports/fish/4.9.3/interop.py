"""Stage optional pinned Windows Git and Oh My Fish in an isolated test prefix."""
from argparse import ArgumentParser
import hashlib
from pathlib import Path, PurePosixPath
import shutil
import stat
import subprocess
import tarfile
import tempfile
from zipfile import ZipFile

GIT = 'MinGit-2.56.1.2-64-bit.zip'
OMF = '043699af326b1d4fcfaf1b2e591d830d1d53506a'
THEME = '38a404d533f49c402f4a9212319ce70395d740d8'
ARCHIVES = {
    GIT: ('https://github.com/git-for-windows/git/releases/download/v2.56.1.windows.2/' + GIT,
          'e9a9cad9be796c049d2bf709aadb728d85615011675b8e0c67548bda66f30d28'),
    'omf.tar.gz': ('https://codeload.github.com/oh-my-fish/oh-my-fish/tar.gz/' + OMF,
                   '58ddf98db4c3be02908047384e4e39b01b332396028d047fab7c13b41e82cc06'),
    'theme.tar.gz': ('https://codeload.github.com/oh-my-fish/theme-default/tar.gz/' + THEME,
                     'df59d8c33f14d757f0969eeed2ad497fa3a5e1167929f88f6160713cbe445b91'),
}


def write(root, name, stream):
    path = PurePosixPath(name)
    if not path.parts or path.is_absolute() or '..' in path.parts or ':' in name or '\\' in name:
        raise ValueError(f'Unexpected archive member {name}')
    dest = root.joinpath(*path.parts)
    dest.parent.mkdir(parents=True, exist_ok=True)
    with stream, dest.open('xb') as out:
        shutil.copyfileobj(stream, out)


def stage(data, prefix, key):
    if key == GIT:
        with ZipFile(data) as archive:
            for f in archive.infolist():
                if stat.S_ISLNK(f.external_attr >> 16):
                    raise ValueError(f'Unexpected ZIP symlink {f.filename}')
                if not f.is_dir():
                    write(prefix / 'git', f.filename, archive.open(f))
        return
    theme = key == 'theme.tar.gz'
    root = prefix / ('omf/themes/default' if theme else 'omf')
    package = ('theme-default-' + THEME if theme else 'oh-my-fish-' + OMF) + '/'
    with tarfile.open(fileobj=data) as archive:
        for f in archive:
            if f.isdir():
                continue
            if not f.name.startswith(package) or not (f.isfile() or f.issym()):
                raise ValueError(f'Unexpected tar member {f.name}')
            # Resolve OMF's five package aliases inside the verified archive.
            # The Windows target needs no symlink creation rights.
            write(root, f.name[len(package):], archive.extractfile(f))


def prepare(prefix, cache, offline):
    if prefix.exists() or prefix.is_symlink():
        raise SystemExit('Choose a new interop directory')
    cache.mkdir(parents=True, exist_ok=True)
    prefix.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=prefix.parent) as d:
        work = Path(d)
        for name, (url, digest) in ARCHIVES.items():
            source = cache / name
            if not source.exists():
                if offline:
                    raise SystemExit(f'Missing {name} in offline cache')
                source = work / name
                subprocess.run(['curl', '--proto', '=https', '--proto-redir', '=https', '-fsSL',
                                '--retry', '2', '--remove-on-error', '-o', source, url], check=True)
            with source.open('rb') as data:
                if hashlib.file_digest(data, 'sha256').hexdigest() != digest:
                    raise SystemExit(f'{name} failed SHA-256 verification')
                data.seek(0)
                stage(data, work / 'interop', name)
            if source.parent == work:
                shutil.copyfile(source, cache / name)
        # Reconstructing an absolute drive path from split components adds
        # an extra slash. Never reinterpret a drive name as a UNC server.
        change = Path(__file__).resolve().with_name(f'omf-{OMF[:8]}-drive-paths.patch')
        subprocess.run(['patch', '--batch', '--forward', '--fuzz=0', '-p1', '-i', change],
                       cwd=work / 'interop/omf', check=True)
        (work / 'interop').rename(prefix)
    print(f'Staged {GIT}, Oh My Fish {OMF} and default theme {THEME} in {prefix}')


if __name__ == '__main__':
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('prefix', type=Path)
    parser.add_argument('--cache', default=Path('build/interop'), type=Path)
    parser.add_argument('--offline', action='store_true')
    args = parser.parse_args()
    prepare(args.prefix, args.cache, args.offline)
