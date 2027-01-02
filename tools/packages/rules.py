"""Checks shared by the MINI builder and the release controller."""
from hashlib import file_digest, sha256
from io import BytesIO
import json
import os
import sys
from math import ceil, isfinite
from statistics import mean, median
from pathlib import Path
import re
import tarfile
from zipfile import ZipFile

if __package__:
    from . import upstream
else:
    # Windows starts this script in a fresh, isolated interpreter for each build phase.
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import upstream

BASE = 'nixspan-base-windows-x64.zip'
REPO = 'nixspan-repo-windows-x64.zip'
FILES = {BASE, REPO, 'SHA256SUMS', 'manifest.json'}
SHELLS = ('fish', 'zsh')
PATH_COUNTS = (100, 300, 600)
POOL = ('bin/nxpool.exe', 'bin/nxworker.exe')
INTERPRETERS = ('fish', 'bash', 'zsh')
SHELL_IMAGES = tuple(f'bin/{shell}{ext}' for shell in INTERPRETERS for ext in ('.exe', '.nx.dll'))
GIT_COMMANDS = ('git', 'git-upload-pack', 'git-receive-pack', 'git-upload-archive',
                'git-remote-http', 'git-remote-https')
BASE_IMAGES = (*POOL, *(f'bin/{name}{ext}' for name in ('fish', 'bash', 'pacman', 'stty')
                        for ext in ('.exe', '.nx.dll')))
REQUIRED_IMAGES = (*POOL, *SHELL_IMAGES, *(f'bin/{name}{ext}' for name in (*GIT_COMMANDS, 'pacman', 'stty')
                                          for ext in ('.exe', '.nx.dll')))
VERSION = Path(__file__).resolve().parents[2] / 'VERSION'


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def version(text):
    require(re.fullmatch(r'(?:0|[1-9][0-9]*)(?:\.(?:0|[1-9][0-9]*)){2}', text),
            f'Expected MAJOR.MINOR.MICRO, got {text!r}')
    return tuple(map(int, text.split('.')))


def current():
    value = VERSION.read_text('ascii').removesuffix('\n')
    version(value)
    return value


def advance(old, new):
    previous, target = version(old), version(new)
    require(target > previous, f'Reused or older release {new}')
    if target[0] != previous[0]:
        require(target[1:] == (0, 0), 'Reset minor and micro on a major change')
    elif target[1] != previous[1]:
        require(target[2] == 0, 'Reset micro on a minor change')


def digest(path):
    with path.open('rb') as f:
        return file_digest(f, 'sha256').hexdigest()


def package_order(value):
    upstream, revision = value.rsplit('-', 1)
    parts = tuple((1, int(x)) if x.isdigit() else (0, x)
                  for x in re.findall(r'[0-9]+|[a-z]+', upstream.lower()))
    return parts, int(revision)


def check_packages(old, new):
    require(old['public_key_sha256'] == new['public_key_sha256'], 'Unexpected repository key change')
    for group in ('base', 'packages'):
        for name, item in new[group].items():
            prior = old[group].get(name)
            if prior and prior['SHA256SUM'] != item['SHA256SUM']:
                # Release recipes use numeric pkgrel and dotted version components.
                before, after = prior['VERSION'], item['VERSION']
                require(before != after, f'{name} changed without a package version bump')
                require(package_order(after) > package_order(before), f'{name} package downgrade')


def allowed(name):
    parts = name.lower().rstrip('/').split('/')
    require(not any(p in ('', '.', '..', '.git', '__pycache__', 'test', 'tests', 'fixtures', 'build',
                          'target', 'sample', 'samples', 'unit-test', 'unit-tests', 'cmakefiles') for p in parts)
            and not re.search(r'[:\\]', name), f'Unexpected deployment path {name}')
    leaf = parts[-1]
    if leaf.endswith('.exe'):
        require(not re.search(r'[-_.](?:native|pool|launcher|wrapper|real)\.exe$', leaf),
                f'Renamed executable {name}')
    if leaf.endswith(('.exe', '.nx.dll')) and leaf.split('.')[0] in INTERPRETERS:
        require(name in SHELL_IMAGES, f'Unexpected shell image {name}')
    if name.startswith('usr/share/licenses/') and leaf.endswith('copying.lib'):
        return
    require(not leaf.endswith(('.obj', '.pdb', '.ilk', '.exp', '.lib', '.o', '.pyc', '.log', '.class',
                               '.key', '.private', '.tmp', '.bak', '.a', '-test.exe', '-tests.exe', '-bench.exe'))
            and leaf not in ('repository.pem', 'id_rsa', 'id_ed25519', 'helloworld.java', 'helloworld.jar',
                             'pom.xml', 'cmakecache.txt', 'sdk-session.exe',
                             'sdk-session.nx.dll', 'runner.exe', 'bench.exe', 'test-mini'),
            f'Build or test file in deployment {name}')


