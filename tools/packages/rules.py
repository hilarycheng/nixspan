"""Checks shared by the MINI builder and the release controller."""
from hashlib import file_digest, sha256
from io import BytesIO
import json
import os
import sys
from statistics import median
from pathlib import Path
import re
import tarfile
from zipfile import ZipFile

BASE = 'nixspan-base-windows-x64.zip'
REPO = 'nixspan-repo-windows-x64.zip'
FILES = {BASE, REPO, 'SHA256SUMS', 'manifest.json'}
SHELLS = ('fish', 'zsh')
PATH_COUNTS = (100, 300, 600)
POOL = ('bin/nxpool.exe', 'bin/nxworker.exe')
REQUIRED_IMAGES = (*POOL, 'bin/bash.exe', 'bin/bash-native.exe', 'bin/fish.exe',
                   'bin/zsh.exe', 'bin/zsh.nx.dll', 'bin/git.exe', 'bin/stty.exe', 'bin/stty.nx.dll')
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
    # CPython deliberately ships checked-hash bytecode alongside its standard library.
    name = re.sub(r'^(usr/lib/python3[.]14/(?:[a-zA-Z0-9_]+/)*)__pycache__(?:/([a-zA-Z0-9_-]+)[.]cpython-314[.]pyc)?/?$',
                  r'\1\2.py', name)
    parts = name.lower().rstrip('/').split('/')
    require(not any(p in ('', '.', '..', '.git', '__pycache__', 'test', 'tests', 'fixtures', 'build',
                          'target', 'sample', 'samples', 'unit-test', 'unit-tests', 'cmakefiles') for p in parts)
            and not re.search(r'[:\\]', name), f'Unexpected deployment path {name}')
    leaf = parts[-1]
    if name.startswith('usr/share/licenses/') and leaf.endswith('copying.lib'):
        return
    require(not leaf.endswith(('.obj', '.pdb', '.ilk', '.exp', '.lib', '.o', '.pyc', '.log', '.class',
                               '.key', '.private', '.tmp', '.bak', '.a', '-test.exe', '-tests.exe', '-bench.exe'))
            and leaf not in ('repository.pem', 'id_rsa', 'id_ed25519', 'helloworld.java', 'helloworld.jar',
                             'pom.xml', 'cmakecache.txt', 'sdk-session.exe',
                             'sdk-session.nx.dll', 'runner.exe', 'bench.exe', 'test-mini'),
            f'Build or test file in deployment {name}')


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


def check_install(root, report):
    installed_tools(root)
    require((root / 'VERSION.txt').read_text('ascii') == report['release']['version'] + '\n',
            'Installed version mismatch')
    images = report['image_sha256']
    for name in REQUIRED_IMAGES:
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


def latency(samples, count):
    require(len(samples) == count, f'Expected {count} samples, got {len(samples)}')
    bad = [(i, t) for i, t in enumerate(samples, 1) if not 0 <= t < 50]
    require(not bad, f'Expected every sample below 50 ms, failed samples: {bad}')


def prompt_latency(shell, entering, leaving, keys):
    failures = []
    for label, samples, count in [('cd dirty', entering, 30), ('cd ..', leaving, 30), ('git gc keys', keys, 180)]:
        try:
            latency(samples, count)
        except ValueError as error:
            error.add_note(label)
            failures.append(error)
    if failures:
        raise ExceptionGroup(f'{shell} latency checks failed', failures)


def session_growth(samples):
    labels = [f'Fish {i}' for i in range(10)] + ['pool', 'nxpool host']
    require(len(samples) == 21 and all(len(row) == len(labels) for row in samples),
            'Expected ten shells, pool totals and host counters over twenty rounds')
    failures = []
    for label, series in zip(labels, zip(*samples, strict=True), strict=True):
        for kind, values in zip(('KiB', 'handles'), zip(*series, strict=True), strict=True):
            require(min(values) > 0, f'Invalid {label} {kind}')
            windows = [median(values[i:i+4]) for i in range(1, 21, 4)]
            tolerance = 1024 if kind == 'KiB' else 0
            if windows[-1] > windows[0] + tolerance or all(a < b for a, b in zip(windows, windows[1:])):
                failures.append((label, kind, windows))
    require(not failures, failures)


def folder_switch(entering, leaving, snapshots):
    require(len(snapshots) == 101, 'Missing folder switch samples')
    failures = []
    for label, times in [('enter', entering), ('leave', leaving)]:
        try:
            latency(times, 100)
        except ValueError as error:
            failures.append(f'{label}: {error}')
            if len(times) != 100:
                continue
        first, last = median(times[:20]), median(times[-20:])
        if last > first + max(1, first * .10):
            failures.append(f'{label} slowed from {first} to {last} ms')
    columns = list(zip(*snapshots, strict=True))
    labels = ('shell KiB', 'shell handles', 'pool KiB', 'pool handles', 'host KiB', 'host handles')
    require(len(columns) == len(labels), 'Incomplete shell or pool telemetry')
    for label, values in zip(labels, columns):
        require(min(values) > 0, f'Invalid {label}')
        windows = [median(values[i:i+20]) for i in range(1, 101, 20)]
        tolerance = 1024 if label.endswith('KiB') else 0
        if windows[-1] > windows[0] + tolerance or all(a < b for a, b in zip(windows, windows[1:])):
            failures.append(f'Possible leak in {label}: {windows}')
    require(not failures, failures)


def growth(samples, mib):
    require(len(samples) >= 3 and max(samples[-2:]) - samples[0] <= mib * 1024,
            f'Idle private memory grew by more than {mib} MiB: {samples}')


def identity():
    if __package__:
        from . import upstream
    else:
        import upstream
    info = json.loads(Path('build/identity.json').read_bytes())
    upstream.tree(Path('.'), info.pop('upstream', []))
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


def pool_hashes():
    return {name: digest(Path('build/clang/pool') / Path(name).name) for name in POOL}


def verify_pool():
    require(json.loads(Path('build/pool-hashes.json').read_bytes()) == pool_hashes(),
            'Runtime changed after compilation')


if __name__ == '__main__':
    identity()
    if sys.argv[1:] == ['preflight']:
        require(not Path('build/clang/pool').exists(), 'Expected a clean build')
    elif sys.argv[1:] == ['capture']:
        with Path('build/pool-hashes.json').open('x') as stream:
            json.dump(pool_hashes(), stream)
    else:
        sys.exit('Unknown build step')
