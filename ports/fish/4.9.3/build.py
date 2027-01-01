#!/usr/bin/env python3
"""Build Fish and the matching Unix std on the Linux side of MINI."""
from hashlib import file_digest
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
from tempfile import TemporaryDirectory
import tomllib

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
OUT = ROOT / 'build' / 'fish'
VERSION = '4.9.3'
FISH_SHA256 = '20998a25f73217ddcc19f499055fd587e9912d1ad6e7109120fbcf2871f0b98c'

ABI = ROOT / 'tests/rust-abi'
TRIPLE = 'x86_64-unknown-nixspan'
TARGET = ABI / (TRIPLE + '.json')
DEPS = {'fish', 'fish_common', 'fish_widestring', 'fish_printf',
        'fish_feature_flags', 'fish_wgetopt', 'nix', 'libc'}


def digest(path):
    with path.open('rb') as stream:
        return file_digest(stream, 'sha256').hexdigest()


def unpack(work, name, url, expected):
    archive = OUT / name
    if not archive.exists():
        temporary = work / name
        subprocess.run(['curl', '-fsSL', '--proto', '=https', '--retry', '2',
                        '--remove-on-error', '-o', temporary, url], check=True)
        source = temporary
    else:
        source = archive
    with source.open('rb') as data:
        if file_digest(data, 'sha256').hexdigest() != expected:
            raise SystemExit(f'{name} failed SHA-256 verification')
        data.seek(0)
        with tarfile.open(fileobj=data) as tar:
            tar.extractall(work, filter='data')
    if source != archive:
        source.replace(archive)


def inventory(tree):
    return {p.relative_to(tree): digest(p) for p in tree.rglob('*') if p.is_file()}


def dependencies(work, fish):
    # Use Cargo's versioned source directories. Host tools keep the original libc.
    cached = os.environ.get('NIXSPAN_FISH_VENDOR_CONFIG')
    if cached:
        config = Path(cached).resolve(strict=True)
        spec = tomllib.loads(config.read_text())['source']['vendored-sources']
        vendor = (config.parent.parent / spec['directory']).resolve(strict=True)
        (work / 'vendor').symlink_to(vendor, target_is_directory=True)
    else:
        config = work / 'config/cargo/config.toml'
        config.parent.mkdir(parents=True)
        with config.open('xb') as stream:
            subprocess.run(['cargo', 'vendor', '--locked', '--versioned-dirs', '../vendor'],
                           cwd=fish, stdout=stream, check=True)
    host = work / 'vendor/libc-0.2.186'
    checksum = json.loads((host / '.cargo-checksum.json').read_bytes())
    locked = tomllib.loads((fish / 'Cargo.lock').read_text())
    expected, = (pkg['checksum'] for pkg in locked['package'] if pkg['name'] == 'libc')
    if checksum['package'] != expected or any(digest(host / f) != sha for f, sha in checksum['files'].items()):
        raise ValueError('Host libc does not match the Fish lockfile')
    return config


def sysroot(work, env):
    out = work / 'abi'
    # Rust's std build script otherwise treats this custom target as restricted_std.
    rust = dict(env, NIXSPAN_ABI_OUT=str(out), RUSTC_BOOTSTRAP_SYNTHETIC_TARGET='1',
                CARGO_PROFILE_DEV_OPT_LEVEL='3', CARGO_PROFILE_DEV_DEBUG_ASSERTIONS='false')
    subprocess.run(['bash', ABI / 'cargo.sh'], env=rust, cwd=ROOT, check=True)
    subprocess.run(['bash', ABI / 'cargo.sh', 'std'], env=rust, cwd=ROOT, check=True)
    lib = work / 'sysroot/lib/rustlib' / TRIPLE / 'lib'
    lib.mkdir(parents=True)
    for path in (out / 'std' / TRIPLE / 'debug/deps').glob('*.rlib'):
        shutil.copyfile(path, lib / path.name)
    if len(list(lib.glob('libstd-*.rlib'))) != 1:
        raise ValueError('Expected one Nixspan std')
    return out


def approved_patches(tree):
    # The controller keeps approvals outside the checkout. Transfer only
    # path-bound digests to the isolated MINI job.
    sys.path.insert(0, str(ROOT / 'tools/packages'))
    import upstream

    approved = json.load(sys.stdin) if sys.argv[1:] == ['--mini'] else upstream.approvals()
    changes = [((HERE / name).relative_to(ROOT).as_posix(), (HERE / name).read_bytes())
               for name in ('session-memory.patch', 'prompt-time.patch', 'buffer-monitor.patch')]
    dispatch = ABI / 'std/rust-1.97.1.patch'
    upstream.enforce([*changes, (dispatch.relative_to(ROOT).as_posix(), dispatch.read_bytes())], approved)
    for _, data in changes:
        subprocess.run(['patch', '--batch', '--forward', '--fuzz=0', '-p1'],
                       input=data, cwd=tree, check=True)