def executable_name(target, source):
    """Preserve command names. GNU Awk also provides the POSIX awk command."""
    allowed(target)
    require(Path(target).name == source.name or (target, source.name) == ('bin/awk.exe', 'gawk.exe'),
            f'Renamed executable {source.name} as {target}')


def shell_images(images):
    """Require one public executable and one runtime module for each shell."""
    owners = {}
    for name in SHELL_IMAGES:
        require(name in images, f'Missing shell image {name}')
        value = images[name]
        require(value not in owners, f'Duplicate shell image {name}')
        owners[value] = name
    for path, value in images.items():
        allowed(path)
        require(owners.get(value, path) == path, f'Duplicate shell image {path}')


def checksums(folder):
    sums = (folder / 'SHA256SUMS').read_text('ascii').splitlines()
    require(sorted(sums) == sorted(digest(folder / n) + '  ' + n for n in FILES - {'SHA256SUMS'}),
            'Release checksum mismatch')


def inspect_pair(folder, identity, previous):
    require({p.name for p in folder.iterdir()} == FILES, 'Unexpected distribution contents')
    checksums(folder)
    raw = (folder / 'manifest.json').read_bytes()
    report = json.loads(raw)
    require(report['release'] == identity, 'Wrong version, source, build ID or builder')
    version(identity['version'])
    require(report['runtime'] == identity['version'], 'Runtime version mismatch')
    check_packages(previous, report)
    images = {}

    def inspect(name, stream, preinstalled=False):
        allowed(name)
        if name.lower().endswith(('.exe', '.dll')):
            key = name.lower()
            value = file_digest(stream, 'sha256').hexdigest()
            if preinstalled:
                require(images.get(key) == value, f'Preinstalled image mismatch {key}')
            else:
                require(key not in images, f'Duplicate image {key}')
                images[key] = value

    with ZipFile(folder / BASE) as base:
        require(base.read('manifest.json') == raw, 'Embedded manifest mismatch')
        require(base.read('VERSION.txt') == (identity['version'] + '\n').encode(), 'Wrong installed version')
        require(len({n.lower() for n in base.namelist()}) == len(base.namelist()), 'Duplicate Base path')
        for item in base.infolist():
            allowed(item.filename)
            if not item.is_dir():
                with base.open(item) as stream:
                    inspect(item.filename, stream)
    with ZipFile(folder / REPO) as repo:
        expected = {'repo/nixspan.db'}
        for package, pkg in report['packages'].items():
            name = 'repo/' + pkg['FILENAME']
            expected.update((name, 'repo/proofs/' + pkg['SHA256SUM'] + '.sig'))
            data = repo.read(name)
            require(sha256(data).hexdigest() == pkg['SHA256SUM'], name)
            with tarfile.open(fileobj=BytesIO(data), mode='r:gz') as archive:
                for item in archive:
                    allowed(item.name)
                    if not item.isdir():
                        require(item.isfile(), item.name)
                        with archive.extractfile(item) as stream:
                            inspect(item.name, stream, package in report['preinstalled'])
        members = [p.filename for p in repo.infolist() if not p.is_dir()]
        require(sorted(members) == sorted(expected), 'Unexpected offline repository files')
        require(sha256(repo.read('repo/nixspan.db')).hexdigest() == report['database_sha256'], 'Database mismatch')
    shell_images(images)
    require(set(POOL) <= images.keys() and images == report['image_sha256']
            and images.keys() == report['executables'].keys(), 'ZIPs differ from the fresh build')
    return report


