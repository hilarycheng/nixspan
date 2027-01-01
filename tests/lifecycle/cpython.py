"""Exercise native CPython from both shells inside a disposable installation."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

from pathlib import Path
import sys
from tempfile import TemporaryDirectory

sys.path.insert(0, str(Path(__file__).resolve().parent))
from offline import run


def transaction(root):
    run(root, 'pacman -S --noconfirm python', b'installing python', timeout=180)
    files = ('bin/python', 'bin/python3.exe', 'bin/python.nx.dll', 'usr/lib/python3.14/os.py',
             'usr/lib/python3.14/snack.py', 'usr/share/licenses/python/newt', 'usr/share/licenses/python/slang')
    for file in files:
        run(root, 'pacman -Qo /' + file, b'owned by python')
    run(root, 'pacman -Qo /etc/ssl/cert.pem', b'owned by ca-certificates')
    run(root, 'python3 -B --version', b'Python 3.14.11', shell='bash')
    run(root, 'pacman -R --noconfirm python', b'removing python', timeout=180)
    for file in (*files, 'bin/python3', 'bin/python.exe', 'bin/python3.nx.dll', 'usr/lib/python3.14'):
        if (root / file).exists():
            raise ValueError('Python removal left ' + file)


CHECK = """import os
import sys
import sysconfig
import tempfile
from pathlib import Path

assert sys.version_info[:3] == (3, 14, 11)
assert sys.platform == 'nixspan', sys.platform
assert sys.prefix == sys.base_prefix == '/usr', sys.prefix
assert sysconfig.get_config_var('SOABI') == 'cpython-314-x86_64-nixspan'
assert sys.argv[1:] == ['two words', '--flag', '\u9999\u6e2f'], sys.argv
assert Path.home() == Path('/home'), Path.home()
assert Path.cwd() == Path('/home'), Path.cwd()
assert not hasattr(sys, 'nx_previous')
sys.nx_previous = True
import snack, _snack
assert '_snack' in sys.builtin_module_names and snack.SnackScreen
assert snack.__file__ == '/usr/lib/python3.14/snack.py', snack.__file__
with tempfile.TemporaryDirectory(dir='/tmp') as tmp:
    p = Path(tmp) / '\u9999\u6e2f file.txt'
    p.write_text('hello \u9999\u6e2f', encoding='utf-8')
    assert p.read_bytes() == 'hello \u9999\u6e2f'.encode()
    p.rename(p.with_suffix('.log'))
    assert not p.exists()
print('native-python-ok')
"""

LIBRARY = r"""import bz2, hashlib, socket, sqlite3, ssl, zlib
from contextlib import closing
from decimal import Decimal
from xml.etree import ElementTree
assert ElementTree.fromstring('<a>OK</a>').text == 'OK'
assert Decimal('1.5') * 2 == 3
with closing(sqlite3.connect(':memory:')) as db:
    assert db.execute('select 6*7').fetchone() == (42,)
data = bytes(range(256)) * 20
for mod in (bz2, zlib):
    assert mod.decompress(mod.compress(data)) == data
a, b = socket.socketpair()
with a, b:
    a.sendall(b'local')
    assert b.recv(8) == b'local'
context = ssl.create_default_context()
assert context.verify_mode == ssl.CERT_REQUIRED and context.check_hostname
assert context.cert_store_stats()['x509_ca'] > 50, context.cert_store_stats()
print('native-library-ok', ssl.OPENSSL_VERSION)
"""

SUBPROCESS = r"""import signal, subprocess, sys, time
for _ in range(3):
    cmd = [sys.executable, '-B', '-c', 'import sys; print(sys.argv[1]); sys.exit(23)', 'two words']
    p = subprocess.run(cmd, capture_output=True, timeout=10)
    assert (p.returncode, p.stdout, p.stderr) == (23, b'two words\n', b''), p
    # Let the large read reach NPFS before poll asks when stdin can be written.
    with subprocess.Popen(['/bin/cat'], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                          stderr=subprocess.PIPE) as p:
        time.sleep(0.08)
        data = b'x\0y\n' * 8193
        try:
            out, err = p.communicate(data, timeout=10)
        except subprocess.TimeoutExpired:
            p.kill()
            p.communicate(timeout=5)
            raise
        assert (p.returncode, out, err) == (0, data, b''), (p.returncode, len(out), err)
with subprocess.Popen([sys.executable, '-B', '-c', 'import time; print(37, flush=True); time.sleep(20)'],
                      stdout=subprocess.PIPE, stderr=subprocess.PIPE) as p:
    assert p.stdout.readline() == b'37\n'
    p.kill()
    out, err = p.communicate(timeout=5)
    assert (p.returncode, out, err) == (-signal.SIGKILL, b'', b''), (p.returncode, out, err)
print('native-subprocess-ok')
"""


def smoke(root):
    with TemporaryDirectory(dir=root / 'tmp', prefix='native python ') as tmp:
        work = Path(tmp)
        unix = '/tmp/' + work.name
        for name, code in [('check', CHECK), ('library', LIBRARY), ('child', SUBPROCESS)]:
            (work / (name + '.py')).write_bytes(code.encode())
        for shell in ('fish', 'bash'):
            args = ' "two words" --flag "\u9999\u6e2f"'
            run(root, f'python3 -B "{unix}/check.py"' + args, b'native-python-ok', shell=shell)
            for shebang in ('/usr/bin/env python3', '/bin/python'):
                script = work / 'script file'
                script.write_bytes(('#!' + shebang + '\n' + CHECK).encode())
                run(root, f'"{unix}/script file"' + args, b'native-python-ok', shell=shell)
            run(root, f'python -B "{unix}/library.py"', b'native-library-ok', shell=shell)
            run(root, f'python3 -B "{unix}/child.py"', b'native-subprocess-ok', shell=shell)
            target = unix + '/env-' + shell
            run(root, f'python -B -m venv --copies --without-pip "{target}"', shell=shell)
            package = work / ('env-' + shell) / 'lib/python3.14/site-packages/sample.py'
            package.write_bytes(b'value = 42\n')
            code = f'import sample, sys; assert sys.prefix == "{target}" != sys.base_prefix; print(sample.value)'
            run(root, f'''"{target}/bin/python" -B -c '{code}' ''', b'42', shell=shell)
            code = 'import importlib.util; assert importlib.util.find_spec("sample") is None'
            run(root, f"python -B -c '{code}'", shell=shell)


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve(strict=True)
    if not __debug__ or root.parent != Path.cwd() / 'build' or not root.name.startswith('pooltest-'):
        sys.exit('Use an isolated installation under build')
    smoke(root)
