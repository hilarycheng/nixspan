"""Compile a locked subset of Fish for Windows x64 Native. Run from the repository root."""
import hashlib
import os
from pathlib import Path
import subprocess
import tarfile
import tempfile
import tomllib

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
OUT = ROOT / 'build' / 'fish'
VERSION = '4.9.3'
FISH_SHA256 = '20998a25f73217ddcc19f499055fd587e9912d1ad6e7109120fbcf2871f0b98c'
TARGET = 'x86_64-pc-windows-msvc'


def cargo_target(work, fish):
    """Compiler settings shared by the dependency fixtures and the full shell."""
    target = work / 'target'
    flags = ['-ffreestanding', '-fno-builtin', '-fstack-protector-strong',
             '-Werror=implicit-function-declaration', '-Xclang', '-cfguard']
    for directory in ['include/freestanding', 'include/libc', 'include']:
        flags.append('-I' + str(ROOT / directory))
    rust = ['--check-cfg=cfg(nixspan_native)', '-Cpanic=abort', '-Ccontrol-flow-guard=yes', '-Coverflow-checks=yes',
            '-Copt-level=s', '-Ccodegen-units=1', '-Cembed-bitcode=yes']
    env = dict(os.environ, NIXSPAN_FISH_SRC=str(fish / 'src'), NIXSPAN_RUST_SDK=str(ROOT / 'src/rust'),
               CC_x86_64_pc_windows_msvc='clang-11', AR_x86_64_pc_windows_msvc='llvm-lib-20',
               CFLAGS_x86_64_pc_windows_msvc=' '.join(flags), PCRE2_SYS_STATIC='1',
               CARGO_PROFILE_DEV_DEBUG='0', CARGO_TARGET_DIR=str(target), RUSTFLAGS=' '.join(rust))
    return target, flags, rust, env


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
        if hashlib.file_digest(data, 'sha256').hexdigest() != expected:
            raise SystemExit(f'{name} failed SHA-256 verification')
        data.seek(0)
        with tarfile.open(fileobj=data) as tar:
            tar.extractall(work, filter='data')
    if source != archive:
        source.replace(archive)


def native_sysroot(work, flags):
    # The distributed alloc contains unwind metadata referencing the Win32 CRT.
    # Build only the compiler's own libraries with panic=abort and CFG throughout.
    version = subprocess.check_output(['rustc', '--version'], text=True).split()[1]
    if version != '1.97.1':
        raise SystemExit('This recipe requires Rust 1.97.1 with rust-src')
    root = subprocess.check_output(['rustc', '--print', 'sysroot'], text=True).strip()
    source = Path(root) / 'lib/rustlib/src/rust/library'
    if not (source / 'core/src/lib.rs').is_file():
        raise SystemExit('Install rust-src for the selected compiler')
    common = flags + ['--sysroot', work, '-L', f'dependency={work}']
    for crate, directory, features in [
        ('core', 'core', []),
        ('compiler_builtins', 'compiler-builtins/compiler-builtins',
         ['compiler-builtins', 'unmangled-names', 'arch']),
        ('alloc', 'alloc', []),
    ]:
        args = common + ['--crate-type=rlib', '--edition=2024', '--out-dir', work,
                         '--crate-name', crate, source / directory / 'src/lib.rs']
        for feature in features:
            args.extend(['--cfg', f'feature="{feature}"'])
        # Only the matching rust-src crate needs compiler-internal features.
        subprocess.run(args, check=True, env={**os.environ, 'RUSTC_BOOTSTRAP': crate})
        common.extend(['--extern', f'{crate}={work}/lib{crate}.rlib'])
    return common


def build(work):
    name = f'fish-{VERSION}.tar.xz'
    unpack(work, name, f'https://github.com/fish-shell/fish-shell/releases/download/{VERSION}/{name}',
           FISH_SHA256)
    fish = work / f'fish-{VERSION}'
    for patch in ['nixspan.patch', 'readable.patch']:
        subprocess.run(['patch', '--batch', '--forward', '--fuzz=0', '-p1',
                        '-i', HERE / patch], cwd=fish, check=True)
    packages = tomllib.loads((fish / 'Cargo.lock').read_text())['package']
    common = native_sysroot(work, [
        'rustc', '--target', TARGET, '-Cpanic=abort', '-Coverflow-checks=yes',
        '-Ccontrol-flow-guard=yes', '-Ccodegen-units=1', '-Copt-level=s',
        '--remap-path-prefix', f'{work}=/fish-build',
    ])

    def compile_lib(crate, edition, source, deps=(), features=()):
        args = common + ['--edition', edition, '--crate-name', crate, '--crate-type=rlib',
                         '--out-dir', work, source]
        for dep in deps:
            args.extend(['--extern', f'{dep}={work}/lib{dep}.rlib'])
        for feature in features:
            args.extend(['--cfg', f'feature="{feature}"'])
        subprocess.run(args, check=True)

    for name, features, deps in [
        ('widestring', ['alloc'], []), ('unicode-width', ['cjk'], []),
        ('unix_str', ['alloc'], []), ('unix_path', ['alloc'], ['unix_str']),
        ('assert_matches', [], []),
    ]:
        package, = (p for p in packages if p['name'] == name)
        base = f"{name}-{package['version']}"
        unpack(work, f'{base}.crate', f'https://static.crates.io/crates/{name}/{base}.crate',
               package['checksum'])
        manifest = tomllib.loads((work / base / 'Cargo.toml').read_text())
        compile_lib(name.replace('-', '_'), manifest['package'].get('edition', '2015'),
                    work / base / 'src/lib.rs', deps, features)

    modules = {
        'widestring': ['widestring', 'unicode_width', 'unix_str', 'unix_path'],
        'widecharwidth': [],
        'fallback': ['fish_widestring', 'fish_widecharwidth'],
        'wgetopt': ['fish_widestring', 'assert_matches'],
    }
    for name, deps in modules.items():
        compile_lib('fish_' + name, '2024', fish / 'crates' / name / 'src/lib.rs', deps)
    compile_lib('nixspan_native_libc', '2024', ROOT / 'src/rust/native-libc/lib.rs')
    args = common + ['--edition=2024', '--crate-type=staticlib', '--cfg=nixspan_native', '-Clto=fat',
                     ROOT / 'tests/fish-probe.rs', '-o', work / 'fish-probe.lib']
    for dep in ['nixspan_native_libc', 'fish_widestring', 'fish_fallback', 'fish_wgetopt', 'unix_path', 'unix_str']:
        args.extend(['--extern', f'{dep}={work}/lib{dep}.rlib'])
    subprocess.run(args, check=True, env={**os.environ, 'NIXSPAN_FISH_SRC': str(fish / 'src')})
    (work / 'fish-probe.lib').replace(OUT / 'fish-probe.lib')


if __name__ == '__main__':
    OUT.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=OUT) as directory:
        build(Path(directory))
