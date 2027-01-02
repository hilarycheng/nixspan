"""Time visible Fish input under ConPTY with OMF, Git and the host search path."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

import argparse
import os
from pathlib import Path
import queue
import re
import subprocess
import sys
from tempfile import TemporaryDirectory
import time

sys.path.insert(0, str(Path(__file__).resolve().parent))
from git_gc import fixture
from interrupt import K, Terminal, env_for


def search_path(work, count, files):
    # Keep the installation first, then include every absolute host PATH entry.
    paths = [Path(p.strip('"')) for p in os.environ['PATH'].split(';') if p]
    extra = ['/' + p.drive[0].lower() + p.as_posix()[2:] for p in paths
             if p.is_absolute() and len(p.drive) == 2]
    assert extra
    # Include missing paths, duplicates and long names. Put a real custom
    # command at the end so trimming a long PATH cannot pass this test.
    paths = ['/bin', *extra]
    folders = [work / 'bin']
    first = f'/tmp/{work.name}/bin'
    if count > 1:
        paths.insert(1, first)
    for i in range(max(0, count - len(paths) - 1)):
        if i % 16 == 0:
            paths.append(first)
            continue
        folder = work / f'path {i} \u9999\u6e2f'
        paths.append(f'/tmp/{work.name}/' + folder.name)
        if i % 16 != 1:
            folder.mkdir()
            folders.append(folder)
    for i in range(files - 2):
        (folders[i % len(folders)] / f'other-{i:05}').touch()
    (folders[0] / 'git-\u9999\u6e2f').hardlink_to(folders[0] / 'other-00000')
    last = folders[0] if count == 1 else work / 'last'
    if count > 1:
        last.mkdir()
    (last / 'git-gc-last').write_bytes(b'#!/bin/sh\necho LAST\n')
    paths.append(f'/tmp/{work.name}/' + last.name)
    quoted = ' '.join("'" + p.replace("'", "\\'") + "'" for p in paths)
    (work / 'path.fish').write_bytes(f'set -gx PATH {quoted}\n'.encode())
    zpaths = ' '.join("'" + p.replace("'", "'\\''") + "'" for p in paths)
    (work / 'path.zsh').write_bytes(f'path=({zpaths})\n(( $#path == {len(paths)} ))\n'.encode())
    print('Shell PATH entries', len(paths), 'including', len(extra), 'host entries, files', files,
          'in', len(folders) + (count > 1), 'test directories', flush=True)


def setup(work):
    return (f'set -gx HOME /tmp/{work.name}; source /etc/fish/nixspan.fish; '
            'source $HOME/path.fish; set -g fish_autosuggestion_enabled 1; '
            'test (functions --details fish_prompt) = /usr/share/omf/themes/default/functions/fish_prompt.fish; '
            'or exit 1')


def profile(root, work):
    log = work / 'timing'
    script = """for i in 1 2
    set -l matches $PATH/git-*
    contains -- $HOME/bin/git-\u9999\u6e2f $matches; or exit 1
    contains -- $PATH[-1]/git-gc-last $matches; or exit 2
end
for i in 1 2
    complete -C 'git g' | string match 'gc*'
