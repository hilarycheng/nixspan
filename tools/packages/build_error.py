"""Read a failed MINI recipe log locally. Send one bounded diagnostic."""
from collections import deque
import json
import re
import sys

FRAME = re.compile(r'File "([^"]+)", line (\d+)')
ERROR = re.compile(r'\b(?:fatal error|error|failed|fatal)\b(?: [A-Z]+\d+)?:|\w*Error:|: (?:not found|No such file)', re.I)
PROJECT = re.compile(r'(?:^|/)((?:src|include|tools|tests|ports)/[^:]+)')


def diagnostic(lines, code):
    frames = deque(maxlen=3)
    cause = ''
    exception = ''
    fallback = ''
    for line in lines:
        line = ' '.join(line.split())
        if not line:
            continue
        if line.startswith('Traceback ('):
            frames.clear()
            exception = ''
        match = FRAME.search(line)
        if match:
            path, number = match.groups()
            source = PROJECT.search(path.replace('\\', '/'))
            if source:
                frames.append(f'{source[1]}:{number}')
            continue
        if 'CalledProcessError:' in line:
            # The subprocess command can include compiler flags or a complete script.
            continue
        if frames and re.match(r'^[\w.]+(?:Error|Exception)\b', line):
            exception = line[:150]
        if not cause and ERROR.search(line) and 'warning:' not in line.lower():
            cause = line[:150]
        if 'failed' in line.lower() or 'missing' in line.lower():
            fallback = line[:140]
    detail = exception or cause or fallback
    if not detail and frames:
        detail = 'Python build failed'
    trace = ' > '.join(frames)
    return ' '.join(filter(None, (f'exit {code}', trace[:150], detail)))


if __name__ == '__main__':
    name, code = sys.argv[1:]
    lines = (line.decode(errors='replace') for line in sys.stdin.buffer)
    print('NX-ACCEPT ' + json.dumps(['FAILED', name, diagnostic(lines, code)]), flush=True)
