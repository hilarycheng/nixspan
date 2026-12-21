from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import hashlib
import json
import os
import shutil
import sys
import tarfile
import tempfile

sys.dont_write_bytecode = True
from probe import CC, FALLBACKS, HERE, LIB, QUERIES, ROOT, exercise, host_build, run, source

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


def replace(path, old, new):
    s = path.read_text()
    if s.count(old) != 1:
        raise SystemExit(f'Unexpected {path.name} preimage: {old}')
    path.write_text(s.replace(old, new))


def restrict(src):
    clauses = []
    for query in QUERIES:
        args = query.split()
        terms = [f'argc=={len(args)+1}']
        terms += [f'!strcmp(argv[{i}],{json.dumps(a)})' for i, a in enumerate(args, 1)]
        clauses.append('(' + ' && '.join(terms) + ')')
    guard = 'if (!(' + ' ||\n'.join(clauses) + ')) return 129;\n'
    guard += 'if (setenv("GIT_OPTIONAL_LOCKS","0",1) || setenv("GIT_NO_LAZY_FETCH","1",1)) return 128;\n'
    replace(src / 'common-main.c', 'init_git(argv);', guard + 'init_git(argv);')
    start = 'int start_command(struct child_process *cmd)\n{'
    replace(src / 'run-command.c', start, start + '\n\terrno=ENOTSUP;\n\treturn -1;')
    for name in ['syslog.h', 'sys/socket.h', 'sys/statvfs.h', 'netinet/in.h', 'netinet/tcp.h',
                 'arpa/inet.h', 'netdb.h', 'sys/un.h']:
        replace(src / 'compat/posix.h', f'#include <{name}>', '')
    replace(src / 'odb/source-packed.c', 'unsigned flags UNUSED)',
            'enum odb_write_object_flags flags UNUSED)')


def native(src):
    work = src.parent
    units = [p.relative_to(src).with_suffix('.c') for p in sorted(src.rglob('*.o'))
             if p.with_suffix('.c').exists()]
    if len(units) != 311:
        raise SystemExit(f'Unexpected host object set ({len(units)})')
    restrict(src)
    defines = ['HAVE_STRINGS_H', 'NO_STRUCT_ITIMERVAL', 'HAVE_CLOCK_GETTIME', 'HAVE_GETRANDOM',
               'HAVE_STRCHRNUL', 'NO_REGEX', 'SHA1_DC', 'SHA1DC_NO_STANDARD_INCLUDES',
               'SHA1DC_INIT_SAFE_HASH_DEFAULT=1', 'SHA1DC_CUSTOM_INCLUDE_SHA1_C="git-compat-util.h"',
               'SHA1DC_CUSTOM_INCLUDE_UBC_CHECK_C="git-compat-util.h"', 'SHA256_BLK',
               'SHELL_PATH="/bin/sh"', 'DEFAULT_GIT_TEMPLATE_DIR=""', 'PAGER_ENV=""',
               'DEFAULT_EDITOR="vi"', 'GIT_HOST_CPU="x86_64"', 'GIT_EXEC_PATH="/bin"',
               'GIT_LOCALE_PATH=""', 'BINDIR="/bin"', 'PREFIX="/"', 'ETC_GITCONFIG="/etc/gitconfig"',
               'ETC_GITATTRIBUTES="/etc/gitattributes"', 'DEFAULT_GIT_PORT=9418',
               'DEFAULT_PAGER="cat"', 'FALLBACK_RUNTIME_PREFIX="/"']
    flags = ['-O2', '-std=gnu17', '-U_MSC_VER', '-fgnuc-version=4.2.1', '-I.', '-Icompat/regex',
             '-I' + str(work / ZLIB), *['-D' + d for d in defines + FALLBACKS],
             '-include', HERE / 'local.h']
    def build(unit):
        obj = work / 'obj' / unit.with_suffix('.obj')
        obj.parent.mkdir(parents=True, exist_ok=True)
        extra = ['-DGAWK', '-DNO_MBSUPPORT'] if unit.name == 'regex.c' else []
        compile_unit(src, [*flags, *extra, '-c', unit, '-o', obj])
        return obj
    with ThreadPoolExecutor(max_workers=4) as pool:
        objects = list(pool.map(build, units))
    local = work / 'local.obj'
    compile_unit(src, ['-O2', '-std=c17', '-U_MSC_VER', '-include', HERE / 'local.h',
                       '-c', HERE / 'local.c', '-o', local])
    daemon = work / 'daemon.obj'
    compile_unit(src, [*flags, '-std=c17', '-c', HERE / 'daemon.c', '-o', daemon])
    service = [p for p in objects if p != work / 'obj/common-main.obj']
    if len(service) + 1 != len(objects):
        raise SystemExit('Missing upstream main')
    for name, units in [('nxgit.exe', objects), ('nxgitd.exe', [daemon, *service])]:
        out = work / name
        compile_unit(src, [*units, local, work / 'zlib.lib', '-o', out])
        pe = run(src, 'llvm-readobj', '--file-headers', '--coff-imports', '--coff-load-config', out).stdout
        imports = [s.strip().split(': ')[1].lower() for s in pe.splitlines() if s.strip().startswith('Name: ')]
        if imports != ['ntdll.dll'] or not all(s in pe for s in (
                'IMAGE_SUBSYSTEM_NATIVE', 'IMAGE_DLL_CHARACTERISTICS_NX_COMPAT',
                'IMAGE_DLL_CHARACTERISTICS_DYNAMIC_BASE', 'IMAGE_DLL_CHARACTERISTICS_GUARD_CF',
                'GuardCFCheckDispatch: 0x1', 'SecurityCookie: 0x1')):
            raise SystemExit('Native image verification failed')
        out.replace(work.parent / out.name)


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
        host_build(src)
        checks = exercise(work)
        print('Linux reference checks:', len(checks), flush=True)
        native(src)
        shutil.copyfile(src / 'git', cache / 'linux-git')
        print(cache / 'nxgit.exe')


if __name__ == '__main__':
    main()
