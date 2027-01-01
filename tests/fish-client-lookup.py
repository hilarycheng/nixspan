"""Check the packaged Fish command table without launching a network client."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[1] / 'tests/quiet.py'))['run'](__file__)

from argparse import ArgumentParser
import os
from pathlib import Path
from shutil import copyfile
from subprocess import run
import sys
from tempfile import TemporaryDirectory

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools/cross'))
from pair import verify


CHECK = """
string match -qr '^/tmp/\u9999\u6e2f clients$' -- (pwd); or exit 10
set -gx PATH (pwd) /bin
set entries /bin/*
for name in nc telnet
    set found (command -s $name)
    set result $status
    set listed (string match -- /bin/$name $entries)
    set choices (string match -r '^'$name'(?=[[:space:]]|$)' -- (complete -C $name))
    if contains -- $name $argv
        test $result = 0; and test "$found" = /bin/$name; or exit 11
        test "$listed" = /bin/$name; and test "$choices" = "$name"; or exit 12
    else
        test $result = 127; and test -z "$found$listed$choices"; or exit 13
    end
end
exit 37
"""


def check(args):
    if os.name == 'nt':
        sys.path.insert(0, str(Path(__file__).resolve().parent / 'lifecycle'))
        from offline import wait_for_pool
    installation = args.shell.resolve(strict=True).parents[1]
    if args.shell.resolve() != installation / 'bin/fish.exe':
        raise ValueError('Use bin/fish.exe in a disposable installation')
    with TemporaryDirectory(dir=installation.parent, prefix='pooltest-lookup-') as scratch:
        base = Path(scratch)
        cwd = base / 'tmp/\u9999\u6e2f clients'
        native = base / 'bin'
        ports = base / 'ports'
        for directory in (cwd, native, ports, base / 'home', base / 'etc/fish', base / 'usr/share/fish'):
            directory.mkdir(parents=True)
        for name in ('bin/fish.exe', 'bin/fish.nx.dll', 'bin/nxworker.exe', 'bin/nxpool.exe',
                     'etc/fstab', 'etc/nixspan.conf', 'etc/fish/precreate.fish'):
            copyfile(installation / name, base / name)
        shell = native / 'fish.exe'
        verify(shell, native / 'fish.nx.dll')
        for name in ('nc', 'telnet'):
            # These conflicts must never supply a missing hosted program.
            for dest in (cwd / name, cwd / f'{name}.exe'):
                copyfile(args.stage / f'{name}.exe', dest)
        command = ([args.wine] if args.wine else []) + [str(shell), '-N', '-P', '-c', CHECK]
        for names in ((), ('nc',), ('telnet',), ('nc', 'telnet')):
            files = []
            for name in names:
                files.append(copyfile(args.stage / (name + '.exe'), ports / (name + '.exe')))
                for suffix in ('.exe', '.nx.dll'):
                    leaf = name + suffix
                    files.append(copyfile(installation / 'bin' / leaf, native / leaf))
                verify(native / (name + '.exe'), native / (name + '.nx.dll'))
            try:
                result = run([*command, *names], cwd=cwd, timeout=30)
            finally:
                if os.name == 'nt':
                    wait_for_pool(base)
            for path in files:
                path.unlink()
            if result.returncode != 37:
                raise RuntimeError(f'Expected clients {names}, Fish returned {result.returncode}')


if __name__ == '__main__':
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('shell', type=Path)
    parser.add_argument('stage', type=Path)
    parser.add_argument('--wine', help='Wine executable on a Linux host')
    check(parser.parse_args())
