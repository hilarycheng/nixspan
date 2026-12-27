"""Install one trusted, pure Python library into an existing Nixspan venv."""
from contextlib import ExitStack
import os
from pathlib import Path
import stat
import sys
from tempfile import TemporaryDirectory
from zipfile import BadZipFile, ZipFile

# No user site, project imports, environment overrides or vendored Windows launchers.
if sys.platform != 'nixspan' or not (sys.flags.isolated and sys.flags.no_site):
    sys.exit('Run nxwheel from a Nixspan shell')
sys.path[:0] = ['/usr/libexec/nxwheel', '/usr/libexec/nxwheel/packaging-26.4-py3-none-any.whl']

import installer
from installer.destinations import SchemeDictionaryDestination
from installer.exceptions import InstallerError
from installer.sources import WheelFile
from installer.utils import parse_metadata_file
from packaging.specifiers import SpecifierSet
from packaging.utils import canonicalize_name, parse_wheel_filename
from packaging.version import Version


def target(directory):
    env = Path(directory).resolve(strict=True)
    config = (env / 'pyvenv.cfg').read_text(encoding='utf-8').splitlines()
    version = '.'.join(map(str, sys.version_info[:3]))
    if ('home = /bin' not in config or 'version = ' + version not in config
            or 'include-system-site-packages = false' not in config
            or (env / 'bin/python').read_bytes() != Path('/bin/python').read_bytes()):
        raise ValueError('Expected a matching, isolated Nixspan venv created with --copies')
    site = env / 'lib/python3.14/site-packages'
    if not site.is_dir() or site.resolve(strict=True) != site:
        raise ValueError('Missing or redirected venv site-packages')
    return site


def validate(archive, source, path):
    name, version, _, tags = parse_wheel_filename(path.name)
    wheel = parse_metadata_file(source.read_dist_info('WHEEL'))
    metadata = parse_metadata_file(source.read_dist_info('METADATA'))
    if (not any(str(t) == 'py3-none-any' for t in tags)
            or any(t.abi != 'none' or t.platform != 'any' for t in tags)
            or 'py3-none-any' not in wheel.get_all('Tag', [])
            or wheel['Root-Is-Purelib'] != 'true'):
        raise ValueError('Only py3-none-any libraries are supported')
    if (canonicalize_name(metadata.get('Name', '')) != name or
            Version(metadata.get('Version', '')) != version):
        raise ValueError('Wheel filename and metadata disagree')
    requires = metadata.get('Requires-Python', '')
    if not SpecifierSet(requires).contains('.'.join(map(str, sys.version_info[:3]))):
        raise ValueError('Requires Python ' + requires)
    if 'entry_points.txt' in source.dist_info_filenames:
        raise ValueError('Wheels with entry points are unsupported')
    for item in archive.infolist():
        parts = item.filename.rstrip('/').split('/')
        if (any(not part or part.endswith(('.', ' ')) or ':' in part or '\\' in part for part in parts)
                or parts[0].lower().endswith('.data') or stat.S_ISLNK(item.external_attr >> 16)
                or parts[-1].lower().endswith(('.pth', '.exe', '.dll', '.so', '.pyd', '.pyc'))):
            raise ValueError('Unsupported wheel member: ' + item.filename)
    source.validate_record(validate_contents=True)
    return name, version


def publish(source, site, rollback):
    # NTFS creates each name exclusively. A concurrent installation cannot
    # overwrite a file between an existence check and a replacing rename.
    for src in source.iterdir():
        dst = site / src.name
        if src.is_dir():
            dst.mkdir()
            rollback.callback(dst.rmdir)
            publish(src, dst, rollback)
        else:
            os.link(src, dst)
            rollback.callback(dst.unlink)


def install(directory, path):
    site = target(directory)
    with ZipFile(path) as archive, TemporaryDirectory(dir=site, prefix='.nxwheel-') as tmp:
        source = WheelFile(archive)
        name, version = validate(archive, source, path)
        destination = SchemeDictionaryDestination({'purelib': tmp}, '/bin/python3', 'posix')
        installer.install(source, destination, {'INSTALLER': b'nxwheel\n'})
        with ExitStack() as rollback:
            publish(Path(tmp), site, rollback)
            rollback.pop_all()
    print('Installed', name, version)


if __name__ == '__main__':
    if sys.argv[1:] in (['--help'], ['-h']):
        print('Usage: nxwheel VENV LIBRARY.whl\nInstalls one trusted py3-none-any library without resolving dependencies.')
    elif sys.argv[1:] == ['--version']:
        print('PyPA installer', installer.__version__)
    elif len(sys.argv) != 3:
        sys.exit('Usage: nxwheel VENV LIBRARY.whl')
    else:
        try:
            install(sys.argv[1], Path(sys.argv[2]))
        except (OSError, BadZipFile, InstallerError, ValueError, KeyError) as exc:
            sys.exit('nxwheel: ' + str(exc))
