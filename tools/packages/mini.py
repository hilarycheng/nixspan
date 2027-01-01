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
    from .rules import current, digest, fish_inputs, maven_cases, require, verify_source
else:
    # Embedded Windows Python can omit the script directory from sys.path.
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    from rules import current, digest, fish_inputs, maven_cases, require, verify_source
    import upstream


LLVM_TOOLS = ('clang', 'lld-link', 'llvm-ar', 'llvm-lib', 'llvm-nm')


def cache_manifest():
    entries = {}
    for line in Path(__file__).with_name('cache-inputs.txt').read_text(encoding='utf-8').splitlines():
        sha, name = line.split('  ', 1)
        require(re.fullmatch('[0-9a-f]{64}', sha) and name not in entries and
                name.split('/')[0] in ('upstream', 'win-tools-src', 'bash', 'git', 'fish', 'interop',
                                       'clients', 'libcurl', 'openssh', 'openssl', 'ssh-host') and
                not set(name.split('/')) & {'', '.', '..'} and not re.search(r'[:\\]', name),
                f'Invalid cache entry: {name}')
        entries[name] = sha
    require(entries, 'Empty MINI cache manifest')
    return entries


def check_cache(cache, entries):
    problems = []
    for name, expected in entries.items():
        path = cache / name
        if not path.is_file() or path.resolve() != path.absolute():
            problems.append(f'missing or redirected: {name}')
        elif digest(path) != expected:
            problems.append(f'SHA-256 mismatch: {name}')
    if problems:
        raise ValueError(f'{len(problems)} cache input errors: ' + ', '.join(problems[:3]))
    for tool in LLVM_TOOLS:
        exe = cache / 'llvm-host/clang64/bin' / (tool + '.exe')
        require(exe.is_file() and exe.stat().st_size, f'Missing LLVM tool: {tool}')


def prepare_ssh_host(build, entries):
    """Install only locked Host Python wheels in the disposable workspace."""
    from zipfile import ZipFile
    site = (build / 'ssh-site').resolve()
    site.mkdir()
    for name, expected in entries.items():
        if not name.startswith('ssh-host/'):
            continue
        wheel = build / name
        require(wheel.suffix == '.whl' and digest(wheel) == expected, f'Invalid host wheel: {name}')
        with ZipFile(wheel) as archive:
            archive.extractall(site)
    sys.path.insert(0, str(site))
    import paramiko
    require(Path(paramiko.__file__).resolve().is_relative_to(site), 'Unexpected Paramiko location')


def check_java():
    jdk = Path(os.environ.get('JAVA_HOME') or Path.home() / 'Program Files/Java/jdk-21')
    for name in ('java.exe', 'javac.exe'):
        require((jdk / 'bin' / name).is_file(), f'Missing JDK input: {name}')
    for version in sorted({case[0] for case in maven_cases()}):
        for command in ('mvn', 'mvn.cmd'):
            name = f'apache-maven-{version}/bin/{command}'
            require((Path.home() / name).is_file(), f'Missing Maven input: {name}')


def copy_inputs(cache, build, entries):
    # Keep the preinstalled toolchain separate from the locked download cache.
    def reject_links(folder, names):
        for name in names:
            path = Path(folder) / name
            require(not path.is_symlink() and not getattr(path, 'is_junction', lambda: False)(),
                    f'Redirected cache input {path}')
        return []

    source = cache / 'llvm-host'
    require(source.is_dir() and source.resolve() == source.absolute(), 'Missing or redirected LLVM cache')
    shutil.copytree(source, build / 'llvm-host', ignore=reject_links)
    for name in entries:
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
    entries = cache_manifest()
    check_cache(cache, entries)
    check_java()
    copy_inputs(cache, build, entries)
    prepare_ssh_host(build, entries)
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
