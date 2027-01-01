"""Exercise a foreground agent from independent shell sessions."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[3] / 'tests/quiet.py'))['run'](__file__)

import os
from pathlib import Path
import subprocess as sp
import sys
import tempfile
import time


def main(lab):
    env = {k: v for k, v in os.environ.items()
           if k.upper() in ('SYSTEMROOT', 'WINDIR', 'USERNAME', 'COMSPEC', 'SYSTEMDRIVE')}
    with tempfile.TemporaryDirectory(dir=lab / 'tmp') as folder:
        sock = '/tmp/' + Path(folder).name + '/agent'
        env.update(PATH='/bin', HOME='/home', SSH_AUTH_SOCK=sock)
        options = dict(cwd=folder, env=env, creationflags=sp.CREATE_NO_WINDOW)

        def run(command, expected=0, retry=False):
            deadline = time.monotonic() + (6 if retry else 0)
            while True:
                result = sp.run([lab / 'bin/fish.exe', '-N', '-P', '-c', '/bin/' + command],
                                input=b'', capture_output=True, timeout=12, **options)
                if result.returncode == expected:
                    return result.stdout
                if time.monotonic() >= deadline:
                    raise RuntimeError(command, result.returncode, result.stderr)
                time.sleep(0.1)

        run('ssh-keygen -qt ed25519 -N "" -f id_test')
        agent = sp.Popen([lab / 'bin/bash.exe', '-c', '/bin/ssh-agent -D -a ' + sock],
                         stdin=sp.DEVNULL, **options)
        try:
            run('ssh-add -l', 1, retry=True)
            run('ssh-add id_test')
            public = (Path(folder) / 'id_test.pub').read_bytes().split()[1]
            if public not in run('ssh-add -L').split():
                raise RuntimeError('agent returned a different public key')
            run('ssh-add -D')
            run('ssh-add -l', 1)
        finally:
            if agent.poll() is None:
                agent.terminate()
            agent.wait(timeout=8)
        run('ssh-add -l', 2, retry=True)


if __name__ == '__main__':
    main(Path(sys.argv[1]).resolve())
