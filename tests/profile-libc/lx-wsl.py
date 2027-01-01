"""Run only in the Windows VM, using an isolated DrvFs metadata mount."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

import subprocess

def wsl(repo,cmd):
    script="""set -eu
m=$(mktemp -d)
trap 'cd /; umount "$m" || true; rmdir "$m"' EXIT
mount -t drvfs C: "$m" -o metadata
cd "$m/$1"
"""+cmd
    p=subprocess.run(['wsl','-d','NxBench','-u','root','--exec','unshare','-m','--propagation','private','sh','-s','--',repo.resolve().as_posix()[3:]],input=script.encode(),capture_output=True,timeout=60)
    assert p.returncode==0,p.stderr.replace(b'\0',b'')
    return p.stdout.strip()

def verify(repo,check):
    # Check WSL-created permissions and preservation of uid/gid across chmod.
    assert wsl(repo,'touch interop; chown 1234:2345 interop; chmod 0751 interop; stat -c %a:%u:%g interop')==b'751:1234:2345'
    def expect(mode):
        line=check('ls -l interop')
        assert line.startswith(mode),line
    expect(b'-rwxr-x--x')
    check('chmod -x interop')
    expect(b'-rw-r-----')
    assert wsl(repo,'stat -c %a:%u:%g interop')==b'640:1234:2345'
    check('chmod u+x interop')
    expect(b'-rwxr-----')
    assert wsl(repo,'stat -c %a:%u:%g interop; chmod 0644 interop')==b'740:1234:2345'
    expect(b'-rw-r--r--')
    (repo/'winfile').write_bytes(b'plain')
    check('chmod 0755 winfile')
    assert wsl(repo,'stat -c %a winfile')==b'755'
    print('WSL2 DrvFs modes and ownership OK',flush=True)


def execute(repo,run):
    import ctypes as c
    # The preceding Native chmod +x must allow DrvFs execution.
    assert wsl(repo,'./legacy; chmod 0644 legacy')==b'script-ok'
    run('./legacy',False)
    wsl(repo,'chmod 0755 legacy')
    assert run('./legacy')==b'script-ok\n'
    run('chmod -x legacy')
    wsl(repo,'test ! -x legacy; rc=0; ./legacy 2>/dev/null || rc=$?; test "$rc" = 126')
    print('WSL2 execution in both directions OK',flush=True)

    # An older explicit denial must still block legacy fallback until chmod.
    path=repo/'oldmode'
    path.write_bytes(b'#!/bin/sh\necho script-ok\n')
    kernel=c.windll.kernel32
    kernel.CreateFileW.restype=c.c_void_p
    h=c.c_void_p(kernel.CreateFileW(str(path),0x18,7,None,3,0,None))
    assert h.value!=c.c_void_p(-1).value
    try:
        ea=bytes(5)+bytes([12,1,0])+b'NIXSPAN.MODE\0\0'
        status=c.windll.ntdll.NtSetEaFile(h,c.create_string_buffer(16),ea,len(ea))
        assert status==0,status
    finally:
        assert kernel.CloseHandle(h)
    run('./oldmode',False)
    run('chmod +x oldmode')
    assert run('./oldmode')==b'script-ok\n'
