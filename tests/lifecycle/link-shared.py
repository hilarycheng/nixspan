if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

from pathlib import Path
import ctypes
import sys

root = Path(__file__).resolve().parents[2]
if not __debug__ or ctypes.windll.shell32.IsUserAnAdmin() or Path.cwd() != root:
    raise SystemExit('Use an ordinary Windows account in the repository root')


def checked(p):
    if not p.is_relative_to(root/'build') or p.resolve(strict=True) != p or (
            p.is_file() and p.stat().st_nlink != 1):
        raise ValueError(p)
    return p


lab, warm = [checked(root/p) for p in sys.argv[1:]]
for folder, prefix in ((lab, 'shared.'), (warm, 'warm.')):
    if folder.parent != root/'build' or not folder.name.startswith(prefix):
        raise ValueError(folder)
sdk = checked(lab/'sysroot/lib')
work = checked(warm/'work')
lib = checked(warm/'lib')
release = checked(warm/'release')
base = checked(work/'obj')
objects = sorted(base.rglob('*.obj'))
replace = {base/name for name in ('common-exit.obj', 'git.obj', 'common-main.obj')}
if not replace.issubset(objects):
    raise ValueError('Missing upstream Git objects')
units = [release/o.name if o in replace else o for o in objects]
files = [*units, work/'local.obj', work/'zlib.lib', sdk/'crt0.obj', lib/'posix.lib',
         sdk/'libc.lib', lib/'ntdll.lib', lib/'jump.lib', lib/'support.lib']
with (checked(lab/'obj')/'git.rsp').open('x', encoding='utf8') as stream:
    for f in files:
        print(f'"{checked(f)}"', file=stream)
