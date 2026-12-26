"""Run CPython's own build-time generators with the matching host Python."""
from pathlib import Path
import re
import runpy
import sys

if sys.version_info[:3] != (3, 14, 11):
    sys.exit('Use the matching CPython 3.14.11 Windows host')
make = Path('Makefile.pre.in').read_text(encoding='utf-8')
freeze = runpy.run_path('Programs/_freeze_module.py')
for name, src, dest in re.findall(
        r'^\s+\$\(FREEZE_MODULE(?:_BOOTSTRAP)?\) (\S+) \$\(srcdir\)/(\S+) (\S+)$', make, re.M):
    freeze['write_frozen'](dest, src, name, freeze['compile_and_marshal'](name, Path(src).read_bytes()))
assert Path('Python/frozen_modules/getpath.h').exists()
assert Path('Python/frozen_modules/importlib._bootstrap.h').exists()

selected = set('''array _asyncio _bisect _csv _heapq _json _lsprof _pickle _queue
_random _struct _zoneinfo math cmath _statistics binascii _codecs_cn _codecs_hk
_codecs_iso2022 _codecs_jp _codecs_kr _codecs_tw _multibytecodec unicodedata _posixsubprocess
fcntl grp select _socket _sha2 _sha1 _sha3 _md5 _blake2 _hmac zlib _bz2 pyexpat _elementtree
_decimal termios _ssl _hashlib mmap _curses _sqlite3'''.split())
modules = ['*static*']
objects = []
for var in ('MODULE_OBJS', 'POBJS', 'PEGEN_OBJS', 'TOKENIZER_OBJS', 'PARSER_OBJS',
            'PYTHON_OBJS', 'OBJECT_OBJS', 'LIBRARY_OBJS_OMIT_FROZEN', 'LIBRARY_OBJS',
            'LIBHACL_BLAKE2_OBJS', 'LIBHACL_HMAC_OBJS', 'LIBMPDEC_OBJS', 'LIBEXPAT_OBJS'):
    line = re.search(r'^' + var + r'\s*=([^\n]*)', make.replace('\\\n', ' '), re.M)[1]
    objects.extend(item for item in line.split() if item.endswith('.o') and '$' not in item)
objects.extend(['Python/dynload_stub.o', 'Programs/python.o'])
objects.extend('Modules/_hacl/Hacl_Hash_' + kind + '.o' for kind in ('MD5', 'SHA1', 'SHA2', 'SHA3'))
for file in ('Setup.bootstrap.in', 'Setup.stdlib.in'):
    for line in Path('Modules', file).read_text().splitlines():
        spec = re.sub(r'^@MODULE_\w+_TRUE@', '', line).strip()
        if not spec or spec.startswith(('#', '*', '@')):
            continue
        fields = spec.split()
        if file == 'Setup.stdlib.in' and fields[0] not in selected:
            continue
        modules.append(spec)
        objects.extend('Modules/' + f[:-2] + '.o' for f in fields[1:] if f.endswith('.c'))
# Use the upstream newt binding in the native built-in table. No runtime
# library search path or dynamic loader is needed.
modules.append('_snack snack.c')
objects.append('snack.o')
Path('Modules/Setup.nixspan').write_text('\n'.join(modules) + '\n', newline='\n')
Path('nx.mk').write_text('OBJECTS := ' + ' '.join(dict.fromkeys(objects)) + '\n', newline='\n')
print('Builtins', len(modules) - 1, 'objects', len(set(objects)), flush=True)
