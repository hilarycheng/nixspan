"""Clone one small public repository with installed Git over HTTPS."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

URL = 'https://github.com/octocat/Hello-World.git'


def check(root):
    from interrupt import env_for
    from offline import wait_for_pool

    if not __debug__ or os.name != 'nt' or root.parent != Path.cwd() / 'build' or not root.name.startswith('pooltest-'):
        raise ValueError('Use a disposable Windows test installation')
    with TemporaryDirectory(dir=root / 'tmp', prefix='clone-') as folder:
        work = Path(folder)
        env = env_for(root, work)
        env.update(GIT_CONFIG_GLOBAL='/dev/null', GIT_CONFIG_NOSYSTEM='1', GIT_TERMINAL_PROMPT='0')
        command = f'git -c http.sslCAInfo=/ports/cacert.pem clone --quiet --depth 1 {URL} checkout'
        try:
            result = subprocess.run([root / 'bin/fish.exe', '-N', '-P', '-c', command],
                                    cwd=work, env=env, input=b'', capture_output=True,
                                    timeout=90, creationflags=subprocess.CREATE_NO_WINDOW)
            if result.returncode:
                detail = result.stderr.decode(errors='replace').strip()[-320:]
                raise RuntimeError(f'git clone exit {result.returncode} {detail}')
            if (work / 'checkout/README').read_bytes().strip() != b'Hello World!':
                raise AssertionError('Unexpected README in cloned repository')
        finally:
            wait_for_pool(root)


if __name__ == '__main__':
    check(Path(sys.argv[1]).resolve(strict=True))
