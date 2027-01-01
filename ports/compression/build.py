"""Build pinned Windows console compression tools in fresh CMake trees."""
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import zipfile
from tempfile import TemporaryDirectory

SOURCES = {
    'xz': ('xz-5.8.5.tar.xz', '753b33d20371fc0765e202763ef7771000b255fcb0b73951cf8c2baa86be47d2',
           ['-DXZ_NLS=OFF', '-DXZ_DOC=OFF', '-DBUILD_SHARED_LIBS=OFF']),
    'brotli': ('brotli-1.2.1.tar.gz', '98d35d11a78dc453aebb7d10c3748f3f73ff78c8267c0dc697b8631f67bf7e8f',
               ['-DBUILD_SHARED_LIBS=ON', '-DBROTLI_DISABLE_TESTS=ON']),
    'zstd': ('zstd-1.6.0.tar.gz', '2ba599ae2a257976278e7e71e998433a387bfd18aa7b78678229fd5d84f5e9b8',
             ['-DZSTD_BUILD_TESTS=OFF', '-DZSTD_BUILD_PROGRAMS=ON', '-DZSTD_PROGRAMS_LINK_SHARED=ON'])
}


def run(*args):
    subprocess.run(args, check=True)


def build(name, scratch):
    archive, digest, flags = SOURCES[name]
    source = Path('build/win-tools-src') / archive
    with source.open('rb') as file:
        if hashlib.file_digest(file, 'sha256').hexdigest() != digest:
            raise ValueError(source)
    tree = Path(scratch)
    # Skip the two POSIX symlinks in zstd's CLI test directory.
    run('tar.exe', '-xf', source, '-C', tree, '--exclude=*/tests/cli-tests/bin/*')
    root = tree / archive.split('.tar.')[0]
    target = tree / 'out'
    stage = tree / 'stage'
    config = root / 'build/cmake' if name == 'zstd' else root
    run('cmake', '-S', config, '-B', target, '-G', 'Ninja',
        '-DCMAKE_C_COMPILER=clang.exe', '-DCMAKE_CXX_COMPILER=clang++.exe',
        '-DCMAKE_BUILD_TYPE=Release', '-DCMAKE_POLICY_VERSION_MINIMUM=3.10',
        '-DCMAKE_C_FLAGS=-mguard=cf -fstack-protector-strong',
        '-DCMAKE_EXE_LINKER_FLAGS=-mguard=cf -static',
        '-DCMAKE_SHARED_LINKER_FLAGS=-mguard=cf -static-libgcc',
        '-DBUILD_TESTING=OFF', '-DCMAKE_INSTALL_PREFIX=' + stage.as_posix(), *flags)
    run('cmake', '--build', target, '-j', os.environ.get('NUMBER_OF_PROCESSORS', '2'))
    run('cmake', '--install', target)
    images = [f for f in stage.rglob('*') if f.suffix in ('.exe', '.dll')]
    exe = next(x for x in images if x.name == name + '.exe')
    for image in images:
        imports = subprocess.check_output(['llvm-readobj', '--coff-imports', image]).lower()
        for bad in (b'msys-', b'cygwin', b'libgcc', b'libwinpthread'):
            if bad in imports:
                raise ValueError((image, bad))
    run(exe, '--version')
    dest = Path('build/clang/ports')
    dest.mkdir(parents=True, exist_ok=True)
    for image in images:
        shutil.copyfile(image, dest / image.name)
    aliases = {'xz': ('unxz', 'xzcat'), 'zstd': ('unzstd', 'zstdcat')}
    for alias in aliases.get(name, ()):
        shutil.copyfile(exe, dest / (alias + '.exe'))
    shutil.copyfile(root / ('COPYING' if name == 'xz' else 'LICENSE'), dest / (name + '-LICENSE'))
    print('PASS', name, sorted(img.name for img in images))


if __name__ == '__main__':
    import runpy
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tools/quiet_build.py'))['quiet_build']()
    base = Path('build').resolve()
    llvm = Path(os.environ['NIXSPAN_LLVM_HOST']).resolve() / 'clang64/bin'
    with TemporaryDirectory(dir=base) as temp:
        tools = Path(temp)
        for name, expected in (
                ('cmake-4.5.2-windows-x86_64', '146cb18047db605762c0ac1297fc52236d6d03ac0b866a40bbd680534d96d01d'),
                ('ninja-win', '07fc8261b42b20e71d1720b39068c2e14ffcee6396b76fb7a795fb460b78dc65')):
            archive = base / 'win-tools-src' / (name + '.zip')
            with archive.open('rb') as source:
                if hashlib.file_digest(source, 'sha256').hexdigest() != expected:
                    raise ValueError(archive)
            with zipfile.ZipFile(archive) as source:
                source.extractall(tools)
        os.environ['PATH'] = os.pathsep.join(map(str, [llvm, tools / 'cmake-4.5.2-windows-x86_64/bin',
                                                        tools, os.environ['PATH']]))
        for program in sys.argv[1:] or SOURCES:
            with TemporaryDirectory(dir=base) as work:
                build(program, work)
