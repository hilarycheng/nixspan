"""Audit the exact Windows binaries selected for the offline package store."""
import os
from pathlib import Path
import re
import subprocess

SYSTEM = frozenset("""
    advapi32 bcrypt bcryptprimitives combase comdlg32 crypt32 dbghelp gdi32 iphlpapi kernel32
    msvcrt ncrypt netapi32 normaliz ntdll ole32 oleaut32 psapi rpcrt4 secur32 shell32 shlwapi
    user32 userenv ucrtbase version winmm wldap32 ws2_32
""".split())
SHELLS = {'bin/fish.exe', 'bin/bash.exe', 'bin/nxpool.exe'}


def audit(*stores):
    files = {}
    for store in stores:
        for path, source in store.images.items():
            if path in files:
                raise ValueError('Duplicate executable ' + path)
            files[path] = source
    llvm = Path(os.environ.get('NIXSPAN_LLVM_HOST', 'build/llvm-host')) / 'clang64/bin/llvm-readobj.exe'
    report = {}
    targets = sorted(files)
    for start in range(0, len(targets), 20):
        group = targets[start:start + 20]
        output = subprocess.check_output([llvm, '--coff-imports', '--file-headers',
                                          *(files[t] for t in group)]).decode()
        records = re.split(r'(?m)^File: ', output)[1:]
        for target, info in zip(group, records, strict=True):
            if 'Machine: IMAGE_FILE_MACHINE_AMD64 ' not in info:
                raise ValueError('Expected Windows x64 image at ' + target)
            imports = set(re.findall(r'(?m)^\s+name: (\S+)\s*$', info.lower()))
            if not imports:
                raise ValueError('Missing DLL imports for ' + target)
            native = 'Subsystem: IMAGE_SUBSYSTEM_NATIVE ' in info
            if target.startswith('bin/') and target not in SHELLS:
                if not native or imports != {'ntdll.dll'}:
                    raise ValueError((target, 'Expected only ntdll.dll', sorted(imports)))
                if target.endswith('.exe') and target not in ('bin/nxworker.exe', 'bin/bash-native.exe'):
                    if target[:-4] + '.nx.dll' not in files:
                        raise ValueError('Missing Native module for ' + target)
            for name in imports:
                if not name.endswith('.dll') or '/' in name or '\\' in name:
                    raise ValueError((target, name))
                if name[:-4] in SYSTEM or name.startswith('api-ms-win-'):
                    continue
                if name.startswith(('msys-', 'cygwin', 'libgcc', 'libwinpthread', 'msvcp', 'vcruntime')):
                    raise ValueError((target, 'Unwanted runtime', name))
                sibling = target.rsplit('/', 1)[0] + '/' + name
                if sibling not in files:
                    raise ValueError((target, 'Unpackaged DLL', name))
            report[target] = sorted(imports)
    print('PASS audited', len(report), 'x64 images and DLL dependencies', flush=True)
    return report
