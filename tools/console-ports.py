"""Stage the pinned, locally installed Windows console ports."""
from pathlib import Path
import hashlib
import shutil
import sys

pins = {
    'busybox': '07bb1e5b095b00d68a695481f9240879f33c5724b40aa2308f999d54ed78f075',
    'rg': 'decdd4992f3f1b9a5ef9898f1b40ab16886d579d6516b4efd3d5eaa19364e408',
}
applets = {'diff', 'patch', 'less', 'wget'}


def stage(name, folder):
    program = 'busybox' if name in applets else name
    source = shutil.which(program + '.exe')
    if not source or program not in pins:
        raise ValueError(name)
    data = Path(source).read_bytes()
    if hashlib.sha256(data).hexdigest() != pins[program]:
        raise ValueError(f'Unexpected {program} version')
    dest = folder / (name+'.exe')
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
    for name in sys.argv[1:] or sorted(applets | {'rg'}):
        stage(name, folder)
