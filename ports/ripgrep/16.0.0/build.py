"""Compile upstream ripgrep on Windows using the crates in its own lockfile."""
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


def build(work):
    inputs = Path('build/win-tools-src')
    unpack(inputs / 'ripgrep-16.0.0.tar.gz',
           '17e7a1a0db80ed9618a0963c7ae4aecb8fce25c70cf7ebed514daf2b38a0d153', work)
    root = work / 'ripgrep-16.0.0'
    vendor, home = work / 'vendor', work / 'home'
    vendor.mkdir()
    home.mkdir()
    for pkg in tomllib.loads((root / 'Cargo.lock').read_text(encoding='utf-8'))['package']:
        if 'source' not in pkg:
            continue
        if pkg['source'] != 'registry+https://github.com/rust-lang/crates.io-index':
            raise ValueError(pkg['source'])
        base = pkg['name'] + '-' + pkg['version']
        unpack(inputs / 'rg-crates' / (base + '.crate'), pkg['checksum'], vendor)
        path = vendor / base
        files = {f.relative_to(path).as_posix(): hashlib.sha256(f.read_bytes()).hexdigest()
                 for f in path.rglob('*') if f.is_file()}
        (path / '.cargo-checksum.json').write_text(json.dumps(dict(package=pkg['checksum'], files=files)))
    (home / 'config.toml').write_text('[source.crates-io]\nreplace-with="vendor"\n[source.vendor]\n'
                                      f'directory="{vendor.as_posix()}"\n[net]\noffline=true\n')
    env = dict(os.environ, CARGO_HOME=str(home), CARGO_NET_OFFLINE='true',
               RUSTFLAGS='-C target-feature=+crt-static -C linker=lld-link.exe -C control-flow-guard=yes')
    subprocess.run(['cargo', 'build', '--locked', '--offline', '--release', '-j2', '--bin', 'rg'],
                   check=True, cwd=root, env=env)
    exe = root / 'target/release/rg.exe'
    subprocess.run([exe, '--version'], check=True)
    dest = Path('build/clang/ports')
    dest.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(exe, dest / 'rg.exe')
    shutil.copyfile(root / 'LICENSE-MIT', dest / 'rg-LICENSE')


if __name__ == '__main__':
    with tempfile.TemporaryDirectory(dir='build') as scratch:
        build(Path(scratch).resolve())
