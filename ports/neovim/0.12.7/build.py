"""Build Neovim and its parsers offline with the Windows Clang toolchain."""
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
import tempfile
import zipfile

PORT = Path(__file__).resolve().parent
sys.path.insert(0, str(PORT.parents[2] / 'tools/packages'))
from rust_client import compile_client

BUILD = Path('build').resolve()
INPUT = BUILD / 'win-tools-src'
DEPS = ('LIBUV', 'LUAJIT', 'UNIBILIUM', 'LUV', 'LPEG', 'LUA_COMPAT53', 'UTF8PROC',
        'TREESITTER', 'TREESITTER_C', 'TREESITTER_LUA', 'TREESITTER_VIM',
        'TREESITTER_VIMDOC', 'TREESITTER_QUERY', 'TREESITTER_MARKDOWN')


def digest(path):
    with path.open('rb') as file:
        return hashlib.file_digest(file, 'sha256').hexdigest()


def verify(path, checksum):
    if digest(path) != checksum:
        raise ValueError(path)
    return path


def helper(work):
    # The published clipboard executable requires vcruntime140.dll.
    # Supply the same release from source with a static CRT.
    folder = 'win32yank-0.1.1'
    exe = compile_client(work, folder + '.tar.gz',
                         '194126f114e3736e6e03bbf69ace9a2125ecfa2fc69bd1760d42fdd6adea1b37',
                         folder, 'win32yank', lock=PORT / 'win32yank.lock')
    archive = work / 'win32yank.zip'
    with zipfile.ZipFile(archive, 'x') as out:
        out.write(exe, exe.name)
        out.write(work / folder / 'LICENSE', 'LICENSE')
    return archive


def sources(work):
    archive = verify(INPUT / 'neovim_0.12.7.orig.tar.xz',
                     '66eeeb674a492fb6d550c634499daea05a24436bcc6c8aa6d4726638fa206997')
    with tarfile.open(archive) as tar:
        tar.extractall(work, members=[f for f in tar if f.isfile()], filter='data')
    source = work / 'neovim-0.12.7'
    hashes = {}
    for line in (source / 'cmake.deps/deps.txt').read_text(encoding='utf-8').splitlines():
        if line and not line.startswith('#'):
            key, value = line.split()[:2]
            hashes[key] = value
    args = []
    for name in DEPS:
        file = verify(INPUT / 'neovim' / (name + '.tar.gz'), hashes[name + '_SHA256'])
        args.append(f'-D{name}_URL={file.as_posix()}')
    clipboard = helper(work)
    args += ['-DWIN32YANK_X86_64_URL=' + clipboard.as_posix(),
             '-DWIN32YANK_X86_64_SHA256=' + digest(clipboard)]
    return source, args


def build(work):
    source, urls = sources(work)
    host = Path(os.environ['NIXSPAN_LLVM_HOST']).resolve() / 'clang64'
    tools = work / 'tools'
    cm = tools / 'cmake-4.5.2-windows-x86_64/bin'
    for name, sha in [
        ('cmake-4.5.2-windows-x86_64.zip', '146cb18047db605762c0ac1297fc52236d6d03ac0b866a40bbd680534d96d01d'),
        ('ninja-win.zip', '07fc8261b42b20e71d1720b39068c2e14ffcee6396b76fb7a795fb460b78dc65'),
    ]:
        with zipfile.ZipFile(verify(INPUT / name, sha)) as archive:
            archive.extractall(tools)
    deps, obj, stage = work / 'd', work / 'w', work / 'install'
    prefix = deps / 'usr'
    binary = host / 'bin'
    usr = Path('C:/msys64/usr/bin')
    paths = [prefix / 'bin', cm, tools, binary, usr, os.environ['PATH']]
    env = dict(os.environ, PATH=os.pathsep.join(map(str, paths)), CC='clang', CXX='clang++',
               AR='llvm-ar', RANLIB='llvm-ranlib', CMAKE_POLICY_VERSION_MINIMUM='3.5',
               CMAKE_BUILD_PARALLEL_LEVEL=os.environ.get('NIXSPAN_JOBS', '2'))
    for variable in ('MSYS2_ARG_CONV_EXCL', 'INCLUDE', 'LIB', 'LIBPATH'):
        env.pop(variable, None)

    def cmake(*args):
        subprocess.run([cm / 'cmake.exe', *args], check=True, env=env, cwd=work)

    flags = ['-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release',
             '-DCMAKE_C_COMPILER=' + (binary / 'clang.exe').as_posix(),
             '-DCMAKE_RC_COMPILER=' + (binary / 'llvm-windres.exe').as_posix(),
             '-DMAKE_PRG=' + (usr / 'make.exe').as_posix(), '-DENABLE_WASMTIME=OFF']
    cmake('-S', source / 'cmake.deps', '-B', deps, *flags, '-DUSE_BUNDLED_GETTEXT=OFF',
          '-DUSE_BUNDLED_LIBICONV=OFF', *urls)
    cmake('--build', deps)
    cmake('-S', source, '-B', obj, *flags, '-DCMAKE_INSTALL_PREFIX=' + stage.as_posix(),
          '-DCMAKE_PREFIX_PATH=' + prefix.as_posix(), '-DDEPS_PREFIX=' + prefix.as_posix(),
          '-DENABLE_LIBINTL=OFF', '-DICONV_INCLUDE_DIR=' + (host / 'include').as_posix(),
          '-DICONV_LIBRARY=' + (host / 'lib/libiconv.a').as_posix())
    cmake('--build', obj)
    cmake('--install', obj)
    subprocess.run([stage / 'bin/nvim.exe', '--version'], cwd=work, check=True)

    licences = stage / 'licenses'
    licences.mkdir()
    shutil.copyfile(source / 'LICENSE.txt', licences / 'neovim')
    for item in DEPS:
        dep = deps / 'build/src' / item.lower()
        licence = next(f for f in dep.iterdir() if f.name.lower() in
                       ('copyright', 'license', 'license.md', 'license.txt', 'lpeg.html'))
        shutil.copyfile(licence, licences / item.lower())
    shutil.copyfile(work / 'win32yank-0.1.1/LICENSE', licences / 'win32yank')
    shutil.copytree(host / 'share/licenses/libiconv', licences / 'libiconv')
    out = BUILD / 'neovim'
    if out.is_symlink() or out.is_junction():
        raise ValueError(out)
    if out.exists():
        shutil.rmtree(out)
    stage.rename(out)


if __name__ == '__main__':
    import runpy
    runpy.run_path(str(Path(__file__).resolve().parents[3] / 'tools/quiet_build.py'))['quiet_build']()
    with tempfile.TemporaryDirectory(dir=BUILD, prefix='nv-') as scratch:
        build(Path(scratch))
