"""Verify htop in a private Windows console without touching the user terminal."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

import ctypes as c
import msvcrt
import os
from pathlib import Path
import struct
import subprocess as sp
import sys
import time
from ctypes import wintypes as w

root=Path(sys.argv[1]).resolve(strict=True)
if not __debug__ or root.parent!=Path.cwd()/'build' or not root.name.startswith('pooltest-'):
    raise SystemExit('Expected isolated pooltest- installation')
if len(sys.argv)==2:
    r=sp.run([sys.executable,'-B',__file__,str(root),'console'],capture_output=True,
             creationflags=sp.CREATE_NO_WINDOW,timeout=110)
    if r.returncode:
        sys.stderr.buffer.write(r.stderr)
    sys.exit(r.returncode)

env={k:v for k,v in os.environ.items() if k.upper() in ('SYSTEMROOT','WINDIR','USERNAME','SYSTEMDRIVE','COMSPEC')}
env.update(TEMP=str(root/'tmp'), TMP=str(root/'tmp'), PATH='/bin', TERM='xterm-256color')
profile=root/'home'/env['USERNAME']/'.config/htop/htoprc'
original=profile.read_bytes() if profile.exists() else None
def pool_status():
    return sp.run([root/'bin/nxpool.exe','status'],env=env,cwd=root/'tmp',
                  capture_output=True,timeout=5).returncode
started_here=pool_status()==125
K=c.WinDLL('kernel32',use_last_error=True)
def check(ok):
    if not ok: raise c.WinError(c.get_last_error())
class Info(c.Structure):
    _fields_=[('size',w._COORD),('cursor',w._COORD),('attr',w.WORD),('window',w.SMALL_RECT),('maximum',w._COORD)]
with open('CONIN$','r+b',buffering=0) as si, open('CONOUT$','wb',buffering=0) as so:
    h=w.HANDLE(msvcrt.get_osfhandle(so.fileno()))
    info=Info()
    mode=w.DWORD()
    check(K.GetConsoleMode(h,c.byref(mode)))
    check(K.SetConsoleMode(h,mode.value|5))
    for sh,args,key in [(sh,args,key) for sh,args in [('fish',['-N','-P']),('bash',[])]
                        for key in ('q', 'Ctrl+C')]:
        ih=w.HANDLE(msvcrt.get_osfhandle(si.fileno()))
        initial=w.DWORD()
        v=w.DWORD()
        check(K.GetConsoleMode(ih,c.byref(initial)))
        cmd=f'htop -d 3 -p {os.getpid()}'
        with sp.Popen([root/'bin'/(sh+'.exe'),*args,'-c',cmd],env=env,cwd=root/'tmp',stdin=si,stdout=so,stderr=sp.PIPE) as proc:
            K.CreateFileW.restype=w.HANDLE
            screen=''
            for _ in range(180):
                if proc.poll() is not None:break
                check(K.GetConsoleMode(ih,c.byref(v)))
                if not (v.value & 2):
                    active=w.HANDLE(K.CreateFileW("CONOUT$",0x80000000,3,None,3,0,None))
                    try:
                        check(K.GetConsoleScreenBufferInfo(active,c.byref(info)))
                        n=info.size.X*info.size.Y
                        buf=c.create_unicode_buffer(n+1)
                        check(K.ReadConsoleOutputCharacterW(active,buf,n,0,c.byref(w.DWORD())))
                        screen=buf.value
                        if str(os.getpid()) in screen and 'python' in screen.lower():break
                    finally: K.CloseHandle(active)
                time.sleep(.05)
            count=w.DWORD()
            vk,scan,ch,mods=(81,16,ord('q'),0) if key=='q' else (67,46,3,8)
            data=struct.pack('<HHIHHHHI',1,0,1,1,vk,scan,ch,mods)
            check(K.WriteConsoleInputW(ih,data,1,c.byref(count)))
            try:msg=proc.communicate(timeout=4)[1]
            except sp.TimeoutExpired:
                proc.kill()
                proc.wait()
                raise
            check(K.GetConsoleMode(ih,c.byref(v)))
            print(sh,key,cmd,proc.returncode,msg,v.value,initial.value,flush=True)
            assert 'nan' not in screen.lower()
            assert str(os.getpid()) in screen and 'python' in screen.lower() and proc.returncode==0 and v.value==initial.value
            if original is None:
                original=profile.read_bytes()
                assert b'LeftCPUs' in original and b'PERCENT_MEM' in original
            assert profile.read_bytes()==original

if started_here:
    for _ in range(60):
        if pool_status()==125:
            break
        time.sleep(.1)
    else:
        raise AssertionError('Private console left a daemon running')
