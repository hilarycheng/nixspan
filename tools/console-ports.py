"""Stage the pinned, locally installed Windows console ports."""
from pathlib import Path
import hashlib
import os
import shutil
import sys

pins = {
    'busybox': '07bb1e5b095b00d68a695481f9240879f33c5724b40aa2308f999d54ed78f075',
    'rg': 'decdd4992f3f1b9a5ef9898f1b40ab16886d579d6516b4efd3d5eaa19364e408',
}
applets = {'diff', 'patch', 'less', 'wget', 'gzip', 'gunzip', 'unzip'}


def stage(name, folder):
    program = 'busybox' if name in applets else name
    source = shutil.which(program + '.exe')
    if not source or program not in pins:
        raise ValueError(name)
    checked_copy(Path(source), folder/(name+'.exe'), pins[program])


def checked_copy(source, dest, digest):
    data = source.read_bytes()
    if hashlib.sha256(data).hexdigest() != digest:
        raise ValueError(f'Unexpected {source} version')
    if dest.exists():
        if dest.resolve() != dest.absolute() or dest.stat().st_nlink != 1 or dest.read_bytes() != data:
            raise FileExistsError(dest)
    else:
        with dest.open('xb') as out:
            out.write(data)


if __name__ == '__main__':
    folder = Path('build/clang/ports')
    folder.mkdir(exist_ok=True)
    if folder.resolve() != folder.absolute():
        raise ValueError(folder)
    for name in sys.argv[1:] or sorted(applets | {'rg','xz'}):
        if name != 'xz':
            stage(name, folder)
            continue
        path = Path(os.environ['ProgramFiles'])/'Git/mingw64/bin'
        for file, digest in (
            ('liblzma-5.dll','45d592ee4aeff26bbd3a4d579771a8708b512b4b39f3c57eb1ba02c2535d3fc6'),
            ('xz.exe','725c898ebc131bd61197758a4fe73edddb6c97c2d46b74dfb76147c651ecca4d'),
        ):
            checked_copy(path/file, folder/file, digest)
