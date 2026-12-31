"""Build deterministic tar/gzip packages and a sync database for native libalpm."""
from contextlib import contextmanager
import gzip
import hashlib
from io import BytesIO
from pathlib import Path, PurePosixPath
import re
import sys
import tarfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'cross'))
from sign import sign
from pair import verify
from rules import executable_name

ARCH = 'nixspan_x86_64_v1'
EPOCH = 1704067200
# Launchers keep their containing directory open. Never make applications
# own, remove or replace the common, pre-existing base directories.
BASE_DIRS = frozenset(('bin/', 'etc/', 'ports/', 'usr/', 'usr/share/', 'usr/share/libalpm/',
                       'usr/share/libalpm/hooks/', 'etc/fish/', 'etc/pacman.d/', 'etc/pacman.d/hooks/'))


@contextmanager
def archive(path):
    with path.open('wb') as output, \
            gzip.GzipFile(filename='', mode='wb', fileobj=output, mtime=0, compresslevel=6) as stream, \
            tarfile.open(mode='w|', fileobj=stream, format=tarfile.GNU_FORMAT) as tar:
        yield tar


def put(tar, name, data=None):
    info = tarfile.TarInfo(name)
    info.mtime = EPOCH
    info.uid = info.gid = 65534
    info.uname = info.gname = 'nixspan'
    if data is None:
        info.type = tarfile.DIRTYPE
        info.mode = 0o700
        tar.addfile(info)
    else:
        info.mode = 0o700 if name.endswith(('.exe', '.sh')) else 0o600
        info.size = len(data)
        tar.addfile(info, BytesIO(data))


def safe_target(target):
    parts = target.split('/')
    if parts[0] not in ('bin', 'ports', 'usr', 'etc', 'share', 'lib', 'opt'):
        raise ValueError(target)
    for part in parts:
        if (not re.fullmatch(r'[A-Za-z0-9_.+@!\[\]{}-]+', part) or part.endswith('.')
                or re.fullmatch(r'CON|AUX|PRN|NUL|COM[1-9]|LPT[1-9]', part.split('.')[0], re.I)):
            raise ValueError(target)
    return target


class Repository:
    def __init__(self, path, key):
        self.path = path
        self.key = key
        self.path.mkdir(parents=True, exist_ok=True)
        self.records = {}
        self.owners = {}
        self.images = {}

    def add(self, name, version, description, license_id, files, depends=(), provides=(), *, replaces=(), conflicts=()):
        if not re.fullmatch('[a-z0-9][-a-z0-9+.]*', name) or name in self.records:
            raise ValueError(name)
        if not re.fullmatch(r'[a-zA-Z0-9_.+]+-[0-9]+', version):
            raise ValueError(version)
        if not files:
            raise ValueError('Empty package')
        dirs = set()
        size = 0
        for target, source in files.items():
            safe_target(target)
            if target.lower() in self.owners:
                raise ValueError(f'Duplicate owner for {target}')
            self.owners[target.lower()] = name
            if not source.is_file() or source.is_symlink() or source.stat().st_nlink != 1:
                raise ValueError(source)
            if target.lower().endswith('.exe'):
                executable_name(target, source)
            if target.lower().endswith(('.exe', '.dll')):
                self.images[target.lower()] = source
            if target.endswith('.nx.dll'):
                stub = target[:-7] + '.exe'
                verify(files[stub], source)
            size += source.stat().st_size
            dirs.update(f'{p}/' for p in PurePosixPath(target).parents if p != PurePosixPath('.'))
        filename = f'{name}-{version}-{ARCH}.pkg.tar.gz'
        package = self.path / filename
        lines = [f'pkgname = {name}', f'pkgbase = {name}', f'pkgver = {version}',
                 f'pkgdesc = {description}', f'builddate = {EPOCH}', 'packager = Nixspan',
                 f'size = {size}', f'arch = {ARCH}', f'license = {license_id}']
        lines.extend(f'depend = {dep}' for dep in depends)
        relations = {'provides': provides, 'replaces': replaces, 'conflict': conflicts}
        for field, values in relations.items():
            lines.extend(f'{field} = {value}' for value in values)
        with archive(package) as tar:
            put(tar, '.PKGINFO', ('\n'.join(lines) + '\n').encode())
            for directory in sorted(dirs - BASE_DIRS):
                put(tar, directory)
            for target, source in sorted(files.items()):
                put(tar, target, source.read_bytes())
        sign(self.key, package)
        with package.open('rb') as data:
            checksum = hashlib.file_digest(data, 'sha256').hexdigest()
        fields = dict(FILENAME=filename, NAME=name, BASE=name, VERSION=version, DESC=description,
                      CSIZE=package.stat().st_size, ISIZE=size, SHA256SUM=checksum,
                      LICENSE=license_id, ARCH=ARCH, BUILDDATE=EPOCH, PACKAGER='Nixspan')
        if depends:
            fields['DEPENDS'] = '\n'.join(depends)
        for field, values in relations.items():
            if values:
                fields['CONFLICTS' if field == 'conflict' else field.upper()] = '\n'.join(values)
        self.records[name] = fields
        return package

    def database(self):
        path = self.path / 'nixspan.db'
        with archive(path) as tar:
            for name, fields in sorted(self.records.items()):
                directory = name + '-' + fields['VERSION'] + '/'
                text = ''.join(f'%{field}%\n{value}\n\n' for field, value in fields.items())
                put(tar, directory)
                put(tar, directory + 'desc', text.encode())
        sign(self.key, path)
        return path
