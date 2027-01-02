"""Shared interactive Fish workload for Linux PTY and Windows ConPTY."""
import hashlib
import re
import time

OPERATIONS = ('cd dirty', 'git status', 'cd ..')
PROFILE = '/etc/fish/nixspan.fish'
THEME = '/usr/share/omf/themes/default/functions'
PROMPT = ('functions -c fish_prompt original_prompt; '
          'function fish_prompt; set -l rc $status; original_prompt; '
          'printf "NX%s:%s>" $rc (path basename $PWD); end')


def prompt_id(root):
    digest = hashlib.sha256()
    for path in (PROFILE, '/etc/fish/interactive.fish', '/usr/share/omf/init.fish',
                 THEME + '/fish_prompt.fish', THEME + '/fish_right_prompt.fish',
                 '/usr/share/omf/lib/git/git_is_repo.fish', '/usr/share/omf/lib/git/git_is_touched.fish',
                 '/usr/share/omf/lib/git/git_branch_name.fish'):
        digest.update((root / path.lstrip('/')).read_bytes())
    return 'OMF/default/' + digest.hexdigest()


def prepare(work):
    for directory in ('.config/fish/functions', '.config/omf', '.cache/omf'):
        (work / directory).mkdir(parents=True)
    (work / 'path.fish').write_bytes(b'set -gx PATH /bin\n')


def measure(work, environment, send, receive, rules, after_round=None):
    rows = {op: dict(environment, operation=op, ms=[], exit=[], correct=[]) for op in OPERATIONS}
    receive(lambda data: work.name.encode() + b'>' in data, 60)
    for index in range(-rules.WARMUP, rules.ROUNDS):
        for op in OPERATIONS:
            folder = work.name if op == 'cd ..' else 'dirty'
            marker = re.compile(rb'NX([0-9]+):' + re.escape(folder.encode()) + b'>')

            def painted(data):
                rules.require(b'Out of memory' not in data and b'malloc failed' not in data, 'OOM')
                # A line redraw can include the previous prompt before command output.
                if op == 'git status':
                    pos = data.find(b'On branch demo')
                    if pos < 0:
                        return False
                    data = data[pos:]
                match = marker.search(data)
                if not match:
                    return False
                rules.require(match[1] == b'0', f'{op} exit {match[1].decode()}')
                if folder == 'dirty':
                    rules.require(b'demo' in data and b'\xe2\xa8\xaf' in data, 'Missing dirty OMF prompt')
                if op == 'git status':
                    rules.require(b'file-1' in data, 'Incorrect git status')
                return True

            start = time.perf_counter()
            send(op)
            receive(painted, 12)
            elapsed = (time.perf_counter() - start) * 1000
            if index >= 0:
                rows[op]['ms'].append(elapsed)
                rows[op]['exit'].append(0)
                rows[op]['correct'].append(True)
        if index >= 0 and after_round is not None:
            after_round()
    send('exit 0')
    return rows
