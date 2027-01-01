"""Compare class 70 EffectiveAccess and metadata/data opens on x64 Windows."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

import ctypes as c
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

kernel=c.windll.kernel32
nt=c.windll.ntdll
kernel.CreateFileW.restype=c.c_void_p
buffer=c.create_string_buffer


def probe(path,label):
    name='\\??\\'+str(path)
    data=c.create_unicode_buffer(name)
    size=len(name.encode('utf-16le'))
    string=buffer(struct.pack('<HH4xQ',size,size+2,c.addressof(data)))
    oa=buffer(struct.pack('<I4xQQI4xQQ',48,0,c.addressof(string),0x1040,0,0))
    io=buffer(16)
    info=buffer(96)
    status=nt.NtQueryInformationByName(oa,io,info,len(info),70)
    assert status==0 and struct.unpack_from('<Q',io,8)[0]==96,hex(status&0xffffffff)
    mask,=struct.unpack_from('<I',info,68)
    results=[]
    for rights in (0x100080,0x100081,0x100082):
        h=c.c_void_p()
        result=nt.NtCreateFile(c.byref(h),rights,oa,io,None,128,7,1,32,None,0)
        if result==0:
            kernel.CloseHandle(h)
        results.append(hex(result&0xffffffff))
    print(label,hex(mask),*results)


if __name__=='__main__':
    print(sys.getwindowsversion())
    print('case EffectiveAccess F_OK R_OK W_OK')
    with tempfile.TemporaryDirectory(dir='build') as tmp:
        path=Path(tmp).resolve()/'probe'
        path.write_bytes(b'plain')
        probe(path,'normal')
        h=c.c_void_p(kernel.CreateFileW(str(path),0x80000000,0,None,3,0,None))
        assert h.value!=c.c_void_p(-1).value
        try:
            probe(path,'exclusive')
        finally:
            kernel.CloseHandle(h)
        for bits in ['RD,WD','RA','S']:
            try:
                subprocess.run(['icacls',str(path),'/deny',f'*S-1-1-0:({bits})'],capture_output=True,check=True)
                probe(path,bits)
            finally:
                subprocess.run(['icacls',str(path),'/reset'],capture_output=True,check=True)
