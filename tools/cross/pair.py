import hashlib
import sys
from pathlib import Path


def pair(exe, dll):
    if (not exe.is_file() or not dll.is_file() or exe.resolve() != exe.absolute()
            or dll.resolve() != dll.absolute() or exe.stat().st_nlink != 1
            or dll.stat().st_nlink != 1 or exe.suffix != '.exe'
            or dll != exe.with_suffix('.nx.dll') or dll.stat().st_size > 64 * 1024 * 1024):
        raise ValueError('Invalid Native tool pair')
    with dll.open('rb') as source:
        tag = b'NXTOOL01' + hashlib.file_digest(source, 'sha256').digest()
    with exe.open('ab') as dest:
        dest.write(tag)


if __name__ == '__main__':
    pair(*map(Path, sys.argv[1:]))
