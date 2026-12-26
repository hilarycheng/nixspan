"""Exercise GNU Awk extensions and text processing through both packaged shells."""
import hashlib
import os
from pathlib import Path
import subprocess
import sys
import tarfile
import tempfile


def exercise(root, shell):
    with tempfile.TemporaryDirectory(dir=root / 'tmp', prefix='gawk ') as folder:
        here = Path(folder)
        env = {k: v for k, v in os.environ.items()
               if k.upper() in ('SYSTEMROOT', 'WINDIR', 'USERNAME', 'SYSTEMDRIVE', 'COMSPEC')}
        env.update(PATH='/bin', TEMP=folder, TMP=folder, LANG='C.UTF-8', TERM='xterm-256color')
        args = [root / 'bin' / (shell + '.exe')]
        if shell == 'fish':
            args.extend(['-N', '-P'])

        def run(command, data=b'', expected=None, code=0):
            p = subprocess.run([*args, '-c', command], input=data, cwd=folder, env=env,
                               capture_output=True, timeout=15, creationflags=subprocess.CREATE_NO_WINDOW)
            assert p.returncode == code and (expected is None or p.stdout == expected), (
                shell, command, p.returncode, p.stdout[:220], p.stderr[:310])
            print('PASS', shell, command.encode('ascii', 'backslashreplace').decode(), flush=True)
            return p.stdout

        assert b'GNU Awk 5.3.2' in run('gawk --version')
        run("""gawk -F: '{sum[$1]+=$2} END {print sum["foo"], sum["bar"]}'""",
            b'foo:2\nbar:42\nfoo:5\n', b'7 42\n')
        run("""gawk 'BEGIN {a[1]=4; a[2]=2; n=asort(a); print n, a[1], a[2]}'""", expected=b'2 2 4\n')
        run("""gawk 'BEGIN {print gensub(/[[:digit:]]+/, "X", "g", "a3b5")}'""", expected=b'aXbX\n')
        run("""gawk --csv '{print NF, $2}'""", b'1,"two,three",4\n', b'3 two,three\n')
        run("""LC_ALL=C.UTF-8 gawk '{print length($0), substr($0,2,1)}'""",
            '\u9999\u6e2f\n'.encode(), '2 \u6e2f\n'.encode())
        run("""gawk 'BEGIN {printf "%.3f", sqrt(2)}'""", expected=b'1.414')
        (here / 'sum script.awk').write_bytes(b'{ n += $1 } END { print n > "sum result" }\n')
        (here / 'in file').write_bytes(b'12\n15\n3\n')
        run("gawk -f 'sum script.awk' 'in file'", expected=b'')
        assert (here / 'sum result').read_bytes() == b'30\n'
        run("gawk 'BEGIN {exit 17}'", code=17)
        run("gawk 'BEGIN {print (}'", code=1)

        # These upstream cases require only the script and optional stdin.
        cases = """aadelete1 aarray1 aasort aasorti addcomma anchgsub anchor arrayind1
                   arrayind2 arrayind3 arrayref arraysort arraysort2 asort asortbool asorti
                   assignnumfield assignnumfield2 backgsub backw compare2 concat1 concat2
                   concat3 concat4 concat5 convfmt crlf csv1 csv2 csv3 datanonl escapebrace
                   fieldassign fieldwdth fldchg fldchgnf fldterm gensub igncfs intarray
                   strtonum substr splitarr""".split()
        source = Path('build/win-tools-src/gawk_5.3.2.orig.tar.xz')
        assert hashlib.sha256(source.read_bytes()).hexdigest() == (
            '3b2a95bc6de68e2dc833ce547e366d62001274f8b892c6424f34f70d321cda70')
        with tarfile.open(source) as tar:
            paths = set(tar.getnames())
            for name in cases:
                stem = 'gawk-5.3.2/test/' + name
                (here / (name + '.awk')).write_bytes(tar.extractfile(stem + '.awk').read())
                data = tar.extractfile(stem + '.in').read() if stem + '.in' in paths else b''
                expected = tar.extractfile(stem + '.ok').read()
                csv = '--csv ' if name.startswith('csv') else ''
                run(f'LC_ALL=C gawk {csv}-f {name}.awk', data, expected)
        print('PASS', shell, len(cases), 'upstream GNU Awk cases', flush=True)


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve(strict=True)
    if not __debug__ or root.parent != Path.cwd() / 'build' or not root.name.startswith('pooltest-'):
        sys.exit('Use a private test installation')
    for shell in ('fish', 'bash'):
        exercise(root, shell)
