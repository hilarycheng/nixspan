#!/usr/bin/env python3
"""Start a packaged shell in a new Windows test directory over an existing SSH connection command."""
import os
from pathlib import Path
import re
import secrets
import sys


def command(root, session):
    # SSH passes a single string to the Windows account's cmd.exe. Accept
    # only simple local drive paths, even inside quotes. No cmd expansion.
    if (len(root) > 150 or not re.fullmatch(r'/[a-z](?:/[A-Za-z0-9_][A-Za-z0-9_. -]*)+', root)
            or any(p.endswith((' ', '.')) for p in root.split('/'))):
        raise ValueError('Use a simple drive path like /c/Users/test/build-root')
    if session not in ('fish', 'fish-git', 'bash', 'bash-fd', 'bash-clients'):
        raise ValueError('Expected fish, fish-git, bash, bash-fd or bash-clients')
    drive = root[1] + ':' + root[2:].replace('/', '\\')
    slot = 'ns-pty-' + secrets.token_hex(12)
    # Make the top directory separately. A collision must stop the launch.
    steps = [f'cd /d "{drive}"', f'mkdir {slot}', f'cd /d {slot}']
    if session.startswith('bash'):
        if session == 'bash-fd':
            steps.append(r'copy /b ..\build\clang\native\fd-test.exe fd-test.exe >nul')
        if session == 'bash-clients':
            steps.append(r'..\build\clang\bash-clients\bash.exe -i'
                         ' & if errorlevel 37 if not errorlevel 38 echo NS_EXIT_37')
        else:
            steps.append(r'..\build\clang\bash\bash.exe -i')
    else:
        home = f'{root}/{slot}/home'
        git = '1' if session == 'fish-git' else ''
        # Keep the synthetic Git commit inside this fixture even if the
        # account has Git directory overrides in its environment.
        for name in ('DIR', 'WORK_TREE', 'COMMON_DIR', 'INDEX_FILE', 'OBJECT_DIRECTORY',
                     'ALTERNATE_OBJECT_DIRECTORIES', 'TEMPLATE_DIR', 'CONFIG', 'CONFIG_PARAMETERS'):
            steps.append(f'set "GIT_{name}="')
        steps += [
            'mkdir "\u9999\u6e2f git"', r'mkdir home\.config\fish',
            r'>home\.config\fish\config.fish echo set -g __ns_unwanted_startup yes',
            'cd /d "\u9999\u6e2f git"',
            f'set "HOME={home}"', f'set "XDG_CONFIG_HOME={home}/.config"',
            f'set "XDG_DATA_HOME={home}/.local/share"', 'set "TERM=xterm-256color"',
            'set "LANG=C"', 'set "NIXSPAN_STYLE=ignored"', f'set "NIXSPAN_GIT_PROMPT={git}"',
            'set "GIT_CONFIG_COUNT=0"', 'set "GIT_CONFIG_NOSYSTEM=1"', 'set "GIT_CONFIG_GLOBAL=NUL"',
            'set "GIT_TERMINAL_PROMPT=0"', f'set "GIT_CEILING_DIRECTORIES={drive}\\{slot}"',
            r'..\..\build\clang\fish.exe -N -P -i -C '
            '"source (path dirname (status fish-path))/share/nixspan/session.fish"'
            # Windows OpenSSH can report zero for nonzero PTY exits.
            ' & if errorlevel 37 if not errorlevel 38 echo NS_EXIT_37',
        ]
    # A blank before && can become part of a SET value through OpenSSH.
    return ''.join(s + ('&& ' if s.startswith('set ') else ' && ') for s in steps[:-1]) + steps[-1]


if __name__ == '__main__':
    connect = Path(os.environ['NIXSPAN_TEST_CONNECT'])
    if not connect.is_absolute() or not connect.is_file() or len(sys.argv) != 1:
        sys.exit('Set NIXSPAN_TEST_CONNECT to the absolute path of an SSH wrapper')
    line = command(os.environ['NIXSPAN_TEST_ROOT'], os.getenv('NIXSPAN_TEST_SESSION', 'fish'))
    os.execv(connect, [str(connect), '-t', line])
