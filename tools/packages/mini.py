"""Run inside a fresh, per-release workspace uploaded through the MINI SSH jump host."""
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

if __package__:
    from . import upstream
    from .rules import current, fish_inputs, require, verify_source
else:
    # Embedded Windows Python can omit the script directory from sys.path.
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    from rules import current, fish_inputs, require, verify_source
    import upstream


ARCHIVES = ('fish/fish-4.9.3.tar.xz', 'git/git-2.56.1.tar.xz', 'git/zlib-1.3.1.tar.gz',
            'interop/omf.tar.gz', 'interop/theme.tar.gz',
            'openssl/openssl-3.6.3.tar.gz', 'openssh/openssh-10.6p2.tar.gz',
            'clients/busybox-w32-FRP-6354-g5f09fb446.tgz', 'libcurl/curl-8.24.0.tar.xz',
            'bash/upstream/bash-5.3.tar.gz', *(f'bash/upstream/bash53-{i:03d}' for i in range(1, 21)))


def check_cache(cache):
    manifest = Path(__file__).with_name('cache-inputs.txt')
    for name in (*ARCHIVES, *manifest.read_text().splitlines(), 'llvm-host/clang64/bin/clang.exe'):
        path = cache / name
        valid = path.is_dir() and any(path.iterdir()) if name.endswith('/') else path.is_file() and path.stat().st_size
        require(valid and path.resolve() == path.absolute(), f'Missing, empty or redirected cache input: {name}')


def copy_inputs(cache, build):
    # Packages and previous outputs can share the cache parent. Only import
    # the dedicated toolchains, dependency caches and named source archives.
    def exclude(folder, names):
        folder = Path(folder)
        for name in names:
            path = folder / name
            require(not path.is_symlink() and not getattr(path, 'is_junction', lambda: False)(),
                    f'Redirected cache input {path}')
        if folder not in (cache / 'upstream', cache / 'win-tools-src'):
            return []
        extras = {'stb_sprintf.h', 'cacert-2026-12-03.pem'} if folder.name == 'upstream' else {
            'hashes', 'fd-crates', 'fzf-mods', 'neovim', 'rg-crates', 'sphinx', 'win32yank-crates'}
        retired = {
            'python-3.14.11-embed-amd64.zip', 'python3.14_3.14.11.orig.tar.xz',
            'installer-1.1.0.tar.gz', 'packaging-26.4-py3-none-any.whl', 'byobu_7.25.orig.tar.gz',
            'sqlite3_3.55.0.orig.tar.xz', 'slang2_2.3.3.orig.tar.xz', 'newt_0.52.25.orig.tar.xz',
        }
        return [name for name in names if name in retired or name not in extras and
                (not (folder / name).is_file() or not name.endswith(
                    ('.tar.gz', '.tar.bz2', '.tar.xz', '.tar.zst', '.tgz', '.zip', '.whl')))]

    for name in ('llvm-host', 'win-tools-src', 'upstream'):
        source = cache / name
        require(source.is_dir() and source.resolve() == source.absolute(), f'Missing or redirected cache {name}')
        shutil.copytree(source, build / name, ignore=exclude)
    for name in ARCHIVES:
        source = cache / name
        require(source.is_file() and source.resolve() == source.absolute(), f'Missing or redirected input {name}')
        target = build / name
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, target)


def main(commit, job, source_hash):
    require(os.name == 'nt' and __debug__ and sys.version_info >= (3, 12), 'Use MINI Windows Python 3.12+')
    require(re.fullmatch('[0-9a-f]{40}', commit) and re.fullmatch('[0-9a-f]{16}', job), 'Invalid build ID')
    require(Path.cwd() == Path.home() / ('nx-' + job), 'Run tools/release.py build on the controller')
    require(os.environ.get('COMPUTERNAME', '').lower() == 'win' and
            Path.home().name == 'builder' and 'SSH_CONNECTION' in os.environ, 'Expected the MINI release VM')
    version = current()
    approved = json.load(sys.stdin)
    require(isinstance(approved, list) and all(isinstance(key, str) and re.fullmatch('[0-9a-f]{64}', key)
                                             for key in approved), 'Invalid upstream approvals')
    build = Path('build')
    build.mkdir()
    inputs_hash = fish_inputs(Path('fish-input'))
    (build / 'fish').mkdir()
    Path('fish-input').rename(build / 'fish/native')
    verify_source(source_hash)
    patches = upstream.tree(Path('.'), approved)
    # Copy only the builder's offline inputs. Never clone a previous build tree.
    cache = Path(os.environ.get('NIXSPAN_INPUTS', Path.home() / 'src/nxutils26/build')).resolve(strict=True)
    check_cache(cache)
    copy_inputs(cache, build)
    # Keep the private key in the persistent signing directory.
    signing = Path.home() / 'src/nxutils26/build/signing'
    require((signing / 'repository.pem').is_file(), 'Missing signing key')
    (build / 'signing').mkdir()
    identity = dict(version=version, commit=commit, build=job, builder='MINI', upstream=approved,
                    source_sha256=source_hash, patches=patches, fish_inputs_sha256=inputs_hash)
    (build / 'identity.json').write_text(json.dumps(identity), encoding='ascii')
    env = {k: v for k, v in os.environ.items() if not k.startswith(('NX_', 'NIXSPAN_', 'PYTHONOPTIMIZE'))}
    env.update(NX_BUILD_STREAM='1', NIXSPAN_ACCEPTANCE='1', NIXSPAN_RELEASE_TAG=version, NIXSPAN_BUILD_ID=job, NIXSPAN_SIGNING=str(signing))
    subprocess.run(['cmd.exe', '/d', '/c', 'llvm.cmd', 'packages'], env=env, check=True)


if __name__ == '__main__':
    import runpy
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tools/quiet_build.py'))['quiet_build']()
    sys.path.insert(0, str(Path('tests/lifecycle').resolve()))
    from acceptance import watchdog, emit, short
    timer = watchdog(int(sys.argv[4]), 'Windows build and runtime')
    try:
        main(*sys.argv[1:4])
    except subprocess.CalledProcessError as error:
        # Read the failed recipe only after Bash closes its redirected output.
        from build_error import diagnostic
        os.environ['NIXSPAN_ACCEPTANCE'] = '1'
        stage = Path('build/stages')
        name = 'llvm.cmd packages'
        detail = f'exit {error.returncode}'
        if (stage / 'current').is_file():
            name = (stage / 'current').read_text().strip()
            if (stage / 'output').is_file():
                with (stage / 'output').open(encoding='utf-8', errors='replace') as log:
                    detail = diagnostic(log, error.returncode)
            marker = stage / 'command'
            context = ' '.join(path.read_text(errors='replace').strip() for path in
                               (stage / 'entry', marker) if path.is_file())
            detail = context[:90] + ' ' + detail
        emit('FAILED', name, detail)
        sys.exit(error.returncode)
    except Exception as error:
        os.environ['NIXSPAN_ACCEPTANCE'] = '1'
        emit('ERROR', 'MINI setup', short(error))
        sys.exit(1)
    finally:
        timer.cancel()