end
complete -C 'git checkout de'
complete -C 'git status --porc'
complete -C 'git add spa'
"""
    (work / 'rustTeam/space name.txt').touch()
    result = subprocess.run([root / 'bin/fish.exe', '-N', '-P', '-i', '--profile=/tmp/' + work.name + '/timing',
                             '-C', setup(work), '-c', script], cwd=work / 'rustTeam', env=env_for(root, work),
                            creationflags=subprocess.CREATE_NO_WINDOW, timeout=120, input=b'', capture_output=True)
    assert not result.returncode and not result.stderr, (result.stdout, result.stderr)
    assert result.stdout.count(b'gc-last') == 2, result.stdout
    assert len(re.findall(rb'(?m)^gc(?:\s|$)', result.stdout)) == 2, result.stdout
    for item in (b'demo\t', b'--porcelain\t', b'space name.txt\t'):
        assert item in result.stdout, result.stdout
    lines = log.read_text(encoding='utf-8')

    def elapsed(pattern):
        values = re.findall(r'(?m)^\s*\d+\s+(\d+) [-]*> ' + pattern, lines)
        assert len(values) == 2, values
        return [round(int(n) / 1000, 1) for n in values]

    scans = elapsed(r'set -l matches \$PATH/git-\*')
    complete = elapsed(r"complete -C 'git g'")
    print('Fish first/repeat ms, PATH scan', scans, 'complete -C', complete, flush=True)


# OMF paints a right prompt and then puts the cursor back after the typed text.
# Grey suggestions can already contain the next character. Only count cursor advances.
POSITION = re.compile(rb'\x1b\[(\d+);(\d+)H')


def cursor(term, until, timeout=12):
    end = time.perf_counter() + timeout
    data = b''
    while True:
        try:
            part = term.chunks.get(timeout=max(0, end - time.perf_counter()))
        except queue.Empty:
            break
        if not part:
            break
        data += part
        positions = POSITION.findall(data)
        if positions and until(data, *map(int, positions[-1])):
            return tuple(map(int, positions[-1]))
    raise AssertionError(data[-450:])


def typing(term, row, column, interval):
    sent, delays = [], []
    for key in b'git gc':
        sent.append(time.perf_counter())
        term.write(bytes([key]))
        # Keep typing on schedule even if the screen has fallen behind.
        deadline = sent[-1] + (interval if key != ord('c') else 3)
        while len(delays) < len(sent) and time.perf_counter() < deadline:
            try:
                data = term.chunks.get(timeout=max(0, deadline - time.perf_counter()))
            except queue.Empty:
                break
            now = time.perf_counter()
            assert data
            for y, x in POSITION.findall(data):
                count = int(x) - column
                if int(y) == row and len(delays) < count <= len(sent):
                    delays.extend(1000 * (now - t) for t in sent[len(delays):count])
        if key != ord('c'):
            time.sleep(max(0, deadline - time.perf_counter()))
    assert len(delays) == len(sent), delays
    term.write(b'\x15')  # Ctrl+U, never execute the command.
    cursor(term, lambda data, y, x: (y, x) == (row, column))
    return delays


def exercise(root, work, count, files, smoke=False):
    for folder in ('.config/fish/functions', '.config/omf', '.cache/omf', 'bin'):
        (work / folder).mkdir(parents=True)
    search_path(work, count, files)
    repo = work / 'rustTeam'
    fixture(root, repo, 3 if smoke else 424)
    cmd = [root / 'bin/fish.exe', '-N', '-P', '-i', '-C', setup(work) + '; echo READY-$fish_pid']
    term = Terminal(root, repo, 'fish', command=cmd, ready=rb'READY-\d+')
    with term.stack:
        row, column = cursor(term, lambda data, y, x: b'demo' in data and x > 1)
        for interval in (.08, .08, .04, .12):
            typing(term, row, column, interval)
        assert not list((repo / '.git/objects/pack').glob('*.pack'))
        term.send('functions -q __fish_git_needs_command; echo BEFORE-TAB-$status')
        term.until(rb'BEFORE-TAB-1')
        term.until(rb'on demo')
        term.write(b'git statu\t\r')
        term.until(rb'On branch demo')
        term.until(rb'on demo')
        term.send('functions -q __fish_git_needs_command; echo AFTER-TAB-$status')
        term.until(rb'AFTER-TAB-0')
        term.until(rb'on demo')
        # Accept a real suggestion from the private session history.
        term.send('echo NX-history-$fish_pid')
        term.until(rb'NX-history-\d+')
        term.until(rb'on demo')
        term.write(b'echo NX-')
        term.until(rb'history-\$fish_pid')
        term.write(b'\x1b[C\r')
        term.until(rb'NX-history-\d+')
        term.until(rb'on demo')
        term.send('exit 0')
        assert K.WaitForSingleObject(term.process, 8000) == 0
    if not smoke:
        profile(root, work)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('root', type=Path)
    parser.add_argument('--smoke', action='store_true')
    parser.add_argument('--paths', type=int, default=300, help='Target PATH length. Use 1 for one test directory.')
    parser.add_argument('--files', type=int, default=15000)
    args = parser.parse_args()
    if args.paths < 1:
        parser.error('--paths needs at least one directory')
    if args.files < 3:
        parser.error('--files needs at least three entries')
    prefix = args.root.resolve(strict=True)
    if not __debug__ or prefix.parent != Path.cwd() / 'build' or not prefix.name.startswith('pooltest-'):
        sys.exit('Use a disposable test prefix')
    with TemporaryDirectory(dir=prefix / 'tmp', prefix='input-') as directory:
        if args.smoke:
            args.paths, args.files = 1, 32
        exercise(prefix, Path(directory), args.paths, args.files, args.smoke)
