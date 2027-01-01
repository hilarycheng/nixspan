"""Install a real offline library into isolated CPython environments on a custom mount."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

from base64 import urlsafe_b64encode
from concurrent.futures import ThreadPoolExecutor
from hashlib import sha256
from pathlib import Path
import subprocess
import sys
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from interrupt import env_for
from offline import wait_for_pool
from vi import command, project_mount


PACKAGING = '/usr/libexec/nxwheel/packaging-26.4-py3-none-any.whl'


def fixture(folder, tag='py3-none-any', requires='>=3', damaged=False):
    info = 'wheel_example-1.0.dist-info/'
    files = {
        'example.py': b'answer = 42\n',
        'zlast.py': b'value = 17\n',
        info + 'WHEEL': f'Wheel-Version: 1.0\nRoot-Is-Purelib: true\nTag: {tag}\n'.encode(),
        info + 'METADATA': ('Metadata-Version: 2.1\nName: wheel-example\nVersion: 1.0\n'
                            f'Requires-Python: {requires}\n').encode(),
    }
    target = folder / f'wheel_example-1.0-{tag}.whl'
    with ZipFile(target, 'w') as wheel:
        record = []
        for name, data in files.items():
            digest = urlsafe_b64encode(sha256(data).digest()).rstrip(b'=').decode()
            record.append(f'{name},sha256={digest},{len(data)}\n')
            wheel.writestr(name, b'changed\n' if damaged and name == 'example.py' else data)
        wheel.writestr(info + 'RECORD', ''.join(record) + info + 'RECORD,,\n')
    return target.name


def exercise(root, here, shell):
    cwd = root / 'home'
    folder = here / ('\u9999\u6e2f project ' + shell)
    folder.mkdir()
    path = '/projects/' + folder.name
    env = path + '/local env'
    site = folder / 'local env/lib/python3.14/site-packages'
    assert command(root, cwd, shell, 'nxwheel --version') == b'PyPA installer 1.1.0\n'
    command(root, cwd, shell, f'cd "{path}" && python3 -B -m venv --copies --without-pip "local env"')
    assert not list(site.iterdir())

    def install(name):
        return f'cd "{path}" && nxwheel "local env" "{name}"'

    def launch(name):
        flags = ['-N', '-P'] if shell == 'fish' else []
        return subprocess.run([root / 'bin' / (shell + '.exe'), *flags, '-c', install(name)],
                              cwd=cwd, input=b'', env=env_for(root, cwd), capture_output=True,
                              creationflags=subprocess.CREATE_NO_WINDOW, timeout=45)

    # A working directory alone is not a venv. Never install into it.
    command(root, cwd, shell, f'cd "{path}" && nxwheel . {PACKAGING}', expected=1)
    assert {item.name for item in folder.iterdir()} == {'local env'}
    assert not list(site.iterdir())
    for name, error in [(fixture(folder, tag='cp314-cp314-win_amd64'), b'py3-none-any'),
                        (fixture(folder, requires='>=4'), b'Requires Python')]:
        result = launch(name)
        assert result.returncode == 1 and error in result.stderr, result
        assert not list(site.iterdir())
    result = launch(fixture(folder, damaged=True))
    assert result.returncode == 1 and b'RECORD' in result.stderr, result
    assert not list(site.iterdir())
    name = fixture(folder)
    occupied = site / 'zlast.py'
    occupied.write_bytes(b'original\n')
    result = launch(name)
    assert result.returncode == 1 and b'zlast.py' in result.stderr, result
    assert list(site.iterdir()) == [occupied] and occupied.read_bytes() == b'original\n'
    occupied.unlink()
    with ThreadPoolExecutor(2) as pool:
        results = list(pool.map(launch, [name, name]))
    assert sorted(p.returncode for p in results) == [0, 1], results
    assert (site / 'example.py').read_bytes() == b'answer = 42\n'
    assert (site / 'zlast.py').read_bytes() == b'value = 17\n'
    assert command(root, cwd, shell, install(PACKAGING)) == b'Installed packaging 26.4\n'
    assert (site / 'packaging-26.4.dist-info/INSTALLER').read_bytes() == b'nxwheel\n'
    assert not list(site.glob('.nxwheel-*'))
    assert all(item.stat().st_nlink == 1 for item in site.rglob('*') if item.is_file())
    code = '''from pathlib import Path
import subprocess, sys
from importlib import metadata
from packaging.version import Version
import example, packaging
assert Path.cwd() == Path(sys.argv[1])
assert sys.prefix == sys.argv[1] + "/local env" and sys.base_prefix == "/usr"
assert Path(packaging.__file__).is_relative_to(sys.prefix)
assert Version(metadata.version("packaging")) == Version("26.4")
assert example.answer == 42
p = subprocess.run([sys.executable, "-B", "-c", "import example; print(example.answer)"],
                   capture_output=True, timeout=12, check=True)
assert p.stdout == b"42\\n" and not p.stderr
print("ok")
'''
    (folder / 'test.py').write_bytes(code.encode())
    text = f'cd "{path}" && "{env}/bin/python" -B test.py "{path}"'
    assert command(root, cwd, shell, text) == b'ok\n'
    isolation = 'import importlib.util as u; assert not any(u.find_spec(n) for n in ("packaging","installer","example"))'
    command(root, cwd, shell, f"python3 -B -c '{isolation}'")


def run(root):
    original = (root / 'etc/fstab').read_bytes()
    with project_mount(root) as here:
        for shell in ('fish', 'bash'):
            exercise(root, here, shell)
    assert (root / 'etc/fstab').read_bytes() == original
    wait_for_pool(root)


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve(strict=True)
    if not __debug__ or root.parent != Path.cwd() / 'build' or not root.name.startswith('pooltest-'):
        sys.exit('Use an isolated test installation')
    run(root)
