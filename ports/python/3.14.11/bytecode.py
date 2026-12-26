"""Generate relocatable, source-checked caches with the matching host compiler."""
from pathlib import Path
import py_compile
import sys

if sys.version_info[:3] != (3, 14, 11) or sys.flags.optimize:
    sys.exit('Use the unoptimized CPython 3.14.11 host')
lib = Path(sys.argv[1]) / 'lib/python3.14'
if not (lib / 'os.py').is_file():
    sys.exit('Missing staged standard library')
# CPython uses this directory to locate exec_prefix, even in static builds.
modules = lib / 'lib-dynload'
modules.mkdir(exist_ok=True)
(modules / 'README').write_bytes(
    b'Nixspan x64 builds its extension modules into the interpreter.\n'
    b'This build does not load dynamic extension modules.\n')
sources = sorted(lib.rglob('*.py'))
for source in sources:
    py_compile.compile(str(source), dfile='/usr/lib/python3.14/' + source.relative_to(lib).as_posix(),
                       doraise=True, invalidation_mode=py_compile.PycInvalidationMode.CHECKED_HASH)
print('Compiled', len(sources), 'checked standard library caches')