def installed_tools(root):
    tools = set()
    for record in (root / 'var/lib/pacman/local').glob('*/files'):
        for name in record.read_text(encoding='utf-8').splitlines():
            if name.startswith('bin/') and not name.endswith('/'):
                allowed(name)
                require((root / name).is_file(), f'Missing installed tool {name} from {record.parent.name}')
                tools.add(name)
    return tools


def installation_inventory(root):
    """Compare installed package versions, ownership and content without user data or timestamps."""
    inventory = {}
    local = root / 'var/lib/pacman/local'
    for package in local.iterdir():
        if not package.is_dir():
            continue
        files = (package / 'files').read_text(encoding='utf-8').splitlines()
        require(files and files[0] == '%FILES%', f'Invalid inventory for {package.name}')
        inventory[package.name] = {}
        for name in files[1:]:
            if not name:
                break
            if name.endswith('/'):
                continue
            allowed(name)
            path = root / name
            require(path.is_file() and path.resolve() == path.absolute(), f'Missing or redirected {name}')
            inventory[package.name][name] = digest(path)
    require(inventory, 'Empty installation inventory')
    return inventory


def verify_upgrade(root, clean):
    upgraded = installation_inventory(root)
    changed = clean.keys() ^ upgraded.keys()
    require(not changed, 'Upgrade package mismatch ' + ', '.join(sorted(changed)[:4]))
    for package, files in clean.items():
        actual = upgraded[package]
        for name in files.keys() | actual.keys():
            require(files.get(name) == actual.get(name), f'Upgrade mismatch {package} {name}')


def retire_shells(root, previous):
    """Remove obsolete base shell executables only if they still match the old ZIP."""
    with ZipFile(previous / BASE) as archive:
        for name in ('bin/bash-native.exe', 'bin/fish-pool.exe', 'bin/fish-native.exe'):
            dest = root / name
            if name not in archive.namelist() or not dest.exists():
                continue
            with archive.open(name) as old:
                require(dest.resolve() == dest.absolute() and dest.is_file() and
                        digest(dest) == file_digest(old, 'sha256').hexdigest(),
                        f'Modified legacy shell {name}')
            dest.unlink()


def check_install(root, report, *, base_only=False):
    installed_tools(root)
    require((root / 'VERSION.txt').read_text('ascii') == report['release']['version'] + '\n',
            'Installed version mismatch')
    images = report['image_sha256']
    shell_images(images)
    for path in root.rglob('*'):
        if path.suffix.lower() in ('.exe', '.dll') and path.is_file():
            name = path.relative_to(root).as_posix()
            allowed(name)
            require(name.lower() in images, 'Unmanaged installed image ' + name)
            require(not path.is_symlink() and path.resolve() == path.absolute(),
                    'Redirected installed image ' + name)
    for name in REQUIRED_IMAGES:
        require(name in images, 'Missing release image ' + name)
    for name in (BASE_IMAGES if base_only else REQUIRED_IMAGES):
        require(name in images and (root / name).is_file(), 'Missing installed ' + name)
    for name, expected in images.items():
        if (root / name).exists():
            require(digest(root / name) == expected, 'Stale installed ' + name)


def maven_cases():
    for version in ('3.9.8', '3.9.16'):
        yield version, 'cmd', 'windows'
        for shell in (*SHELLS, 'bash'):
            for style in ('windows', 'posix'):
                yield version, shell, style


def both_shells(check):
    failures = []
    for shell in SHELLS:
        try:
            check(shell)
        except Exception as error:
            error.add_note(f'Required shell: {shell}')
            failures.append(error)
    if failures:
        raise ExceptionGroup('Required shell checks failed', failures)


ROUNDS = 99
WARMUP = 10


def describe(values):
    ordered = list(values)
    require(ordered and all(type(t) in (int, float) and isfinite(t) and t >= 0 for t in ordered),
            'Invalid sample')
    ordered.sort()
    return dict(mean=mean(ordered), median=median(ordered), low=ordered[0], high=ordered[-1],
                **{f'p{p}': ordered[ceil(len(ordered) * p / 100) - 1] for p in (90, 95, 99)})


