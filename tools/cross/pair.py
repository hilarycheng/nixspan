import hashlib
import re
import sys
import tempfile
from pathlib import Path

LIMIT = 64 * 1024 * 1024
MAGIC = b'NXTOOL02'
SIZE = len(MAGIC) + 32


def check(exe, dll):
    if (not exe.is_file() or not dll.is_file() or exe.resolve() != exe.absolute()
            or dll.resolve() != dll.absolute() or exe.stat().st_nlink != 1
            or dll.stat().st_nlink != 1 or exe.suffix != '.exe'
            or dll != exe.with_suffix('.nx.dll') or not 0 < dll.stat().st_size <= LIMIT):
        raise ValueError('Invalid Native tool pair')


def pair(exe, dll):
    check(exe, dll)
    if dll.stat().st_size > LIMIT - SIZE:
        raise ValueError('Module too large')
    with dll.open('rb') as source:
        tag = MAGIC + hashlib.file_digest(source, 'sha256').digest()
    for path in (dll, exe):
        with path.open('ab') as dest:
            dest.write(tag)


def verify(exe, dll):
    check(exe, dll)
    with exe.open('rb') as image, dll.open('rb') as module:
        image.seek(-SIZE, 2)
        tag = image.read(SIZE)
        remaining = module.seek(-SIZE, 2)
        if remaining <= 0 or tag != module.read(SIZE) or not tag.startswith(MAGIC):
            raise ValueError('Mismatched Native tool pair')
        module.seek(0)
        digest = hashlib.sha256()
        while remaining:
            block = module.read(min(remaining, 65536))
            if not block:
                raise ValueError('Truncated Native module')
            digest.update(block)
            remaining -= len(block)
        if tag != MAGIC + digest.digest():
            raise ValueError('Invalid Native module digest')


def install_stub(stub, exe, dll):
    if (not re.fullmatch(r'[a-zA-Z0-9_-]{1,64}\.exe', exe.name)
            or stub == exe or not stub.is_file() or stub.stat().st_nlink != 1
            or stub.resolve() != stub.absolute() or exe.resolve() != exe.absolute()
            or (exe.exists() and (not exe.is_file() or exe.stat().st_nlink != 1))
            or dll != exe.with_suffix('.nx.dll') or dll.resolve() != dll.absolute()
            or not dll.is_file() or dll.stat().st_nlink != 1):
        raise ValueError('Invalid Native stub destination')
    with tempfile.TemporaryDirectory(dir=exe.parent) as folder:
        image = Path(folder) / exe.name
        image.write_bytes(stub.read_bytes())
        image.replace(exe)
    pair(exe, dll)
    verify(exe, dll)


if __name__ == '__main__':
    if sys.argv[1:2] == ['--verify']:
        verify(*map(Path, sys.argv[2:]))
    elif sys.argv[1:2] == ['--stub']:
        install_stub(*map(Path, sys.argv[2:]))
    else:
        pair(*map(Path, sys.argv[1:]))
