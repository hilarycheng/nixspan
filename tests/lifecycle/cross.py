from pathlib import Path
import os
import shutil
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / 'ports/git/2.56.1'))
import native
import probe


def prepare(dest):
    dest.mkdir(mode=0o700)
    for name in ('src', 'include', 'tests', 'ports', 'tools'):
        shutil.copytree(ROOT/name, dest/name)
    for name in ('direct', 'control/bin', 'build/git'):
        (dest/name).mkdir(parents=True)
    for src, out in [('driver.c', 'direct/driver'), ('empty.c', 'direct/empty')]:
        subprocess.run(['gcc', '-std=c17', '-Wall', '-Wextra', '-Werror', '-O2', '-fstack-protector-strong',
                        '-fPIE', '-pie', '-Wl,-z,relro,-z,now', HERE/src, '-o', dest/out], check=True)
    shutil.copyfile(dest/'direct/empty', dest/'control/bin/nxempty')
    (dest/'control/bin/nxempty').chmod(0o700)


def instrument_git(src, prompt):
    native.replace(src/'common-main.c', 'result = cmd_main(argc, argv);',
                   'extern void life_git_ready(void);\n\tlife_git_ready();\n\tresult = cmd_main(argc, argv);')
    if prompt:
        call = 'status = p->fn(argc, argv, prefix, no_repo ? NULL : repo);'
        native.replace(src/'git.c', call,
                       'extern void life_builtin_start(void), life_builtin_end(void);\n'
                       '\tlife_builtin_start();\n\t' + call + '\n\tlife_builtin_end();')
        entry = 'int common_exit(const char *file, int line, int code)\n{'
        native.replace(src/'common-exit.c', entry, entry +
                       '\n\textern void life_builtin_end(void);\n\tlife_builtin_end();')


def build(dest, lab):
    lib = native.LIB
    if lib != dest/'lib' or (lib/'libc.lib').exists():
        raise SystemExit('Use a fresh private SDK directory')
    lib.mkdir()
    for name in ('crt0.obj', 'libc.lib', 'cross.sha256', 'ntdll.lib', 'support.lib', 'tool-stub.exe'):
        shutil.copyfile(lab/'sysroot/lib'/name, lib/name)
    subprocess.run(['bash', 'tools/cross/bootstrap.sh'], cwd=dest, check=True)
    for k in list(os.environ):
        if k.startswith(('GIT_', 'XDG_', 'MAKEFLAGS', 'MAKEFILES')):
            del os.environ[k]
    cache = dest/'build/git'
    with tempfile.TemporaryDirectory(dir=cache) as tmp:
        work = Path(tmp)
        (work/'home').mkdir()
        os.environ.update(HOME=str(work/'home'), LC_ALL='C', GIT_CONFIG_NOSYSTEM='1',
                          GIT_CONFIG_GLOBAL='/dev/null', GIT_CEILING_DIRECTORIES=str(work))
        src = probe.source(work)
        native.zlib(work)
        probe.host_build(src)
        checks = probe.exercise(work)
        if len(checks) != 33:
            raise SystemExit('Unexpected Linux fixture count')
        shutil.copyfile(src/'git', dest/'control/bin/nxgit')
        (dest/'control/bin/nxgit').chmod(0o700)
        instrument_git(src, (lab/'prompt-timing').is_file())
        native.native(src)
    for suffix in ('.exe', '.nx.dll'):
        shutil.copyfile(cache/('git'+suffix), lab/'trace/bin'/('nxgit'+suffix))


if __name__ == '__main__':
    if not os.getuid() or not os.geteuid():
        raise SystemExit('Use an ordinary account')
    if len(sys.argv)==2:
        prepare(Path(sys.argv[1]).resolve())
    else:
        build(ROOT, Path(sys.argv[2]).resolve())
