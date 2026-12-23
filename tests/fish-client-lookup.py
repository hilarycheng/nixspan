"""Check the packaged Fish command table without launching a network client."""
from argparse import ArgumentParser
from pathlib import Path
from shutil import copyfile
from subprocess import run
from tempfile import TemporaryDirectory


CHECK = """
string match -qr '^/[a-z]/.*/\u9999\u6e2f clients$' -- (pwd); or exit 10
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
    with TemporaryDirectory(dir=args.shell.resolve().parent) as scratch:
        base = Path(scratch)
        cwd = base / '\u9999\u6e2f clients'
        native = base / 'utils'
        ports = base / 'ports'
        for directory in (cwd, native, ports):
            directory.mkdir()
        shell = copyfile(args.shell, base / 'fish.exe')
        for name in ('nc', 'telnet'):
            # These conflicts must never supply a missing hosted program.
            for dest in (cwd / name, cwd / f'{name}.exe', native / f'{name}.exe'):
                copyfile(args.stage / f'{name}.exe', dest)
        command = ([args.wine] if args.wine else []) + [str(shell), '-N', '-P', '-c', CHECK]
        for names in ((), ('nc',), ('telnet',), ('nc', 'telnet')):
            for name in names:
                file = f'{name}.exe'
                copyfile(args.stage / file, ports / file)
            result = run([*command, *names], cwd=cwd, timeout=30)
            for name in names:
                (ports / f'{name}.exe').unlink()
            if result.returncode != 37:
                raise RuntimeError(f'Expected clients {names}, Fish returned {result.returncode}')
    print('PASS hosted client lookup, completion and shadow files in the working directory and /bin')


if __name__ == '__main__':
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('shell', type=Path)
    parser.add_argument('stage', type=Path)
    parser.add_argument('--wine', help='Wine executable on a Linux host')
    check(parser.parse_args())
