from pathlib import Path
import hashlib
import os
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile

sys.dont_write_bytecode = True
from probe import CC, FALLBACKS, HERE, LIB, ROOT, run, source

ZLIB = 'zlib-1.3.1'
DIGEST = '9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23'


def zlib(work):
    archive = work.parent / (ZLIB + '.tar.gz')
    if not archive.exists():
        temp = work / archive.name
        run(work, 'curl', '--proto', '=https', '--proto-redir', '=https', '-fsSL',
            '--retry', '2', '-o', temp, 'https://zlib.net/fossils/' + archive.name)
        archive = temp
    with archive.open('rb') as data:
        if hashlib.file_digest(data, 'sha256').hexdigest() != DIGEST:
            raise SystemExit('zlib archive digest mismatch')
        data.seek(0)
        with tarfile.open(fileobj=data) as tar:
            tar.extractall(work, filter='data')
    if archive.parent == work:
        archive.replace(work.parent / archive.name)
    here = work / ZLIB
    units = 'adler32 crc32 deflate inflate infback inffast inftrees trees zutil compress uncompr'
    compile_unit(here, ['-std=c17', '-U_MSC_VER', '-O2', '-I.', '-c',
                        *[x + '.c' for x in units.split()]])
    run(here, 'llvm-ar', 'rcs', work / 'zlib.lib', *sorted(here.glob('*.o')))


def compile_unit(src, args):
    result = run(src, CC, *args, check=False)
    if result.returncode:
        raise SystemExit(result.stderr[-2500:])


def native(src):
    work = src.parent
    local = work / 'local.obj'
    compile_unit(src, ['-O2', '-std=c17', '-U_MSC_VER', '-include', HERE / 'local.h',
                       '-c', HERE / 'local.c', '-o', local])
    curl = ROOT / 'build/libcurl'
    ssl = ROOT / 'build/openssl'
    libs = [curl / 'libcurl.a', ssl / 'libssl.a', ssl / 'libcrypto.a']
    defines = [*FALLBACKS, 'NO_RUST', 'NO_TCLTK', 'NO_EXPAT', 'NO_PERL', 'NO_PYTHON',
               'NO_POSIX_GOODIES', 'NO_REGEX', 'NO_FNMATCH_CASEFOLD', 'NO_NSEC', 'HAVE_STRINGS_H', 'HAVE_GETRANDOM']
    defines.remove('NO_CURL')
    flags = ('-O1 -std=gnu17 -U_MSC_VER -fgnuc-version=4.2.1 '
             '-Wno-error=incompatible-function-pointer-types -DNO_STRUCT_ITIMERVAL '
             f'-DHAVE_STRCHRNUL -I../{ZLIB} -include {HERE}/local.h')
    subprocess.run(['make', '-s', '-j4', 'git.exe', 'git-remote-http.exe', 'X=.exe',
                    f'CURL_CFLAGS=-DCURL_STATICLIB -I{curl}/include', 'CURL_LDFLAGS=' + ' '.join(map(str, libs)), f'CC={CC}', 'AR=llvm-ar',
                    'RANLIB=llvm-ranlib', 'uname_S=Nixspan', 'uname_M=x86_64',
                    'SHELL_PATH=/bin/bash', 'prefix=/usr', 'bindir=/bin', 'gitexecdir=/bin', 'sysconfdir=/etc',
                    'template_dir=/usr/share/git-core/templates', 'DEFAULT_PAGER=cat',
                    'EXTLIBS=../zlib.lib ../local.obj', f'CFLAGS={flags}',
                    *[f'{key}=1' for key in defines]], cwd=src, check=True,
                   env=dict(os.environ, NIXSPAN_TOOL_MODULES='1'))
    run(src, 'make', '-C', 'templates', 'SHELL_PATH=/bin/bash')
    shutil.copytree(src / 'templates/blt', work.parent / 'templates', dirs_exist_ok=True)
    images = [src / (name + suffix) for name in ('git', 'git-remote-http')
              for suffix in ('.nx.dll', '.exe')]
    for out in images:
        pe = run(src, 'llvm-readobj', '--file-headers', '--coff-imports', '--coff-load-config', out).stdout
        imports = [s.strip().split(': ')[1].lower() for s in pe.splitlines() if s.strip().startswith('Name: ')]
        if (imports != ['ntdll.dll'] or not all(s in pe for s in (
                'IMAGE_SUBSYSTEM_NATIVE', 'IMAGE_DLL_CHARACTERISTICS_NX_COMPAT',
                'IMAGE_DLL_CHARACTERISTICS_DYNAMIC_BASE', 'IMAGE_DLL_CHARACTERISTICS_GUARD_CF'))
                or not all(re.search(key + r': 0x[1-9a-fA-F]', pe)
                           for key in ('GuardCFCheckDispatch', 'SecurityCookie'))):
            raise SystemExit('Native image verification failed')
    for out in images:
        out.replace(work.parent / out.name)
        if out.name.startswith('git-remote-http.'):
            shutil.copyfile(work.parent / out.name, work.parent / out.name.replace('http.', 'https.'))
            continue
        for helper in ('upload-pack', 'receive-pack', 'upload-archive'):
            shutil.copyfile(work.parent / out.name, work.parent / ('git-' + helper + out.name[3:]))


def main():
    if os.geteuid() == 0 or not (LIB / 'posix.lib').is_file():
        raise SystemExit('Use an ordinary build account with a bootstrapped Nixspan SDK')
    cache = ROOT / 'build/git'
    cache.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=cache) as folder:
        work = Path(folder)
        (work / 'home').mkdir()
        for key in list(os.environ):
            if key.startswith(('GIT_', 'XDG_', 'MAKEFLAGS', 'MAKEFILES')):
                del os.environ[key]
        os.environ.update(HOME=str(work / 'home'), LC_ALL='C', GIT_CONFIG_NOSYSTEM='1',
                          GIT_CONFIG_GLOBAL='/dev/null', GIT_CEILING_DIRECTORIES=str(work))
        src = source(work)
        zlib(work)
        native(src)
        print(cache / 'git.exe')


if __name__ == '__main__':
    main()
