"""Check script discovery, option boundaries and argv in a disposable prefix."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
import time

sys.path.insert(0, str(Path(__file__).resolve().parent))
from interrupt import env_for
from offline import wait_for_pool


def exercise(root, cwd, shell):
    env = env_for(root, cwd)
    exe = [root / 'bin' / (shell + '.exe')]
    if shell == 'fish':
        exe.extend(['-N', '-P'])

    def run(command, code=0, stdout=b''):
        proc = subprocess.run([*exe, '-c', command], env=env, cwd=cwd, input=b'',
                              capture_output=True, timeout=30, creationflags=subprocess.CREATE_NO_WINDOW)
        assert ((proc.returncode == code if code is not None else proc.returncode != 0)
                and proc.stdout == stdout), (shell, command, proc.returncode, proc.stdout, proc.stderr)
        if code == 0:
            assert not proc.stderr, (shell, command, proc.stderr)

    installed = root / 'bin/nx-script-check'
    shadow = root / 'bin/true'
    local = cwd / 'script file \u9999\u6e2f'
    args = ' "two words" --flag "" \u9999\u6e2f'
    check = b'printf "<%s>\\n" "$@"\n'
    output = '<two words>\n<--flag>\n<>\n<\u9999\u6e2f>\n'.encode()
    created = []
    try:
        # Both launchers use a 16-process job for Bash. Report its real
        # ceiling even in a nested interpreter. No limit can be raised.
        run("bash -c 'ulimit -n; ulimit -Hn; ulimit -u; ulimit -Hu; ulimit -f'",
            stdout=b'32\n32\n16\n16\nunlimited\n')
        run("bash -c 'ulimit -n 33 2>/dev/null && exit 9; ulimit -n'", stdout=b'32\n')
        run("bash -c 'ulimit -u 17 2>/dev/null && exit 9; ulimit -u'", stdout=b'16\n')
        for target in (installed, shadow):
            with target.open('xb') as f:
                created.append(target)
                f.write(b'#!/bin/sh -e\n' + check)
        for command in ('nx-script-check', '/bin/nx-script-check', '/usr/bin/nx-script-check',
                        'env nx-script-check', 'env /usr/bin/nx-script-check'):
            run(command + args, stdout=output)
        # Neither PATH nor an absolute command may shadow an installed Native image.
        run('command true unwanted')
        run('/usr/bin/true unwanted')
        run('env true unwanted')
        # An existing but invalid image must not select the extensionless file.
        invalid_image = installed.with_suffix('.exe')
        with invalid_image.open('xb') as f:
            created.append(invalid_image)
            f.write(b'not an image\n')
        run('nx-script-check unexpected', None)
        invalid_image.unlink()
        created.remove(invalid_image)
        run('nx-script-check' + args, stdout=output)
        for interpreter in ('/bin/sh', '/usr/bin/bash'):
            local.write_bytes(b'#!' + interpreter.encode() + b'\t-e  \r\n' + check +
                              b'false\necho unexpected\n')
            run('"./script file \u9999\u6e2f"' + args, 1, output)
            local.write_bytes(b'#!' + interpreter.encode() + b'\nfalse\necho continued\n')
            run('"./script file \u9999\u6e2f"', stdout=b'continued\n')
        for invalid in (b'/bin/sh -c', b'/bin/bash -e extra', b'/usr/bin/env sh -e',
                        b'/bin/python3 -e', b'/bin/sh\0-e', b'/bin/sh' + b' ' * 250):
            local.write_bytes(b'#!' + invalid + b'\necho unexpected\n')
            run('"./script file \u9999\u6e2f"', None)
        installed.write_bytes(b'#!/bin/bash -e\nfalse\necho unexpected\n')
        run('nx-script-check', 1)
        installed.write_bytes(b'#!/bin/sh\necho changed\n')
        run('nx-script-check', stdout=b'changed\n')
        installed.unlink()
        created.remove(installed)
        run('nx-script-check', None)
    finally:
        for target in created:
            target.unlink(missing_ok=True)


def main():
    root = Path(sys.argv[1]).resolve(strict=True)
    if not __debug__ or root.parent != Path.cwd() / 'build' or not root.name.startswith('pooltest-'):
        raise SystemExit('Expected a disposable installation')
    with TemporaryDirectory(dir=root / 'tmp', prefix='scripts ') as tmp:
        cwd = Path(tmp)
        # Keep one private daemon alive while launching independent shells.
        owner = subprocess.Popen([root / 'bin/fish.exe', '-N', '-P', '-c', 'echo ok > ready; read -l done'],
                                 env=env_for(root, cwd), cwd=cwd, stdin=subprocess.PIPE,
                                 stdout=subprocess.DEVNULL, creationflags=subprocess.CREATE_NO_WINDOW)
        try:
            end = time.monotonic() + 25
            while not (cwd / 'ready').exists():
                assert owner.poll() is None and time.monotonic() < end
                time.sleep(.02)
            for shell in sys.argv[2:] or ('fish', 'bash'):
                exercise(root, cwd, shell)
        finally:
            try:
                owner.communicate(b'done\n', timeout=10)
            except subprocess.TimeoutExpired:
                owner.kill()
                owner.communicate()
                raise
            finally:
                wait_for_pool(root)


if __name__ == '__main__':
    main()