def round_stats(samples):
    require(len(samples) == ROUNDS, f'Expected {ROUNDS} samples, got {len(samples)}')
    return describe(samples)


def compare_interactive(linux, mini):
    # Only explicitly identified lightweight prompt operations qualify.
    if not linux or not mini:
        return 'NOT RUN'
    baseline, actual = round_stats(linux['ms']), round_stats(mini['ms'])
    for run in (linux, mini):
        correct, exits = run.get('correct', []), run.get('exit', [])
        require(len(correct) == len(exits) == ROUNDS and all(v is True for v in correct)
                and all(type(v) is int and v == 0 for v in exits),
                'Incorrect or missing command results')
    for run in (linux, mini):
        if (run.get('validated') is not True or run.get('warmup') != WARMUP
                or run.get('jobs') != 1 or not all(run.get(k) for k in
                    ('build', 'cpu', 'memory', 'affinity', 'load', 'git', 'shell', 'path', 'fixture', 'prompt'))):
            return 'NOT VALIDATED'
    if (linux.get('os') != 'Linux' or mini.get('os') != 'MINI'
            or any(linux.get(k) != mini.get(k) for k in
                   ('operation', 'lightweight', 'git', 'shell', 'path', 'fixture', 'prompt'))):
        return 'NOT VALIDATED'
    if (mini.get('lightweight') is not True or baseline['p90'] > 50
            or mini.get('operation') not in ('cd dirty', 'cd ..', 'git status')):
        return 'INFO'
    require(actual['p90'] <= 50, f"{mini['operation']} p90={actual['p90']}ms > 50ms")
    return 'PASS'


