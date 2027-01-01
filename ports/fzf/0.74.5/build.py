"""Build the Windows console client from a local, checksum-locked Go proxy."""
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tarfile
import tempfile
import zipfile


def checked(name, sha256):
    path = Path('build/win-tools-src') / name
    with path.open('rb') as file:
        if hashlib.file_digest(file, 'sha256').hexdigest() != sha256:
            raise ValueError(path)
    return path


def build(work):
    source = checked('fzf_0.74.5.orig.tar.gz',
                     '4167bf94b6adb280a53a467bc7a3ce3e4c9cfe34a6f03e89e557afa233c79309')
    compiler = checked('go1.27.5.windows-amd64.zip',
                       'd32fac0b088b92c35df5c230fd5e8a71f3b68c5196c5c53dd349cbcb989e1847')
    with zipfile.ZipFile(compiler) as zip_file:
        zip_file.extractall(work)
    with tarfile.open(source) as tar:
        tar.extractall(work, filter='data')
    project = work / 'junegunn-fzf-23e0dc1'
    lock = (project / 'go.sum').read_bytes()
    proxy = Path('build/win-tools-src/fzf-mods').resolve(strict=True)
    env = dict(os.environ, GOENV='off', GOTOOLCHAIN='local', GOPROXY=proxy.as_uri(),
               GOWORK='off', CGO_ENABLED='0', GOCACHE=str(work / 'cache'), GOPATH=str(work / 'path'),
               GOROOT=str(work / 'go'), GOFLAGS='-modcacherw')
    go = work / 'go/bin/go.exe'
    subprocess.run([go, 'build', '-mod=readonly', '-trimpath', '-buildvcs=false',
                    '-ldflags', '-s -w -X main.version=0.74.5 -X main.revision=23e0dc1',
                    '-o', 'fzf.exe', '.'], env=env, cwd=project, check=True)
    if lock != (project / 'go.sum').read_bytes():
        raise ValueError('Unexpected change to the upstream Go checksums')
    subprocess.run([project / 'fzf.exe', '--version'], check=True)
    dest = Path('build/clang/ports')
    dest.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(project / 'fzf.exe', dest / 'fzf.exe')
    shutil.copyfile(project / 'LICENSE', dest / 'fzf-LICENSE')


if __name__ == '__main__':
    import runpy
    runpy.run_path(str(Path(__file__).resolve().parents[3] / 'tools/quiet_build.py'))['quiet_build']()
    with tempfile.TemporaryDirectory(dir='build') as scratch:
        build(Path(scratch).resolve())