def build(work):
    archive = f'fish-{VERSION}.tar.xz'
    unpack(work, archive, f'https://github.com/fish-shell/fish-shell/releases/download/{VERSION}/{archive}',
           FISH_SHA256)
    fish = work / 'fish'
    (work / f'fish-{VERSION}').rename(fish)
    pristine = inventory(fish)
    approved_patches(fish)
    before = inventory(fish)
    changed = {p.as_posix() for p in pristine.keys() | before.keys() if pristine.get(p) != before.get(p)}
    if changed != {'src/editable_line.rs', 'src/reader/reader.rs', 'src/history/history.rs',
                   'src/env/impl/environment.rs', 'src/builtins/status.rs', 'src/io.rs'}:
        raise ValueError(f'Unexpected Fish source changes {sorted(changed)}')
    config = dependencies(work, fish)
    app = work / 'app'
    shutil.copytree(HERE / 'native', app)
    (work / 'src').symlink_to(ROOT / 'src', target_is_directory=True)
    env = dict(os.environ, RUSTC_BOOTSTRAP='1')
    abi = sysroot(work, env)
    target = work / 'target'
    sdk = work / 'lib'
    sdk.mkdir()
    flags = [f'--sysroot={work}/sysroot', '-Cpanic=abort', '-Ccontrol-flow-guard=yes']
    env.update(CARGO_TARGET_DIR=str(target), NIXSPAN_LIBDIR=str(sdk),
               CC_x86_64_unknown_nixspan=str(ROOT / 'tools/cross/nixspan-cc'),
               AR_x86_64_unknown_nixspan=shutil.which('llvm-ar') or 'llvm-ar',
               CFLAGS_x86_64_unknown_nixspan='--target=x86_64-pc-windows-msvc',
               CARGO_ENCODED_RUSTFLAGS='\x1f'.join([*flags, '--cfg=have_posix_spawn', '--cfg=getrandom_backend="custom"']),
               PCRE2_SYS_STATIC='1', CRATE_CC_NO_DEFAULTS='1', PREFIX='/')
    if 'NIXSPAN_LLVM_LIB' in env:
        env['LD_LIBRARY_PATH'] = env['NIXSPAN_LLVM_LIB']
    cmd = ['cargo', '--config', config, 'build', '--frozen', '-Zjson-target-spec', '--target', TARGET,
           '--manifest-path', app / 'Cargo.toml', '--lib', '--release', '--message-format=json-render-diagnostics']
    events = subprocess.check_output(cmd, cwd=work, env=env).splitlines()
    out = target / TRIPLE / 'release'
    libs = {}
    for e in map(json.loads, events):
        if e['reason'] != 'compiler-artifact':
            continue
        name = e['target']['name']
        for file in map(Path, e['filenames']):
            if name in DEPS and file.parent == out / 'deps' and file.suffix == '.rlib':
                if name in libs:
                    raise ValueError('Ambiguous target dependency ' + name)
                libs[name] = file
    if libs.keys() != DEPS:
        raise ValueError(f'Missing dependencies {DEPS - libs.keys()}')
    # The executable entry point stays in the original Fish source tree.
    result = work / 'output'
    result.mkdir()
    args = ['rustc', '--edition=2024', '--crate-name', 'fish', '-Zunstable-options', '--target', TARGET,
            *flags, '-Copt-level=3', '-Ccodegen-units=1', '--emit=obj', '-L', f'dependency={out}/deps',
            '-L', f'dependency={target}/release/deps']
    for name, file in sorted(libs.items()):
        args += ['--extern', f'{name}={file}']
    subprocess.run([*args, fish / 'src/bin/fish.rs', '-o', result / 'main.obj'], env=env, check=True)
    if inventory(fish) != before:
        raise ValueError('Fish sources changed during compilation')
    shutil.copyfile(out / 'libnixspan_fish.a', result / 'fish.lib')
    for rel in ('std/main.obj', 'std/stdprobe.lib', TRIPLE + '/probe.lib',
                'x86_64-pc-windows-msvc/probe.lib', 'x86_64-pc-windows-msvc/libcompiler_builtins.rlib'):
        dest = result / 'probes' / rel
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(abi / rel, dest)
    sums = ''.join(f'{digest(f)}  {f.relative_to(result).as_posix()}\n'
                   for f in sorted(result.rglob('*')) if f.is_file())
    (result / 'SHA256SUMS').write_text(sums, encoding='ascii')
    destination = OUT / 'native'
    if destination.exists():
        destination.rename(work / 'previous')
    result.rename(destination)
    print(f'Built Fish {VERSION} for {TRIPLE}. Checked {len(before)} files including {len(changed)} approved changes.')


if __name__ == '__main__':
    import runpy
    runpy.run_path(str(Path(__file__).resolve().parents[3] / 'tools/quiet_build.py'))['quiet_build']()
    OUT.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(dir=OUT) as tmp:
        build(Path(tmp))
