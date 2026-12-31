"""Run inside a fresh, per-release workspace uploaded through the MINI SSH jump host."""
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from rules import current, require
import upstream


def main(commit, job):
    require(os.name == 'nt' and __debug__ and sys.version_info >= (3, 12), 'Use MINI Windows Python 3.12+')
    require(re.fullmatch('[0-9a-f]{40}', commit) and re.fullmatch('[0-9a-f]{16}', job), 'Invalid build ID')
    require(Path.cwd() == Path.home() / ('nx-' + job), 'Run tools/release.py build on the controller')
    require(os.environ.get('COMPUTERNAME', '').lower() == 'win' and
            Path.home().name == 'builder' and 'SSH_CONNECTION' in os.environ, 'Expected the MINI release VM')
    version = current()
    approved = json.load(sys.stdin)
    require(isinstance(approved, list) and all(isinstance(key, str) and re.fullmatch('[0-9a-f]{64}', key)
                                             for key in approved), 'Invalid upstream approvals')
    upstream.tree(Path('.'), approved)
    build = Path('build')
    build.mkdir()
    # Copy only the builder's offline inputs. Never clone a previous build tree.
    cache = Path(os.environ.get('NIXSPAN_INPUTS', Path.home() / 'src/nxutils26/build')).resolve(strict=True)
    inputs = ('llvm-host', 'win-tools-src', 'upstream', 'fish/offline', 'interop')
    missing = [str(cache / n) for n in inputs if not (cache / n).is_dir()]
    require(not missing, f'Missing MINI source caches: {missing}')
    for name in inputs:
        shutil.copytree(cache / name, build / name)
    # Keep the private key in the persistent signing directory.
    signing = Path.home() / 'src/nxutils26/build/signing'
    require((signing / 'repository.pem').is_file(), 'Missing signing key')
    (build / 'signing').mkdir()
    for source in cache.glob('*/*'):
        if source.is_file() and source.name.endswith(('.tar.gz', '.tar.bz2', '.tar.xz', '.tar.zst', '.tgz')):
            target = build / source.relative_to(cache)
            target.parent.mkdir(exist_ok=True)
            shutil.copyfile(source, target)
    for source in cache.glob('*/upstream/*'):
        if not source.is_file() or source.is_symlink():
            continue
        target = build / source.relative_to(cache)
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, target)
    identity = dict(version=version, commit=commit, build=job, builder='MINI', upstream=approved)
    (build / 'identity.json').write_text(json.dumps(identity), encoding='ascii')
    env = {k: v for k, v in os.environ.items() if not k.startswith(('NX_', 'NIXSPAN_', 'PYTHONOPTIMIZE'))}
    env.update(NIXSPAN_RELEASE_TAG=version, NIXSPAN_BUILD_ID=job, NIXSPAN_SIGNING=str(signing))
    subprocess.run(['cmd.exe', '/d', '/c', 'llvm.cmd', 'packages'], env=env, check=True, timeout=18000)


if __name__ == '__main__':
    main(*sys.argv[1:])
