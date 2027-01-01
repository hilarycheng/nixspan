"""Exercise the installed shell pair and worker dispatch in a disposable prefix."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

from pathlib import Path
import re
import subprocess
import sys
from tempfile import TemporaryDirectory, mkdtemp

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'tools/packages'))
from interrupt import env_for
from offline import run, wait_for_pool
from pair import verify
from rules import require


def redirected_files(root, work, shell):
    source = work / 'input'
    out, err = work / 'output', work / 'diagnostic'
    source.write_bytes(b'file input\n')
    args = [root / 'bin' / (shell + '.exe')]
    if shell == 'fish':
        args.extend(['-N', '-P'])
    with source.open('rb') as stdin, out.open('wb') as stdout, err.open('wb') as stderr:
        proc = subprocess.run([*args, '-c', 'command cat; echo diagnostic >&2'],
                              cwd=work, env=env_for(root, work), stdin=stdin, stdout=stdout,
                              stderr=stderr, creationflags=subprocess.CREATE_NO_WINDOW, timeout=30)
    require(proc.returncode == 0 and out.read_bytes() == source.read_bytes()
            and err.read_bytes() == b'diagnostic\n',
            (shell, proc.returncode, out.read_bytes()[:160], err.read_bytes()[:160]))


def check(root):
    binary = root / 'bin/fish.exe'
    for name in ('bash', 'fish'):
        verify(root / f'bin/{name}.exe', root / f'bin/{name}.nx.dll')
    require([p for p in root.rglob('fish.exe') if p.is_file()] == [binary], 'Duplicate Fish launcher')
    result = subprocess.run([binary, '--version'], cwd=root / 'home', env=env_for(root, root / 'tmp'),
                            input=b'', capture_output=True, timeout=30)
    require(result.returncode == 0 and b'4.9.3' in result.stdout and not result.stderr, result)
    clock = run(root, 'status local-time').strip()
    require(re.fullmatch(rb'(?:[01][0-9]|2[0-3]):[0-5][0-9]:[0-5][0-9]', clock), clock)
    run(root, 'test (command -s fish) = /bin/fish; and command fish -N -c "echo nested"', b'nested')
    run(root, 'fish -N -c "echo from-bash"', b'from-bash', shell='bash')
    run(root, 'command sh -c "exit 17"; echo code-$status', b'code-17')

    with TemporaryDirectory(dir=root / 'tmp', prefix='dispatch-') as tmp:
        work = Path(tmp)
        for shell in ('fish', 'bash'):
            redirected_files(root, work, shell)
        script = work / 'job'
        script.write_bytes(b'#!/bin/sh\nprintf "shebang-%s" "$1"\n')
        prefix = f'cd /tmp/{work.name}; or exit 90; '
        run(root, prefix + 'command chmod +x job; and ./job worked', b'shebang-worked')
        # Exceed the pipe capacity. Builtins and the child must preserve output order.
        (work / 'large').write_bytes(b''.join(b'%05d\n' % i for i in range(20000)))
        for state in ('true', 'false'):
            text = prefix + f'set -g fish_use_posix_spawn {state}; ' + (
                'set -lx NX_TEST_VALUE forwarded; '
                'set -l lines (begin; echo first; command cat large; echo last; end); '
                'test (count $lines) = 20002; or exit 95; '
                'test "$lines[1..2]" = "first 00000"; or exit 96; '
                'test "$lines[-2..-1]" = "19999 last"; or exit 97; '
                'set -l direct (string upper (string join - one two)); '
                'test "$direct" = ONE-TWO; or exit 98; '
                'test (command printenv NX_TEST_VALUE) = forwarded; or exit 91; '
                'printf "alpha\\nbeta\\n" | command grep beta | command cat > result; '
                'test "$pipestatus" = "0 0 0"; or exit 92; '
                'command cat missing 2> error; test $status = 1; or exit 93; '
                'test -s error; or exit 94; command cat result')
            require(run(root, text, b'beta').strip() == b'beta', 'Unexpected pipeline output')
            (work / 'result').unlink()
            (work / 'error').unlink()
    wait_for_pool(root)
    # A stale or missing module must never fall back to another interpreter.
    module = binary.with_suffix('.nx.dll')
    # Keep the saved module even if Windows still holds an image lock on failure.
    backup = Path(mkdtemp(dir=root / 'tmp', prefix='pair-'))
    original = module.rename(backup / 'saved')
    try:
        for mismatched in (False, True):
            if mismatched:
                module.write_bytes((root / 'bin/bash.nx.dll').read_bytes())
            try:
                attempt = subprocess.run([binary, '--version'], cwd=root / 'home', env=env_for(root, root / 'tmp'),
                                         input=b'', capture_output=True, timeout=20)
                require(attempt.returncode and not attempt.stdout, attempt)
                wait_for_pool(root)
                run(root, "if command -v fish >/dev/null; then exit 89; fi; echo unavailable",
                    b'unavailable', shell='bash')
            finally:
                wait_for_pool(root)
    finally:
        original.replace(module)
        backup.rmdir()
    verify(binary, module)


if __name__ == '__main__':
    target = Path(sys.argv[1]).resolve(strict=True)
    require(__debug__ and target.parent == Path.cwd() / 'build' and target.name.startswith('pooltest-'),
            'Expected an isolated installation under build/pooltest-*')
    wait_for_pool(target)
    check(target)
