"""Independent Windows EA writer and a long-lived Native reader."""
import ctypes as c
from pathlib import Path
import subprocess
import threading

def verify(repo,lab,check,env,flags):
    nt=c.windll.ntdll
    kernel=c.windll.kernel32
    kernel.CreateFileW.restype=c.c_void_p
    script=repo/'legacy'
    script.write_bytes(b'#!/usr/bin/env bash\necho ok\n')
    plain=repo/'ordinary'
    plain.write_bytes(b'plain text')
    def handle(path):
        h=kernel.CreateFileW(str(path),0x18,7,None,3,0,None)
        assert h!=c.c_void_p(-1).value
        return c.c_void_p(h)
    def mode(path):
        h=handle(path)
        try:
            data=c.create_string_buffer(128)
            key=bytes(4)+b'\x0cNIXSPAN.MODE\0'
            status=nt.NtQueryEaFile(h,c.create_string_buffer(16),data,128,1,key,len(key),None,1)
            if status&0xffffffff in (0xc0000052,0x80000015):
                return None
            assert status==0,status
            return data.raw[21] if data.raw[6] else None
        finally:
            assert kernel.CloseHandle(h)
    lazy=lab.name=='abc-F'
    assert mode(script) is None
    assert check('ls -l legacy').startswith(b'-rw-' if lazy else b'-rwx')
    check('chmod -x legacy')
    assert mode(script)==0 and check('ls -l legacy').startswith(b'-rw-')
    # An unrelated named EA must survive mode changes.
    h=handle(plain)
    try:
        attr=bytes(5)+bytes([5,1,0])+b'OTHER\0Z'
        assert nt.NtSetEaFile(h,c.create_string_buffer(16),attr,len(attr))==0
    finally:
        assert kernel.CloseHandle(h)
    check('chmod +x ordinary')
    assert mode(plain)==1
    check('chmod -x ordinary')
    assert mode(plain)==(0 if lazy else None)
    h=handle(plain)
    try:
        key=bytes(4)+b'\x05OTHER\0'
        out=c.create_string_buffer(128)
        assert nt.NtQueryEaFile(h,c.create_string_buffer(16),out,128,1,key,len(key),None,1)==0
        assert out.raw[14:15]==b'Z'
    finally:
        assert kernel.CloseHandle(h)
    print('explicit denials retained' if lazy else 'ordinary EA deleted, script override retained',flush=True)
    def setbit(h,bit):
        value=b'' if bit is None else bytes([bit])
        ea=bytes(5)+bytes([12,len(value),0])+b'NIXSPAN.MODE\0'+value
        assert nt.NtSetEaFile(h,c.create_string_buffer(16),ea,len(ea))==0
    h=handle(script)
    try:
        setbit(h,None)
        with subprocess.Popen([lab/'bin/fish-pool.exe','-N','-P','-c','ea-watch'],cwd=repo,
                 env=env,creationflags=flags,stdin=subprocess.PIPE,stdout=subprocess.PIPE) as p:
            timer=threading.Timer(60,p.kill)
            timer.start()
            try:
                for i in range(96):
                    if p.stdout.read(1)!=b'?':
                        raise RuntimeError((i,p.wait(timeout=5)))
                    bit=[0,1,None][i%3]
                    setbit(h,bit)
                    p.stdin.write(b'0' if bit==0 or (lazy and bit is None) else b'1')
                    p.stdin.flush()
                assert p.wait(timeout=10)==0,p.returncode
            finally:
                timer.cancel()
                timer.join()
                if p.poll() is None:
                    p.kill()
    finally:
        assert kernel.CloseHandle(h)
    script.unlink()
    plain.unlink()
    print('96 cross-process changes OK',flush=True)