def growth(samples, label='private KiB'):
    require(len(samples) >= 5 and min(samples) > 0, f'Invalid {label} samples')
    # Ignore isolated spikes and cache growth that settles into a plateau.
    windows = [median(samples[i*len(samples)//5:(i+1)*len(samples)//5]) for i in range(5)]
    require(not all(a < b for a, b in zip(windows, windows[1:])),
            f'Suspected leak in {label}: {windows[0]} to {windows[-1]}')


def session_growth(samples):
    labels = [f'Fish {i}' for i in range(10)] + ['pool', 'nxpool host']
    require(len(samples) == ROUNDS + 1 and all(len(row) == len(labels) for row in samples),
            'Expected ten shells, pool totals and host counters over 99 rounds')
    for label, series in zip(labels, zip(*samples, strict=True), strict=True):
        for kind, values in zip(('KiB', 'handles'), zip(*series, strict=True), strict=True):
            growth(values[1:], f'{label} {kind}')


def folder_switch(entering, leaving, snapshots):
    require(len(snapshots) == ROUNDS + 1, 'Missing folder switch samples')
    round_stats(entering)
    round_stats(leaving)
    labels = ('shell KiB', 'shell handles', 'pool KiB', 'pool handles', 'host KiB', 'host handles')
    columns = list(zip(*snapshots, strict=True))
    require(len(columns) == len(labels), 'Incomplete shell or pool telemetry')
    for label, values in zip(labels, columns):
        growth(values[1:], label)


def source_digest(files):
    # A Windows checkout cannot preserve Unix file modes. Compare paths and bytes.
    require('VERSION' in files and len(set(map(str.casefold, files))) == len(files),
            'Missing version or conflicting source paths')
    return sha256(json.dumps(files, sort_keys=True, separators=(',', ':')).encode('ascii')).hexdigest()


def source_archive(path):
    files = {}
    with tarfile.open(path, 'r:') as archive:
        for item in archive:
            name = item.name
            require(not set(name.split('/')) & {'', '.', '..'} and not re.search(r'[:\\]', name),
                    f'Unexpected source path {name}')
            if item.isdir():
                continue
            require(item.isfile() and name not in files, f'Unexpected source member {name}')
            with archive.extractfile(item) as stream:
                files[name] = file_digest(stream, 'sha256').hexdigest()
    return source_digest(files)


def verify_source(expected, root=Path('.')):
    actual = source_digest({name: digest(path) for name, path in upstream.source_files(root)})
    require(actual == expected, 'Source tree differs from the Git archive')


def identity():
    info = json.loads(Path('build/identity.json').read_bytes())
    verify_source(info['source_sha256'])
    patches = upstream.tree(Path('.'), info.pop('upstream', []))
    require(patches == info['patches'], 'Upstream inputs changed during build')
    require(fish_inputs(Path('build/fish/native')) == info['fish_inputs_sha256'],
            'Fish inputs changed during build')
    require(os.name == 'nt' and __debug__ and info['builder'] == 'MINI' and
            os.environ.get('COMPUTERNAME', '').lower() == 'win' and Path.home().name == 'builder' and
            'SSH_CONNECTION' in os.environ and
            current() == info['version'] == os.environ['NIXSPAN_RELEASE_TAG'] and
            info['build'] == os.environ['NIXSPAN_BUILD_ID'] and
            Path.cwd() == Path.home() / ('nx-' + info['build']), 'Use tools/release.py build via MINI')
    return info


def verify_awk(report):
    packages = report['packages']
    gawk = packages.get('gawk', {})
    require('awk' not in packages and all('awk' in gawk.get(field, '').splitlines()
            for field in ('PROVIDES', 'REPLACES', 'CONFLICTS')), 'Expected GNU Awk as sole awk provider')
    for name, package in packages.items():
        if name != 'gawk':
            require(not any(p.split('=')[0] == 'awk' for p in package.get('PROVIDES', '').splitlines()),
                    'Duplicate awk provider')
    images = report['image_sha256']
    require('ports/awk.exe' not in images, 'Legacy console awk')
    for ext in ('.exe', '.nx.dll'):
        expected = digest(Path('build/gawk') / ('gawk' + ext))
        require(images.get('bin/awk' + ext) == images.get('bin/gawk' + ext) == expected,
                'Missing or stale GNU Awk pair')


def verify_stty(images):
    for name in ('stty.exe', 'stty.nx.dll'):
        require(images.get('bin/' + name) == digest(Path('build/clang/utils') / name),
                'Missing or stale GNU stty image ' + name)


def verify_clients(images):
    names = ('ports/nc.exe', 'ports/telnet.exe')
    expected = {name: digest(Path('build/clang') / name) for name in names}
    require(len(set(expected.values())) == 2, 'Shared client image')
    for name, value in expected.items():
        require(images.get(name) == value, 'Stale or missing client ' + name)
        require(value != images.get('ports/diff.exe'), 'BusyBox client ' + name)


FISH_INPUTS = ('fish.lib', 'main.obj', 'probes/std/main.obj', 'probes/std/stdprobe.lib',
               'probes/x86_64-pc-windows-msvc/libcompiler_builtins.rlib',
               'probes/x86_64-pc-windows-msvc/probe.lib', 'probes/x86_64-unknown-nixspan/probe.lib')


def fish_inputs(folder):
    """Check the exact cross-build before passing anything to the Windows linker."""
    require(folder.is_dir() and not folder.is_symlink(), 'Missing MINI Fish build')
    files = set()
    for path in folder.rglob('*'):
        require(not path.is_symlink() and not getattr(path, 'is_junction', lambda: False)(), path)
        if not path.is_dir():
            require(path.is_file() and path.stat().st_size > 0, f'Invalid Fish input {path}')
            files.add(path.relative_to(folder).as_posix())
    require(files == {*FISH_INPUTS, 'SHA256SUMS'}, 'Unexpected or missing Fish input')
    return fish_digest({name: digest(folder / name) for name in files})


def fish_digest(files):
    require(files.keys() == {*FISH_INPUTS, 'SHA256SUMS'}, 'Incomplete Fish inputs')
    sums = ''.join(f'{files[name]}  {name}\n' for name in FISH_INPUTS)
    require(files['SHA256SUMS'] == sha256(sums.encode('ascii')).hexdigest(), 'Stale Fish input')
    return files['SHA256SUMS']


def fish_archive(path):
    """Validate the Linux output before forwarding it to Windows."""
    files = {}
    dirs = {d.as_posix() for name in FISH_INPUTS for d in Path(name).parents if d != Path('.')}
    with tarfile.open(path, 'r:gz') as archive:
        for item in archive:
            if item.isdir() and item.name in dirs:
                continue
            require(item.isfile() and item.name in (*FISH_INPUTS, 'SHA256SUMS')
                    and item.name not in files and item.size > 0, 'Unexpected Fish archive member')
            with archive.extractfile(item) as data:
                files[item.name] = file_digest(data, 'sha256').hexdigest()
    return fish_digest(files)


def programs(recipe, variable):
    text = (VERSION.parent / recipe).read_text(encoding='utf-8')
    names = text.split(variable + '=(', 1)[1].split(')', 1)[0].split()
    require(names and len(set(names)) == len(names)
            and all(re.fullmatch('[a-zA-Z0-9_.+-]+', name) for name in names),
            'Invalid command list in ' + recipe)
    return names


def runtime_files():
    """Pin outputs before packaging. Include the public command and its matching Native module."""
    build = Path('build')
    files = {name: build / 'clang/pool' / Path(name).name for name in POOL}
    for folder, commands in (
        ('clang/utility-shells', ('fish', 'bash')),
        ('zsh', ('zsh',)),
        ('pacman', ('pacman',)),
        ('git', GIT_COMMANDS),
        ('clang/utils', programs('ports/utils/build.sh', 'utility_programs')),
        ('openssh', ('ssh', 'ssh-add', 'ssh-agent', 'ssh-keygen', 'scp', 'sftp')),
        ('bzip2', ('bzip2', 'bunzip2', 'bzcat', 'bzip2recover')),
        ('pkgconf', ('pkgconf', 'pkg-config')),
        ('bc', ('bc', 'dc')),
        ('vim-native', ('vi',)),
        *((name, (name,)) for name in ('gawk', 'make', 'nano', 'jq', 'pngcrush', 'rsync', 'tmux')),
    ):
        for command in commands:
            for ext in ('.exe', '.nx.dll'):
                leaf = command + ext
                require('bin/' + leaf not in files, 'Conflicting build output ' + leaf)
                files['bin/' + leaf] = build / folder / leaf
    for ext in ('.exe', '.nx.dll'):
        files['bin/awk' + ext] = files['bin/gawk' + ext]
    for folder, names in (
        ('clang/ports', '7z brotli curl diff dos2unix fd fzf gunzip gzip htop less lzmadec lzmainfo '
                        'nc patch rg telnet unix2dos unxz unzip unzstd vim wget xz xzcat xzdec zip zstd zstdcat'),
        ('groff/stage/ports', 'groff troff grotty tbl preconv eqn pic soelim'),
        ('neovim/bin', 'nvim win32yank'),
    ):
        for name in names.split():
            files['ports/' + name + '.exe'] = build / folder / (name + '.exe')
    for name in ('libbrotlicommon', 'libbrotlidec', 'libbrotlienc', 'libzstd'):
        files['ports/' + name + '.dll'] = build / 'clang/ports' / (name + '.dll')
    for name in ('c', 'lua', 'markdown', 'markdown_inline', 'query', 'vim', 'vimdoc'):
        path = 'lib/nvim/parser/' + name + '.dll'
        files[path] = build / 'neovim' / path
    return files


def runtime_hashes():
    result = {}
    for name, path in runtime_files().items():
        require(path.is_file() and not path.is_symlink() and path.stat().st_nlink == 1
                and path.resolve() == path.absolute(), 'Missing or redirected build output ' + name)
        result[name] = digest(path)
    return result


def verify_runtime(images=None):
    expected = json.loads(Path('build/runtime-hashes.json').read_bytes())
    require(expected == runtime_hashes(), 'Runtime changed after compilation')
    if images is not None:
        for name, value in expected.items():
            require(images.get(name) == value, 'Missing or stale runtime image ' + name)


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == 'verify-source':
        verify_source(sys.argv[2])
        sys.exit(0)
    if sys.argv[1:] == ['fish-inputs']:
        fish_inputs(Path('build/fish/native'))
        sys.exit(0)
    identity()
    if sys.argv[1:] == ['preflight']:
        require(not Path('build/clang/pool').exists(), 'Expected a clean build')
    elif sys.argv[1:] == ['capture']:
        with Path('build/runtime-hashes.json').open('x') as stream:
            json.dump(runtime_hashes(), stream)
    else:
        sys.exit('Unknown build step')
