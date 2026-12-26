"""Stage the target standard library without importing any host site packages."""
from pathlib import Path
import json
import shutil
import sys

if sys.version_info[:3] != (3, 14, 11):
    sys.exit('Use the matching CPython 3.14.11 Windows host')
out = Path(sys.argv[1])
lib = out / 'lib/python3.14'
if out.exists() or out.is_symlink():
    sys.exit('Stage Python in a new directory')

shutil.copytree('Lib', lib, ignore=shutil.ignore_patterns(
    'test', 'tests', '__pycache__', '*.pyc', 'idlelib', 'tkinter', 'turtledemo',
    'site-packages', 'encodings.json', '*.exe', '*.dll', '*.pyd'))
shutil.copyfile('LICENSE', out / 'LICENSE')
# Static extensions use the SDK's x64 LLP64 ABI. Dynamic extension loading
# is unavailable. Avoid advertising Windows or Linux extension suffixes.
variables = {
    'prefix': '/usr', 'exec_prefix': '/usr', 'host_prefix': '/usr', 'host_exec_prefix': '/usr',
    'VERSION': '3.14', 'LDVERSION': '3.14', 'py_version': '3.14.11', 'MACHDEP': 'nixspan',
    'ABIFLAGS': '', 'MULTIARCH': 'x86_64-nixspan', 'SOABI': 'cpython-314-x86_64-nixspan',
    'BINDIR': '/bin', 'LIBDIR': '/usr/lib', 'LIBDEST': '/usr/lib/python3.14',
    'BINLIBDEST': '/usr/lib/python3.14', 'INCLUDEPY': '/usr/include/python3.14',
    'CONFINCLUDEPY': '/usr/include/python3.14', 'Py_ENABLE_SHARED': 0,
    'Py_DEBUG': 0, 'Py_GIL_DISABLED': 0, 'WITH_PYMALLOC': 1, 'HAVE_DLOPEN': 0,
    'SIZEOF_VOID_P': 8, 'SIZEOF_LONG': 4, 'SIZEOF_WCHAR_T': 4,
}
tag = '__nixspan_x86_64-nixspan'
(lib / ('_sysconfigdata' + tag + '.py')).write_text(
    'build_time_vars = ' + repr(variables) + '\n', newline='\n', encoding='utf-8')
(lib / ('_sysconfig_vars' + tag + '.json')).write_text(
    json.dumps(variables, sort_keys=True) + '\n', newline='\n', encoding='utf-8')
print('Staged', sum(f.is_file() for f in lib.rglob('*')), 'standard library files')
