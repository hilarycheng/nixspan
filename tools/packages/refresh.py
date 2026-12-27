"""Reissue a trusted Windows base with updated launchers and shell defaults."""
from pathlib import Path
import shutil
import sys
from tempfile import TemporaryDirectory

HERE = Path(__file__).resolve()
sys.path.insert(0, str(HERE.parent))
from release import bundle, checksum, defaults
from preinstall import build


def extract(source, destination):
    # Use the lifecycle test's archive validation before changing any files.
    import importlib.util
    spec = importlib.util.spec_from_file_location('release_check', HERE.parents[2] / 'tests/lifecycle/release.py')
    check = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(check)
    return check.extract(source, destination)


def refresh(source, target):
    if (not __debug__ or source.parent != Path.cwd() / 'build' or target.parent != source.parent
            or not all(p.name.startswith('releases-') for p in (source, target)) or target.exists()):
        raise ValueError('Use an existing and a new build/releases-* directory')
    with TemporaryDirectory(dir='build', prefix='releases-refresh-') as staging:
        folder = Path(staging).resolve()
        with TemporaryDirectory(dir='build') as scratch:
            root = extract(source, Path(scratch))
            defaults(root)
            bundle(root, folder / 'nixspan-windows-x64.zip', 'nixspan')
        for name in ('manifest.json', 'nixspan-bootstrap-packages.zip'):
            shutil.copyfile(source / name, folder / name)
        sums = ''.join(checksum(p) + '  ' + p.name + '\n' for p in sorted(folder.iterdir()))
        (folder / 'SHA256SUMS').write_bytes(sums.encode())
        build(folder)
        folder.rename(target)
    print('PASS verified portable release', target)


if __name__ == '__main__':
    refresh(Path(sys.argv[1]).resolve(strict=True), Path(sys.argv[2]).resolve())
