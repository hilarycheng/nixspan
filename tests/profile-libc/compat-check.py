"""Independent Windows EA writer and a long-lived Native reader."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

import ctypes as c
import mmap
from pathlib import Path
import subprocess
import threading

def verify(repo,lab,check,env,flags):
    lx=lab.name in ('abc-H','abc-I','abc-J','abc-K','abc-L','abc-M')
    keyname=b'$LXMOD' if lx else b'NIXSPAN.MODE'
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
            key=bytes(4)+bytes([len(keyname)])+keyname+b'\0'
            status=nt.NtQueryEaFile(h,c.create_string_buffer(16),data,128,1,key,len(key),None,1)
            if status&0xffffffff in (0xc0000052,0x80000015):
                return None
            assert status==0,status
            if lx and data.raw[6]:
                assert data.raw[6:8]==b'\x04\x00'
                return int(bool(int.from_bytes(data.raw[15:19],'little')&0o100))
            return data.raw[21] if data.raw[6] else None
        finally:
            assert kernel.CloseHandle(h)
    lazy=lx or lab.name in ('abc-F','abc-G')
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
        if lx and bit is not None:
            value=(0o100755 if bit else 0o100644).to_bytes(4,'little')
        ea=bytes(5)+bytes([len(keyname),len(value),0])+keyname+b'\0'+value
        assert nt.NtSetEaFile(h,c.create_string_buffer(16),ea,len(ea))==0
    if lab.name=='abc-G':
        # Keep a view across independent shells and inspect publication and invalidation.
        h=handle(script)
        try:
            setbit(h,None)
        finally:
            assert kernel.CloseHandle(h)
        name=r'Local\nixspan-bench-ea-g1'
        with mmap.mmap(-1,4096,tagname=name) as page:
            assert not any(page[:])
            check('ls -l legacy')
            assert any(page[8:])
            for i in range(8):
                check('chmod '+('+' if i%2==0 else '-')+'x legacy')
                assert int.from_bytes(page[:8],'little')==i+1
                assert check('ls -l legacy').startswith(b'-rw-' if i%2 else b'-rwx')
        kernel.OpenFileMappingW.restype=c.c_void_p
        leaked=kernel.OpenFileMappingW(4,0,name)
        if leaked:
            kernel.CloseHandle(c.c_void_p(leaked))
            raise AssertionError('mapping survived last client')
        print('shared publication, 8 epoch changes and section teardown OK',flush=True)
    h=handle(script)
    try:
        setbit(h,None)
        with subprocess.Popen([lab/'bin/fish.exe','-N','-P','-c','ea-watch'],cwd=repo,
                 env=env,creationflags=flags,stdin=subprocess.PIPE,stdout=subprocess.PIPE) as p:
            timer=threading.Timer(60,p.kill)
            timer.start()
            try:
                for i in range(96):
                    if p.stdout.read(1)!=b'?':
                        raise RuntimeError((i,p.wait(timeout=5)))
                    bit=[1,0,1,None,0,None][i%6] if lx or lab.name=='abc-G' else [0,1,None][i%3]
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


def idle(lab,env,flags):
    """Measure Fish after each prompt, with no external command running."""
    import time
    setup=('set -gx OMF_PATH /usr/share/omf; set -gx OMF_CONFIG /home/.config/omf; '
           'set -g fish_function_path /home/.config/fish/functions /usr/share/fish/functions; '
           'source $OMF_PATH/init.fish')
    cmd=('for i in '+' '.join(map(str,range(109)))+
         '; ls -la; fish_prompt; fish_right_prompt; echo READY; read -l ack; end')
    args=[lab/'bin/fish.exe','-N','-P','-i','-C',setup,'-c',cmd]
    samples=[]
    kernel=c.windll.kernel32
    kernel.OpenFileMappingW.restype=c.c_void_p
    name=r'Local\nixspan-bench-ea-g1'
    with subprocess.Popen(args,cwd=lab/'home/case-io/repo',env=env,creationflags=flags,
                          stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.PIPE) as p:
        timer=threading.Timer(90,p.kill)
        timer.start()
        try:
            for line in p.stdout:
                if b'READY' in line:
                    time.sleep(.08)
                    n=c.c_ulong()
                    assert kernel.GetProcessHandleCount(c.c_void_p(int(p._handle)),c.byref(n))
                    samples.append(n.value)
                    if lab.name=='abc-G':
                        view=kernel.OpenFileMappingW(4,0,name)
                        assert view and kernel.CloseHandle(c.c_void_p(view))
                    p.stdin.write(b'ok\n')
                    p.stdin.flush()
            assert not p.wait(timeout=10) and not p.stderr.read()
        finally:
            timer.cancel()
            timer.join()
            if p.poll() is None:
                p.kill()
    print('idle Fish handles',samples,flush=True)
    assert len(samples)==109 and len(set(samples[10:]))==1
