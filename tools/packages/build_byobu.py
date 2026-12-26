"""Stage the upstream tmux frontend and its Nixspan launcher on Windows."""
from pathlib import Path

VERSION = '7.25'
DIGEST = 'a49293e5a69bd9655fd9446bd66577d631fd56ae1a3c5e884904b91ad0979045'
PORT = Path('ports/byobu') / VERSION
# Do not install automatic login hooks, desktop entries or system cleanup tools.
COMMANDS = frozenset('''byobu byobu-shell byobu-select-session byobu-janitor
    byobu-status byobu-status-tmux byobu-status-detail byobu-config
    byobu-ctrl-a byobu-keybindings byobu-layout byobu-select-profile
    byobu-reconnect-sockets byobu-ugraph byobu-ulevel'''.split())


def selected(name):
    if name.endswith('/Makefile.am'):
        return False
    if name.startswith('usr/share/man/man1/') and name.endswith('.1'):
        return Path(name).stem in COMMANDS or Path(name).stem == 'byobu-tmux'
    if name.startswith('usr/bin/'):
        return name[8:].removesuffix('.in') in COMMANDS
    if name.startswith(('usr/lib/byobu/', 'usr/share/byobu/keybindings/',
                        'usr/share/byobu/profiles/', 'usr/share/byobu/status/',
                        'usr/share/byobu/windows/')):
        return True
    return name in ('COPYING', 'etc/byobu/backend', 'etc/byobu/socketdir',
                    'usr/share/doc/byobu/help.tmux.txt')


def build_byobu(work, extract):
    source = work / 'byobu-src'
    extract(Path(f'build/win-tools-src/byobu_{VERSION}.orig.tar.gz'), DIGEST, source, selected)
    files = {}
    for file in source.rglob('*'):
        if not file.is_file():
            continue
        name = file.relative_to(source).as_posix()
        if name.endswith('.in'):
            name = name[:-3]
            # Only the substitutions from the upstream configure templates.
            target = work / 'byobu-configured' / name
            target.parent.mkdir(parents=True, exist_ok=True)
            data = file.read_bytes().replace(b'@prefix@', b'/usr').replace(b'@VERSION@', VERSION.encode())
            target.write_bytes(data)
            file = target
        if name == 'COPYING':
            name = 'usr/share/licenses/byobu/COPYING'
        elif name == 'usr/lib/byobu/include/config.py':
            name = 'usr/libexec/byobu/config.py'
        elif name == 'usr/bin/byobu':
            name = 'usr/libexec/byobu/byobu'
        elif name.startswith('usr/bin/'):
            name = name[4:]
        if name in files:
            raise ValueError(name)
        files[name] = file
    files['bin/byobu'] = files['bin/byobu-tmux'] = PORT / 'byobu'
    files['usr/share/byobu/profiles/nixspan'] = PORT / 'nixspan.tmux'
    files['usr/lib/byobu/include/config.py'] = PORT / 'config.py'
    for key in ('usr/libexec/byobu/byobu', 'usr/libexec/byobu/config.py', 'usr/lib/byobu/include/common',
                'usr/share/byobu/profiles/tmuxrc', 'usr/share/licenses/byobu/COPYING',
                *('bin/' + name for name in COMMANDS)):
        if key not in files:
            raise ValueError('Missing Byobu component ' + key)
    return files
