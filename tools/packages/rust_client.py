"""Build pinned Windows console clients with a private, offline Cargo registry."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tarfile
import tempfile
import tomllib


def unpack(path, digest, target):
    with path.open('rb') as file:
        if hashlib.file_digest(file, 'sha256').hexdigest() != digest:
            raise ValueError(path)
    with tarfile.open(path) as tar:
        members = [item for item in tar if item.name != 'ripgrep-16.0.0/HomebrewFormula']
        if not all(item.isfile() or item.isdir() for item in members):
            raise ValueError(path)
        tar.extractall(target, members=members, filter='data')


def compile_client(work, archive, digest, directory, name, *, lock=None):
    inputs = Path('build/win-tools-src')
    unpack(inputs / archive, digest, work)
    root = work / directory
    if lock is not None:
        # Some upstream source archives omit the generated lock file.
        with (root / 'Cargo.lock').open('xb') as out:
            out.write(lock.read_bytes())
    vendor, home = work / 'vendor', work / 'home'
    vendor.mkdir()
    home.mkdir()
    for pkg in tomllib.loads((root / 'Cargo.lock').read_text(encoding='utf-8'))['package']:
        if 'source' not in pkg:
            continue
        if pkg['source'] != 'registry+https://github.com/rust-lang/crates.io-index':
            raise ValueError(pkg['source'])
        base = pkg['name'] + '-' + pkg['version']
        crate = inputs / (name + '-crates') / (base + '.crate')
        if not crate.is_file():
            crate = inputs / 'rg-crates' / (base + '.crate')
        if not crate.is_file():
            crate = inputs / 'fd-crates' / (base + '.crate')
        unpack(crate, pkg['checksum'], vendor)
        path = vendor / base
        files = {f.relative_to(path).as_posix(): hashlib.sha256(f.read_bytes()).hexdigest()
                 for f in path.rglob('*') if f.is_file()}
        (path / '.cargo-checksum.json').write_text(json.dumps(dict(package=pkg['checksum'], files=files)))
    (home / 'config.toml').write_text('[source.crates-io]\nreplace-with="vendor"\n[source.vendor]\n'
                                      f'directory="{vendor.as_posix()}"\n[net]\noffline=true\n')
    env = dict(os.environ, CARGO_HOME=str(home), CARGO_NET_OFFLINE='true',
               RUSTFLAGS='-C target-feature=+crt-static -C linker=lld-link.exe -C control-flow-guard=yes')
    subprocess.run(['cargo', 'build', '--locked', '--offline', '--release', '--bin', name],
                   check=True, cwd=root, env=env)
    return root / 'target/release' / (name + '.exe')


def build(archive, digest, directory, name):
    with tempfile.TemporaryDirectory(dir='build') as scratch:
        work = Path(scratch).resolve()
        exe = compile_client(work, archive, digest, directory, name)
        subprocess.run([exe, '--version'], check=True)
        dest = Path('build/clang/ports')
        dest.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(exe, dest / exe.name)
        shutil.copyfile(work / directory / 'LICENSE-MIT', dest / (name + '-LICENSE'))
