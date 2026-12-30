"""Assemble a relocatable base and a signed local package store on Windows."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import sys
import tarfile
from tempfile import TemporaryDirectory
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from audit import audit
from build_byobu import build_byobu
from reuse import reuse
from store import ARCH, BASE_DIRS, EPOCH, Repository, safe_target

BUILD = Path('build')
CLANG = BUILD / 'clang'
UTILS = CLANG / 'utils'
PORTS = CLANG / 'ports'
BASE = Path('tools/packages/base')
KEY = BUILD / 'signing'
RUNTIME_VERSION = '1-12'
# ABI compatibility is independent of the runtime package release.
ABI = 'nixspan-sdk-abi=1'
FISH = Path('ports/fish/4.9.3')


def checksum(file):
    with file.open('rb') as data:
        return hashlib.file_digest(data, 'sha256').hexdigest()


def pairs(folder, names):
    return {'bin/' + name + ext: folder / (name + ext)
            for name in names.split() for ext in ('.exe', '.nx.dll')}


def tree(directory, prefix):
    return {prefix + '/' + path.relative_to(directory).as_posix(): path
            for path in directory.rglob('*') if path.is_file()}


def extract(archive, digest, destination, select):
    if checksum(archive) != digest:
        raise ValueError(archive)
    with tarfile.open(archive) as tar:
        for item in tar:
            if item.isdir():
                continue
            name = item.name.split('/', 1)[-1]
            if not select(name):
                continue
            safe_target('usr/' + name)
            # OMF has five in-tree aliases. Materialize their verified bytes.
            if not (item.isfile() or item.issym()):
                raise ValueError(item.name)
            out = destination / name
            out.parent.mkdir(parents=True, exist_ok=True)
            with tar.extractfile(item) as data, out.open('xb') as file:
                shutil.copyfileobj(data, file)


def vim_files(work):
    def console_runtime(path):
        parts = path.split('/')
        return (parts[0] == 'runtime' and len(parts) > 1
                and not {'testdir', 'test', 'images'}.intersection(parts)
                and parts[1] not in ('lang', 'bitmaps', 'icons', 'tools')
                and not path.lower().endswith(('.bat', '.cmd')))
    extract(BUILD / 'win-tools-src/vim_9.1.1230.orig.tar.xz',
            '203640cca8fa97603868ef42f34eeb723803ab15fd141b68b1cba54b7993b2bf',
            work / 'vim', console_runtime)
    return tree(work / 'vim/runtime', 'ports/vim91')


def bash_completion(work):
    folder = work / 'bash-completion'
    extract(BUILD / 'win-tools-src/bash-completion_2.16.0.orig.tar.gz',
            'c4d7edf0b035d8f6ed33294380326bde1fb8a4a8e24699566d545b4276141cc2', folder,
            lambda name: name in ('COPYING', 'bash_completion')
            or name.startswith(('completions/', 'helpers/')))
    base = 'usr/share/bash-completion'
    files = {name: src for name, src in tree(folder, base).items()
             if src.name not in ('COPYING', 'Makefile.am', 'Makefile.in')}
    files['usr/share/licenses/bash-completion/COPYING'] = folder / 'COPYING'
    # Upstream installs aliases with setup-symlinks.sh. Ship the same bytes
    # for each command on Windows without requiring a symlink privilege.
    rules = (folder / 'completions/Makefile.am').read_text(encoding='utf-8')
    for rule in rules.replace('\\\n', ' ').splitlines():
        words = rule.split()
        if words[:1] != ['$(ss)']:
            continue
        src = files[base + '/completions/' + words[1]]
        for alias in words[2:]:
            name = safe_target(base + '/completions/' + alias)
            if name in files:
                raise ValueError('Duplicate completion ' + name)
            files[name] = src
    return files


def build_omf(work):
    omf = work / 'omf'
    extract(BUILD / 'interop/omf.tar.gz',
            '58ddf98db4c3be02908047384e4e39b01b332396028d047fab7c13b41e82cc06', omf,
            lambda s: s in ('init.fish', 'repositories', 'LICENSE', 'AUTHORS') or
            s.startswith(('lib/', 'pkg/omf/', 'templates/', 'bin/', 'docs/cli/')))
    extract(BUILD / 'interop/theme.tar.gz',
            'df59d8c33f14d757f0969eeed2ad497fa3a5e1167929f88f6160713cbe445b91',
            omf / 'themes/default', lambda s: True)
    extract(BUILD / 'win-tools-src/bobthefish.tar.gz',
            '71c058daf1b59e74dbeff203611aa4cd0e883c9d071aac4ee6438099239599cb',
            omf / 'themes/bobthefish', lambda s: True)
    if not (omf / 'repositories').is_file():
        raise ValueError('Missing OMF repository list')
    port = Path('ports/oh-my-fish/043699af')
    return {**tree(omf, 'usr/share/omf'),
            'etc/fish/omf/omf.fish': port / 'omf.fish',
            'usr/libexec/omf/awk': port / 'awk',
            'usr/libexec/omf/query.awk': port / 'query.awk'}


def register(prefix, record, files):
    # Bootstrap the upstream libalpm v16 local database before pacman exists.
    # No post-install hooks or other target code run during assembly.
    directory = prefix / 'var/lib/pacman/local' / (record['NAME'] + '-' + record['VERSION'])
    directory.mkdir()
    fields = {k: v for k, v in record.items() if k not in ('FILENAME', 'CSIZE', 'SHA256SUM', 'ISIZE')}
    fields.update(SIZE=record['ISIZE'], INSTALLDATE=EPOCH)
    text = ''.join(f'%{key}%\n{value}\n\n' for key, value in fields.items())
    (directory / 'desc').write_bytes(text.encode())
    (directory / 'files').write_bytes(('%FILES%\n' + '\n'.join(sorted(files)) + '\n\n').encode())


def defaults(prefix):
    """Seed unowned launchers and shell defaults in a fresh release tree."""
    for name in ('fish.cmd', 'bash.cmd', 'zsh.cmd', 'START.txt'):
        content = (BASE / name).read_text(encoding='utf-8')
        (prefix / name).write_bytes(content.replace('\n', '\r\n').encode())
    shutil.copyfile(BASE / 'hostname.fish', prefix / 'home/.config/fish/functions/hostname.fish')
    shutil.copyfile(BASE / 'bashrc', prefix / 'home/.bashrc')
    shutil.copyfile(BASE / 'zshrc', prefix / 'home/.zshrc')


def bootstrap(prefix, work, packages, previous=None):
    for name in (*BASE_DIRS, 'home/.config/fish/functions', 'home/.config/fish/completions',
                 'home/.config/omf', 'home/.cache/fish', 'home/.local/share/fish', 'var/lib/pacman/local',
                 'var/lib/pacman/sync', 'var/cache/pacman/pkg', 'var/log', 'tmp', 'repo'):
        (prefix / name).mkdir(parents=True, exist_ok=True)
    (prefix / 'var/lib/pacman/local/ALPM_DB_VERSION').write_bytes(b'9\n')
    (prefix / 'etc/fstab').touch()
    defaults(prefix)
    shutil.copyfile(BASE / 'nixspan.conf', prefix / 'etc/nixspan.conf')

    def install(name, version, desc, license_id, files, deps=(), provides=()):
        packages.add(name, version, desc, license_id, files, deps, provides)
        for target, source in files.items():
            destination = prefix / target
            destination.parent.mkdir(parents=True, exist_ok=True)
            if destination.exists():
                raise ValueError(target)
            shutil.copyfile(source, destination)
        register(prefix, packages.records[name], files)

    install('nixspan-runtime', RUNTIME_VERSION, 'Nixspan x64 worker pool and runtime', 'MIT', {
        'bin/nxpool.exe': CLANG / 'pool/nxpool.exe', 'bin/nxworker.exe': CLANG / 'pool/nxworker.exe',
        'usr/share/licenses/nixspan/LICENSE': Path('LICENSE')}, provides=[ABI])
    if previous:
        replaced = {'bash', 'fish', 'nixspan-runtime'}
        for name, files in reuse(previous, packages, work, replaced, prefix, abi=ABI):
            register(prefix, packages.records[name], files)
        if set(packages.records) != {'nixspan-runtime', 'pacman'} or (
                ABI not in packages.records['pacman']['DEPENDS'].splitlines() or
                (prefix / 'etc/pacman.d/repository.pub').read_bytes() != (KEY / 'repository.pub').read_bytes()):
            raise ValueError('Incompatible bootstrap')
    else:
        install('pacman', '7.1.0-2', 'Pacman with native libalpm 16', 'GPL-2.0-or-later', {
            **pairs(BUILD / 'pacman', 'pacman'), 'etc/pacman.conf': Path('ports/pacman/7.1.0/pacman.conf'),
            'etc/pacman.d/repository.pub': KEY / 'repository.pub',
            'usr/share/licenses/pacman/COPYING': BUILD / 'pacman/COPYING',
            'usr/share/licenses/pacman/libarchive': BUILD / 'libarchive/COPYING',
            'usr/share/licenses/pacman/zlib': BUILD / 'libarchive/zlib-README',
            'usr/share/licenses/pacman/libcurl': BUILD / 'libcurl/COPYING',
            'usr/share/licenses/pacman/openssl': BUILD / 'openssl/LICENSE.txt'}, [ABI])
    extract(BUILD / 'bash/upstream/bash-5.3.tar.gz',
            '0d5cd86965f869a26cf64f4b71be7b96f90a3ba8b3d74e27e8e9d9d5550f31ba',
            work / 'bash', lambda s: s == 'COPYING')
    install('bash', '5.3.20-9', 'GNU Bash', 'GPL-3.0-or-later', {
        'bin/bash.exe': CLANG / 'utility-shells/bash.exe', 'bin/bash-native.exe': BUILD / 'bash/bash.exe',
        'usr/share/licenses/bash/COPYING': work / 'bash/COPYING'}, [ABI])
    extract(BUILD / 'fish/fish-4.9.3.tar.xz',
            '20998a25f73217ddcc19f499055fd587e9912d1ad6e7109120fbcf2871f0b98c',
            work / 'fish', lambda s: s == 'COPYING' or s.startswith(('share/functions/', 'share/completions/')))
    install('fish', '4.9.3-9', 'Fish shell', 'GPL-2.0-only', {
        'bin/fish.exe': CLANG / 'utility-shells/fish-pool.exe',
        'usr/share/licenses/fish/COPYING': work / 'fish/COPYING',
        'etc/fish/nixspan.fish': BASE / 'nixspan.fish', 'etc/fish/precreate.fish': FISH / 'precreate.fish',
        'etc/fish/interactive.fish': FISH / 'interactive.fish',
        'etc/fish/completions/git.fish': FISH / 'git.fish',
        **tree(work / 'fish/share', 'usr/share/fish')}, [ABI])
    packages.database()


def names(path, variable):
    return Path(path).read_text().split(variable + '=(', 1)[1].split(')', 1)[0].split()


def catalogue(repo, work, include_downloads):
    def utility(name, version, commands, desc, licenses=(), console='', extras=None, deps=(),
                license_id='custom', provides=(), revision=2):
        files = pairs(UTILS, commands)
        for item in licenses:
            files[f'usr/share/licenses/{name}/COPYING.{item}'] = UTILS / ('COPYING.' + item)
        for item in console.split():
            files['ports/' + item] = PORTS / item
        if extras:
            files.update(extras)
        repo.add(name, f'{version}-{revision}', desc, license_id, files, [ABI, *deps], provides)

    utility('procps-ng', '4.0.4', 'ps top pgrep pkill free', 'Process and memory utilities',
            ['procps', 'LIB.procps'], provides=['procps', 'top'])
    utility('htop', '3.5.3', 'htop', 'Interactive Windows process viewer',
            console='htop.exe htop-LICENSE', license_id='GPL-2.0-or-later')
    utility('fd', '10.5.2', 'fd', 'Find files by name or type', console='fd.exe fd-LICENSE',
            license_id='MIT')
    utility('fzf', '0.74.5', 'fzf', 'Fuzzy finder', console='fzf.exe fzf-LICENSE', license_id='MIT')
    utility('dos2unix', '7.5.7', 'dos2unix unix2dos', 'Convert text file line endings',
            console='dos2unix.exe unix2dos.exe dos2unix-LICENSE', license_id='BSD-2-Clause',
            provides=['unix2dos'])
    utility('7zip', '26.06', '7z', '7-Zip console archiver without RAR support',
            console='7z.exe 7zip-LICENSE 7zip-COPYING', provides=['7z'])
    utility('vim', '9.1.1230', 'vim', 'Vim console editor and runtime',
            console='vim.exe vim-LICENSE', extras=vim_files(work), license_id='Vim')
    utility('nixspan-utils', '1', 'clear reset lsof time timeout watch xargs tar ping',
            'Nixspan tools and bindings for Windows tar and ping', license_id='MIT')
    for pkg, version, command, source in [
            ('grep', '3.12', 'grep', 'grep'), ('sed', '4.9', 'sed', 'sed'),
            ('findutils', '4.11.0', 'find', 'find'), ('binutils-strings', '2.47', 'strings', 'binutils'),
            ('xxd', '9.1.1230', 'xxd', 'xxd'), ('tree', '2.2.1', 'tree', 'tree'),
            ('which', '2.21', 'which', 'which'), ('file', '5.48', 'file', 'file'),
            ('more', '2.32.1', 'more', 'more'), ('cmp', '3.12', 'cmp', 'diffutils')]:
        utility(pkg, version, command, command + ' for Nixspan', [source])
    utility('util-linux', '2.42.4', 'rev column', 'Reverse lines and format columns', ['rev', 'column'])
    for name, version, description in [
            ('less', '668', 'Text pager'), ('zip', '3.0', 'Info-ZIP archiver'),
            ('awk', '20261106', 'One True AWK'), ('rg', '16.0.0', 'ripgrep')]:
        utility('ripgrep' if name == 'rg' else name, version, name, description,
                console=name + '.exe ' + name + '-LICENSE', provides=['rg'] if name == 'rg' else [])
    for name, commands in [('diff', 'diff'), ('patch', 'patch'), ('gzip', 'gzip gunzip'),
                           ('unzip', 'unzip'), ('telnet', 'telnet'), ('nc', 'nc')]:
        utility(name, '6354', commands, 'BusyBox-w32 ' + name,
                revision=3 if name in ('nc', 'telnet') else 2,
                console=' '.join(item + '.exe' for item in commands.split()),
                extras={f'usr/share/licenses/{name}/COPYING': PORTS / 'busybox-LICENSE'},
                license_id='GPL-2.0-only')
    utility('xz', '5.8.5', 'xz unxz xzcat xzdec lzmadec lzmainfo', 'XZ Utils',
            console='xz.exe unxz.exe xzcat.exe xzdec.exe lzmadec.exe lzmainfo.exe xz-LICENSE')
    utility('brotli', '1.2.1', 'brotli', 'Brotli CLI and shared libraries',
            console='brotli.exe libbrotlicommon.dll libbrotlidec.dll libbrotlienc.dll brotli-LICENSE',
            license_id='MIT')
    utility('zstd', '1.6.0', 'zstd unzstd zstdcat', 'Zstandard CLI and shared library',
            console='zstd.exe unzstd.exe zstdcat.exe libzstd.dll zstd-LICENSE', license_id='BSD-3-Clause')
    repo.add('bzip2', '1.0.8-2', 'Bzip2 compression and recovery tools', 'bzip2-1.0.6', {
        **pairs(BUILD / 'bzip2', 'bzip2 bunzip2 bzcat bzip2recover'),
        'usr/share/licenses/bzip2/LICENSE': BUILD / 'bzip2/LICENSE'}, [ABI])
    repo.add('pkgconf', '2.5.1-2', 'Package compiler and linker flags', 'ISC', {
        **pairs(BUILD / 'pkgconf', 'pkgconf pkg-config'),
        'usr/share/licenses/pkgconf/COPYING': BUILD / 'pkgconf/COPYING'}, [ABI], ['pkg-config'])
    repo.add('make', '4.4.1-2', 'GNU Make', 'GPL-3.0-or-later', {
        **pairs(BUILD / 'make', 'make'),
        'usr/share/licenses/make/COPYING': BUILD / 'make/COPYING'}, [ABI, 'bash', 'coreutils'])
    repo.add('gawk', '5.3.2-2', 'GNU Awk', 'GPL-3.0-or-later', {
        **pairs(BUILD / 'gawk', 'gawk'),
        'usr/share/licenses/gawk/COPYING': BUILD / 'gawk/COPYING',
        'usr/share/licenses/gawk/musl-COPYRIGHT': BUILD / 'libm/COPYRIGHT'}, [ABI])
    repo.add('nano', '9.3-2', 'GNU nano with wide-character ncurses', 'GPL-3.0-or-later', {
        **pairs(BUILD / 'nano', 'nano'),
        'usr/share/licenses/nano/COPYING': BUILD / 'nano/COPYING',
        'usr/share/licenses/nano/ncurses': BUILD / 'ncurses/COPYING'}, [ABI])
    repo.add('bc', '1.07.1-2', 'GNU bc and dc calculators', 'GPL-3.0-or-later', {
        **pairs(BUILD / 'bc', 'bc dc'),
        'usr/share/licenses/bc/COPYING': BUILD / 'bc/COPYING',
        'usr/share/licenses/bc/COPYING.LIB': BUILD / 'bc/COPYING.LIB'}, [ABI], ['dc'])
    repo.add('jq', '1.8.2-2', 'JSON command-line processor', 'MIT', {
        **pairs(BUILD / 'jq', 'jq'),
        'usr/share/licenses/jq/COPYING': BUILD / 'jq/COPYING',
        'usr/share/licenses/jq/onig-COPYING': BUILD / 'jq/onig-COPYING',
        'usr/share/licenses/jq/musl-COPYRIGHT': BUILD / 'libm/COPYRIGHT'}, [ABI])
    png = BUILD / 'pngcrush'
    repo.add('pngcrush', '1.8.13-2', 'Lossless PNG optimizer', 'custom', {
        **pairs(png, 'pngcrush'), 'usr/share/licenses/pngcrush/LICENSE': png / 'LICENSE',
        'usr/share/licenses/pngcrush/libpng': png / 'libpng-LICENSE',
        'usr/share/licenses/pngcrush/zlib': BUILD / 'libarchive/zlib-README'}, [ABI])
    if include_downloads:
        for name, version in [('wget', '1.25.0'), ('curl', '8.24.0')]:
            utility(name, version, name, name + ' for Windows', console=name + '.exe ' + name + '-LICENSE',
                    deps=['ca-certificates'], extras={f'usr/share/licenses/{name}/openssl': PORTS / 'openssl-LICENSE'})
    repo.add('bash-completion', '2.16.0-2', 'Programmable completions for Bash', 'GPL-2.0-or-later',
             bash_completion(work), [ABI, 'bash', 'coreutils', 'grep', 'sed', 'gawk'])
    return complete(repo, work, include_downloads)


def complete(repo, work, include_downloads):
    repo.add('byobu', '7.25-2', 'Byobu with tmux and F9 configuration', 'GPL-3.0-only',
             build_byobu(work, extract),
             [ABI, 'nixspan-runtime>=1-8', 'bash>=5.3.20-6', 'fish>=4.9.3-5', 'tmux>=3.8a-3',
              'coreutils>=9.7-4', 'python>=3.14.11-2', 'awk', 'grep', 'sed', 'findutils', 'less'])
    core = names('ports/coreutils/9.7/build.sh', 'gnu_programs')
    repo.add('coreutils', '9.7-5', 'GNU core utilities', 'GPL-3.0-or-later', {
        **pairs(UTILS, ' '.join(core)),
        'usr/share/licenses/coreutils/COPYING.coreutils': UTILS / 'COPYING.coreutils'}, [ABI])
    cert = BUILD / 'upstream/cacert-2026-12-03.pem'
    if checksum(cert) != 'e356a5219f234da64b8589947e3a6f1ed9fc0906358c8d354d804bf3c0ff2f12':
        raise ValueError('Unexpected CA bundle')
    repo.add('ca-certificates', '20261203-2', 'Mozilla CA bundle', 'MPL-2.0',
             {'etc/ssl/cert.pem': cert, 'etc/ssl/cacert.pem': cert, 'ports/cacert.pem': cert}, [ABI])
    python = BUILD / 'python/stage'
    # Installed names resolve to Native pairs. venv copies the small
    # extensionless launchers into its own bin directory.
    launchers = {f'bin/{name}{ext}': python / ('python' + ext) if ext else
                 Path('ports/python/3.14.11/venv-launcher')
                 for name in ('python', 'python3') for ext in ('', '.exe', '.nx.dll')}
    repo.add('python', '3.14.11-2', 'CPython with SQLite, TLS, venv and snack',
             'Python-2.0 AND LGPL-2.0-only AND GPL-2.0-or-later', {
        **launchers, **tree(python / 'lib', 'usr/lib'),
        'usr/share/licenses/python/LICENSE': python / 'LICENSE',
        'usr/share/licenses/python/expat': python / 'expat-LICENSE',
        'usr/share/licenses/python/openssl': BUILD / 'openssl-socket/LICENSE.txt',
        'usr/share/licenses/python/sqlite': BUILD / 'sqlite/LICENSE.md',
        'usr/share/licenses/python/ncurses': BUILD / 'ncurses/COPYING',
        'usr/share/licenses/python/newt': BUILD / 'newt/COPYING',
        'usr/share/licenses/python/slang': BUILD / 'slang/COPYING',
        'usr/share/licenses/python/zlib': BUILD / 'libarchive/zlib-README',
        'usr/share/licenses/python/bzip2': BUILD / 'bzip2/LICENSE',
        'usr/share/licenses/python/musl': BUILD / 'libm/COPYRIGHT'},
        [ABI, 'nixspan-runtime>=1-5', 'fish>=4.9.3-3', 'bash>=5.3.20-3', 'ca-certificates>=20261203-2'], ['python3'])
    nv = BUILD / 'neovim'
    runtime = tree(nv / 'share/nvim', 'share/nvim')
    if 'share/nvim/runtime/doc/tags' not in runtime or not (nv / 'lib/nvim/parser/lua.dll').is_file():
        raise ValueError('Missing Neovim runtime or Lua parser')
    repo.add('neovim', '0.12.7-2', 'Neovim editor with LuaJIT and Tree-sitter', 'Apache-2.0 AND Vim', {
        **pairs(UTILS, 'nvim'),
        'ports/nvim.exe': nv / 'bin/nvim.exe',
        'ports/win32yank.exe': nv / 'bin/win32yank.exe',
        **{path: file for path, file in runtime.items() if file.suffix.lower() not in ('.bat', '.cmd')},
        **tree(nv / 'lib/nvim', 'lib/nvim'),
        **tree(nv / 'licenses', 'usr/share/licenses/neovim')},
        [ABI, 'fish>=4.9.3-2', 'bash>=5.3.20-2'], ['nvim'])
    return finish_catalogue(repo, work, include_downloads)


def wheel_installer(work):
    source = work / 'pypa'
    extract(BUILD / 'win-tools-src/installer-1.1.0.tar.gz',
            '5adc0c01ce62d809989e246987cd68944fe5df8af562d0358f65b2ab15cb5de7',
            source, lambda name: name == 'LICENSE' or
            (name.startswith('src/installer/') and name.endswith(('.py', 'py.typed'))))
    # The private copy of packaging validates wheel names and Python versions.
    # Neither dependency installs a Windows launcher or a global site package.
    wheel = BUILD / 'win-tools-src/packaging-26.4-py3-none-any.whl'
    if checksum(wheel) != '81383611a09c1bc0b08b76e0fd5829d7c6824c65b27a6aee339da133f4233ea2':
        raise ValueError(wheel)
    port = Path('ports/installer/1.1.0')
    return {'bin/nxwheel': port / 'nxwheel',
            'usr/libexec/nxwheel/install.py': port / 'install.py',
            **tree(source / 'src/installer', 'usr/libexec/nxwheel/installer'),
            'usr/libexec/nxwheel/' + wheel.name: wheel,
            'usr/share/licenses/python-installer/LICENSE': source / 'LICENSE'}


def add_git_and_zsh(repo):
    # Both tools link the SDK statically. Rebuild them even when reusing a signed catalogue.
    zsh = BUILD / 'zsh'
    repo.add('zsh', '5.9.2-3', 'Z shell with ZLE and programmable completion', 'custom', {
        **pairs(zsh, 'zsh'), **tree(zsh / 'share', 'usr/share/zsh'),
        'usr/share/licenses/zsh/LICENCE': zsh / 'LICENCE',
        'usr/share/licenses/zsh/ncurses': BUILD / 'ncurses/COPYING',
        'usr/share/licenses/zsh/musl': BUILD / 'libm/COPYRIGHT'}, [ABI, 'coreutils'])
    git = BUILD / 'git'
    repo.add('git', '2.56.1-3', 'Git with SSH and HTTPS transport', 'GPL-2.0-only', {
        **pairs(git, 'git git-upload-pack git-receive-pack git-upload-archive git-remote-http git-remote-https'),
        **tree(git / 'templates', 'usr/share/git-core/templates'),
        'usr/share/licenses/git/COPYING': git / 'COPYING'}, [ABI, 'ca-certificates', 'openssh', 'coreutils'])


def finish_catalogue(repo, work, include_downloads):
    add_git_and_zsh(repo)
    repo.add('python-installer', '1.1.0-1', 'Offline pure Python wheel installation for a virtual environment',
             'MIT AND (Apache-2.0 OR BSD-2-Clause)', wheel_installer(work), [ABI, 'python=3.14.11-2', 'bash'])
    # Keep the Win32 console editor and its runtime. Native vi shares the
    # runtime files and can inherit a terminal directly from Git or tmux.
    repo.add('vi', '9.1.1230-1', 'Vim for native terminals and Git', 'Vim', {
        **pairs(BUILD / 'vim-native', 'vi'),
        'usr/share/licenses/vi/ncurses': BUILD / 'ncurses/COPYING',
        'usr/share/licenses/vi/musl': BUILD / 'libm/COPYRIGHT'}, [ABI, 'vim=9.1.1230-2'])
    ssh = BUILD / 'openssh'
    repo.add('openssh', '10.6p2-3', 'OpenSSH client suite', 'custom', {
        **pairs(ssh, 'ssh ssh-add ssh-agent ssh-keygen scp sftp'),
        'etc/ssh/ssh_config': ssh / 'ssh_config',
        'usr/share/licenses/openssh/LICENCE': ssh / 'LICENCE',
        'usr/share/licenses/openssh/zlib': ssh / 'zlib-README',
        'usr/share/licenses/openssh/openssl': BUILD / 'openssl/LICENSE.txt'}, [ABI])
    repo.add('rsync', '3.5.2-3', 'Local and SSH file synchronization', 'GPL-3.0-or-later', {
        **pairs(BUILD / 'rsync', 'rsync'),
        'usr/share/licenses/rsync/COPYING': BUILD / 'rsync/COPYING',
        'usr/share/licenses/rsync/popt': BUILD / 'popt/COPYING',
        'usr/share/licenses/rsync/zlib': BUILD / 'libarchive/zlib-README',
        'usr/share/licenses/rsync/musl': BUILD / 'libm/COPYRIGHT'}, [ABI, 'openssh>=10.6p2-3'])
    tmux = BUILD / 'tmux'
    repo.add('tmux', '3.8a-4', 'Terminal multiplexer', 'ISC', {
        **pairs(tmux, 'tmux'),
        'usr/share/doc/tmux/example_tmux.conf': tmux / 'example_tmux.conf',
        'usr/share/man/man1/tmux.1': tmux / 'tmux.1',
        'usr/share/licenses/tmux/COPYING': tmux / 'COPYING',
        'usr/share/licenses/tmux/libevent': BUILD / 'libevent/LICENSE',
        'usr/share/licenses/tmux/ncurses': BUILD / 'ncurses/COPYING',
        'usr/share/licenses/tmux/musl': BUILD / 'libm/COPYRIGHT'}, [ABI, 'bash', 'coreutils'])
    repo.add('oh-my-fish', '1.043699af-3', 'Oh My Fish with default and bobthefish themes', 'MIT',
             build_omf(work), [ABI, 'fish>=4.9.3-7', 'bash', 'git', 'grep', 'sed',
                               'coreutils', 'findutils', 'awk', 'gawk'], ['omf'])
    roff = BUILD / 'groff/stage'
    commands = 'groff troff grotty tbl preconv eqn pic soelim'
    images = {name + '.exe' for name in commands.split()}
    if {p.name for p in (roff / 'ports').iterdir()} != images:
        raise ValueError('Unexpected groff helper set')
    for path in ('font/devutf8/DESC', 'font/devascii/DESC', 'tmac/eqnrc', 'tmac/troffrc', 'tmac/mandoc.tmac'):
        if not (roff / 'usr/share/groff' / path).is_file():
            raise ValueError('Missing groff data ' + path)
    repo.add('groff', '1.25.0-1', 'GNU troff and terminal formatting tools', 'GPL-3.0-or-later', {
        **pairs(UTILS, commands),
        **tree(roff / 'ports', 'ports'),
        **tree(roff / 'usr', 'usr')}, [ABI, 'bash>=5.3.20-7', 'fish>=4.9.3-6'])
    manuals = BUILD / 'man-db/stage'
    port = Path('ports/man-db/2.13.3')
    repo.add('man-db', '2.13.3-1', 'Manual lookup, indexing and keyword search', 'GPL-3.0-or-later', {
        **pairs(manuals / 'bin', 'man-db manpath mandb whatis apropos lexgrog accessdb'),
        **tree(manuals / 'usr', 'usr'),
        'bin/man': port / 'man',
        'etc/man_db.conf': port / 'man_db.conf'},
        [ABI, 'nixspan-runtime>=1-9', 'bash>=5.3.20-7', 'fish>=4.9.3-6', 'groff', 'less', 'gzip'])
    pages = BUILD / 'manuals/stage'
    for page in ('man1/ls.1', 'man1/git.1', 'man1/echo.1fish', 'man5/ssh_config.5', 'man7/gitcli.7'):
        if not (pages / 'man' / page).is_file():
            raise ValueError('Missing command manual ' + page)
    repo.add('nixspan-man-pages', '1-2', 'Offline command manuals for Nixspan', 'custom',
             {**tree(pages, 'usr/share'), 'usr/share/man/man7/nixspan.7': Path('ports/manuals/nixspan.7')},
             [ABI, 'man-db'])
    wanted = set(names('ports/utils/build.sh', 'utility_programs'))
    actual = {key[4:-4] for key in repo.owners if key.startswith('bin/') and key.endswith('.exe')}
    if not include_downloads:
        wanted -= {'wget', 'curl'}
    if wanted - actual:
        raise ValueError('Unassigned utility ' + repr(wanted - actual))
    meta = work / 'packages.txt'
    items = sorted(repo.records)
    meta.write_bytes(('\n'.join(items) + '\n').encode())
    repo.add('nixspan-tools', '1-14', 'All bundled Nixspan utilities', 'MIT',
             {'usr/share/nixspan/packages.txt': meta}, items)
    return repo.database()


def bundle(root, archive, folder):
    # Stable metadata also keeps Windows permissions out of ZIP attributes.
    with zipfile.ZipFile(archive, 'x', compression=zipfile.ZIP_DEFLATED) as output:
        for item in sorted(root.rglob('*')):
            path = (Path(folder) / item.relative_to(root)).as_posix()
            if item.is_symlink() or item.is_junction():
                raise ValueError(item)
            if item.is_dir():
                directory = zipfile.ZipInfo(path + '/', (2024, 1, 1, 0, 0, 0))
                directory.external_attr = 0x10
                output.writestr(directory, b'')
                continue
            info = zipfile.ZipInfo(path, (2024, 1, 1, 0, 0, 0))
            output.writestr(info, item.read_bytes(), compress_type=zipfile.ZIP_DEFLATED)
    print(archive, checksum(archive), flush=True)


# These tools can be carried forward together after clearing the build tree.
# Match the authenticated database records before using the installed versions.
REUSABLE_TOOLS = {'byobu': '7.25-2', 'coreutils': '9.7-5',
                  'ca-certificates': '20261203-2', 'python': '3.14.11-2', 'neovim': '0.12.7-2'}


def assemble(prefix, trial, output, previous=None, keep_tools=False):
    if keep_tools and not previous:
        raise ValueError('--keep-tools requires --reuse')
    if previous and (previous.parent != BUILD or not previous.name.startswith('releases-')
                     or previous.resolve() != previous.absolute() or trial):
        raise ValueError('Use a trusted release directly under build')
    if prefix.parent != BUILD or prefix.exists() or not prefix.name.startswith('pooltest-'):
        raise ValueError('Use a new pooltest- subdirectory of build')
    prefix.mkdir()
    with TemporaryDirectory(dir=BUILD) as scratch:
        work = Path(scratch)
        base = Repository(work / 'bootstrap', KEY)
        bootstrap(prefix, work, base, previous)
        print('PASS bootstrap', sorted(base.records), flush=True)
        repo = Repository(prefix / 'repo', KEY)
        if previous:
            replaced = {'nixspan-tools', 'groff', 'man-db', 'nixspan-man-pages', 'oh-my-fish',
                        'git', 'zsh', 'openssh', 'rsync', 'tmux', 'vi', 'python-installer'}
            if not keep_tools:
                replaced.update(REUSABLE_TOOLS)
            for name, _ in reuse(previous, repo, work, replaced, abi=ABI):
                if ABI not in repo.records[name]['DEPENDS'].splitlines():
                    raise ValueError('Incompatible runtime dependency for ' + name)
            if keep_tools:
                for name, version in REUSABLE_TOOLS.items():
                    if repo.records.get(name, {}).get('VERSION') != version:
                        raise ValueError('Missing or incompatible signed package ' + name)
                db = finish_catalogue(repo, work, True)
            else:
                db = complete(repo, work, True)
        else:
            db = catalogue(repo, work, not trial)
        if set(repo.owners) & set(base.owners):
            raise ValueError('Package conflicts with the base')
        images = audit(base, repo)
        report = dict(architecture=ARCH, runtime='nixspan-runtime=' + RUNTIME_VERSION, sdk_abi=ABI,
                      base=base.records, packages=repo.records,
                      executables=images, database_sha256=checksum(db),
                      public_key_sha256=checksum(KEY / 'repository.pub'))
        (prefix / 'manifest.json').write_bytes((json.dumps(report, indent=2, sort_keys=True) + '\n').encode())
        shutil.copyfile(db, prefix / 'var/lib/pacman/sync/nixspan.db')
        print('PASS repository', len(repo.records), 'packages', len(repo.owners), 'files', flush=True)
        if not trial:
            if output.parent != BUILD or not output.name.startswith('releases'):
                raise ValueError('Use a fresh build/releases* directory')
            output.mkdir()
            bundle(prefix, output / 'nixspan-windows-x64.zip', 'nixspan')
            bundle(base.path, output / 'nixspan-bootstrap-packages.zip', 'bootstrap')
            shutil.copyfile(prefix / 'manifest.json', output / 'manifest.json')
            checks = ''.join(checksum(f) + '  ' + f.name + '\n' for f in sorted(output.iterdir()))
            (output / 'SHA256SUMS').write_bytes(checks.encode())


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('prefix', type=Path)
    parser.add_argument('--output', type=Path, default=BUILD / 'releases')
    parser.add_argument('--trial', action='store_true',
                        help='Build a test tree without the optional wget and curl clients')
    parser.add_argument('--reuse', type=Path, help='Reuse unchanged, signed packages from a previous release')
    parser.add_argument('--keep-tools', action='store_true',
                        help='Reuse matching signed tool versions without their build caches')
    args = parser.parse_args()
    assemble(args.prefix, args.trial, args.output, args.reuse, args.keep_tools)
