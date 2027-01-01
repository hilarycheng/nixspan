"""Exercise utilities in a private Nixspan installation."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

import atexit
import ctypes as c
import os
from pathlib import Path
import subprocess as sp
import sys
import tempfile
import time

root = Path(sys.argv[1]).resolve(strict=True)
if not __debug__ or root.parent != Path.cwd()/'build' or not root.name.startswith('pooltest-'):
    raise SystemExit('Use an isolated pooltest- installation under build with assertions enabled')
phase = int(sys.argv[2])
if phase not in range(1, 7):
    raise SystemExit('Expected phase 1 through 6')
scratch = tempfile.TemporaryDirectory(dir=root/'tmp')
atexit.register(scratch.cleanup)
cwd = Path(scratch.name)
env = {k: v for k, v in os.environ.items() if k.upper() in
       ('SYSTEMROOT', 'WINDIR', 'SYSTEMDRIVE', 'USERNAME', 'COMSPEC')}
env.update(PATH='/bin', TERM='xterm-256color', TMP=str(cwd), TEMP=str(cwd))
options = dict(cwd=cwd, env=env, creationflags=sp.CREATE_NO_WINDOW)
fish = [root/'bin/fish.exe', '-N', '-P', '-c']


def security_descriptor(path):
    # Read only the disposable fixture's owner, group and discretionary ACL.
    get = c.WinDLL('advapi32', use_last_error=True).GetFileSecurityW
    size = c.c_ulong()
    if get(str(path), 7, None, 0, c.byref(size)) or c.get_last_error() != 122 or not size.value:
        raise c.WinError(c.get_last_error())
    buf = c.create_string_buffer(size.value)
    if not get(str(path), 7, buf, len(buf), c.byref(size)):
        raise c.WinError(c.get_last_error())
    return buf.raw[:size.value]


def check(cmd, expect=None, code=0, data=b'', bash=False):
    shell = [root/'bin/bash.exe', '-c'] if bash else fish
    r = sp.run([*shell, cmd], input=data, capture_output=True, timeout=15, **options)
    assert r.returncode == code and (expect is None or expect in r.stdout), (
        cmd, r.returncode, r.stdout[:400], r.stderr[:400])
    return r.stdout


# Keep the shared pool alive across separate shell invocations.
owner = sp.Popen([*fish, 'echo ready > owner; read -l done'], stdin=sp.PIPE,
                 stdout=sp.DEVNULL, stderr=sp.PIPE, **options)


def shutdown():
    try:
        owner.communicate(b'done\n', timeout=10)
    except sp.TimeoutExpired:
        owner.kill()
        owner.communicate()
        raise


atexit.register(shutdown)
deadline = time.monotonic() + 15
while not (cwd / 'owner').exists():
    if owner.poll() is not None:
        atexit.unregister(shutdown)
        _, err = owner.communicate()
        raise RuntimeError(f'Fish owner exit {owner.returncode}: {err[-300:]!r}')
    if time.monotonic() >= deadline:
        raise TimeoutError('Fish owner did not create its readiness file within 15s')
    time.sleep(.02)

if phase == 1:
    check('command ps --version', b'ps from procps-ng')
    check('command ps aux', b'%CPU %MEM')
    check('command ps -eo pid,ppid,comm --sort=pid',b'nxworker')
    check(f'command ps -p {os.getpid()} -o pid=',code=1)
    check('command top -V', b'top from procps-ng')
    check('command top -b -n1 -w 160', b'nxpool')
    frames=check('command top -b -n2 -d 0.1 -w 160', b'Mem')
    assert frames.count(b'Tasks:')==2 and b'Cpu' in frames
    check('command top -b -n1 -p 0 -w 160',b'top')
    check('command pgrep --version', b'pgrep from procps-ng 4.0.4')
    check('command pkill --version', b'pkill from procps-ng 4.0.4')
    check("command pgrep -l '^fish$'", b' fish')
    check('command pgrep -xl fish', b' fish')
    check('command pgrep -x nonexistent', code=1)
    check('command clear', b'\x1b[H\x1b[2J')
    check('command tty', b'not a tty', 1)
    check('command tty --version', b'GNU coreutils')
    check('command stty --version', b'GNU coreutils')
    check('command stty size', code=1)
    check('command reset', code=1)
    check('command reset --invalid', code=2)
    check('command clear --invalid', code=2)
    check('/bin/ps -ef', b'bash', bash=True)
    check(f'command kill -0 {os.getpid()}', code=1)
    # Only the disposable Bash launcher is a direct child with this name.
    # Keep the owner and the process running each check on Fish.
    selector = f'-P {os.getpid()} -x bash'
    for name in ['kill', 'pkill']:
        gate = cwd/name
        proc = sp.Popen([root/'bin/bash.exe', '-c', f'echo ready > {name}; read -r done'],
                        stdin=sp.PIPE, stdout=sp.PIPE, stderr=sp.PIPE, **options)
        try:
            for _ in range(200):
                if gate.exists():
                    break
                time.sleep(.02)
            assert gate.exists()
            check(f'command kill -0 {proc.pid}')
            assert check(f'command pgrep {selector}').split() == [str(proc.pid).encode()]
            check(f'command kill {proc.pid}' if name == 'kill' else f'command pkill {selector}')
            assert proc.wait(timeout=5) == 143
        finally:
            try:
                proc.communicate(b'done\n' if proc.poll() is None else None, timeout=5)
            except sp.TimeoutExpired:
                proc.kill()
                proc.communicate()
                raise

if phase == 2:
    check('command which --version', b'GNU which v2.21')
    check('command which cat', b'/bin/cat')
    check('command which nx-missing-tool', code=1)
    check('/bin/which -a echo', b'/bin/echo', bash=True)
    check('command env -i XX=abc', b'XX=abc')
    check('command env XX=abc printenv XX', b'abc')
    check("command printf '%03d:%s\\n' 5 hello", b'005:hello\n')
    check('command seq -s , 1 2 6', b'1,3,5\n')
    check('command yes ok | command head -n 2', b'ok\nok\n')
    check('command tee copy', b'hello', data=b'hello')
    assert (cwd/'copy').read_bytes() == b'hello'
    check('command time echo hello', b'hello')
    check('command xargs -n 1 echo', b'one\ntwo words\n',data=b'one "two words"\n')
    check('command timeout 1 sleep 4',code=124)
    check('command timeout 2 echo ok', b'ok')
    check('command watch -c 2 -n 1 echo test',b'test\ntest')
    check('command nohup echo ok',b'ok')
    check('/bin/env XX=abc /bin/printenv XX', b'abc',bash=True)

if phase == 3:
    (cwd/'note').write_bytes(b'abcd')
    check('command stat -c %s note',b'4\n')
    check('command file note',b'ASCII text')
    check('command file -v', b'file-5.48')
    check('/bin/file --mime-type -b note',b'text/plain',bash=True)
    check('command file -b --mime-type -',b'application/pdf',data=b'%PDF-1.4\n')
    (cwd/'image').write_bytes(bytes.fromhex('89504e470d0a1a0a0000000d49484452000000100000001008060000001ff3ff61'))
    check('command file -b image',b'PNG image data, 16 x 16')
    check('command file -b --mime-type image',b'image/png')
    check('command file -b --mime-type -',b'application/json',data=b'{"x":[1,2,3]}\n')
    check('command file -E missing',code=1)
    check('command ln -s note alias')
    check('command readlink alias',b'note')
    assert check('command realpath alias').strip().endswith(b'/note')
    check('command tree',b'note')
    check('command tree -J -L 1', b'"name":"note"')
    check('command du -sh .',b'\t.')
    check('command df -h .',b'Avail')
    name = check('command mktemp sample.XXXXXX').strip().decode()
    assert (cwd/name).is_file()
    d = check('command mktemp -d folder.XXXXXX').strip().decode()
    assert (cwd/d).is_dir()
    tmp = check('command mktemp',b'/tmp/').strip().decode()
    assert tmp.startswith('/tmp/tmp.') and '/' not in tmp[5:]
    (root/tmp[1:]).unlink()
    check('command chmod u-w note')
    check('command stat -c %a note',b'400')
    check('command chmod u+w note')
    check('command chmod --version', b'GNU coreutils')
    check('command chmod a-w note')
    assert (cwd/'note').stat().st_file_attributes & 1
    check('command chmod --reference=note missing',code=1)
    (cwd/d/'child').write_bytes(b'test')
    check(f'command chmod --reference=note {d}/child')
    assert (cwd/d/'child').stat().st_file_attributes & 1
    check(f'command chmod -R 755 {d}')
    assert not (cwd/d/'child').stat().st_file_attributes & 1
    check('/bin/chmod 644 note',bash=True)
    check('command chmod invalid note',code=1)
    check('command chown --version', b'GNU coreutils')
    original = security_descriptor(cwd/'note')
    check('command chown nixspan:nixspan note')
    check('command chown 1234:5678 note')
    check('command chown --reference=note note')
    assert security_descriptor(cwd/'note') == original
    check('command stat -c %u:%g note', b'65534:65534')
    assert (cwd/'note').read_bytes()==b'abcd'
    check('command chown unknown note',code=1)
    check('command chown nixspan missing',code=1)
    check('command ln note copy')
    assert (cwd/'copy').samefile(cwd/'note')

if phase == 4:
    (cwd/'one').write_bytes(b'one\ntwo\n')
    (cwd/'two').write_bytes(b'one\nthree\n')
    patch = check('command diff -u one two', b'+three', 1)
    check('command patch one',data=patch)
    assert (cwd/'one').read_bytes() == (cwd/'two').read_bytes()
    check('command less --version', b'less 668')
    assert check('/bin/less -F two', bash=True).replace(b'\r\n',b'\n')==(cwd/'two').read_bytes()
    check('command more --version', b'more from util-linux 2.32.1')
    check('/bin/more --version', b'more from util-linux 2.32.1',bash=True)
    assert check('command more',data=b'one\ntwo\n') == b'one\ntwo\n'
    # With non-tty stdin, more treats the named file as the next input.
    assert check('/bin/more two',bash=True)==b'::::::::::::::\ntwo\n::::::::::::::\n'+(cwd/'two').read_bytes()
    assert check('command cat two | command more')==(cwd/'two').read_bytes()
    for name in ('less','more','rg three'):
        check('command '+name+' two',b'three')
    check('/bin/rg three two',b'three',bash=True)
    import json
    check('command column --version', b'util-linux 2.42.4')
    check('command column -c invalid', code=1)
    check('command column -c 1', b'abc\nxyz\n', data=b'abc\nxyz\n')
    rows = json.loads(check('command column -t -J -s : -N name,value', data=b'a:1\nb:2\n'))
    assert rows['table']==[{'name':'a','value':'1'},{'name':'b','value':'2'}], rows
    check('/bin/column -t -s : -o ,', b'one,two', data=b'one:two\n', bash=True)
    check('env LANG=C.UTF-8 column -t', '\u9999\u6e2f  1\nA     2\n'.encode(),
          data='\u9999\u6e2f 1\nA 2\n'.encode())
    check('command column -t',b'a     b',data=b'a b\nlong c\n')
    check('command nl two',b'2\tthree')
    check('command tac two',b'three\none')
    check('command od -tx1',b'41 42',data=b'AB')
    raw = bytes(range(256))
    check('command xxd -b -c 1', b'01000001', data=b'A')
    assert check('command xxd -g 1 | command xxd -r', data=raw)==raw
    assert check('command xxd -p | command xxd -r -p',data=raw)==raw
    assert check('command base64 | command base64 -d',data=raw)==raw
    check('command base64 -d',code=1,data=b'??!!')

if phase == 5:
    import http.server
    import threading
    check('command id',b'uid=65534')
    check('command groups',b'nixspan')
    check('command uptime',b'up ')
    assert int(check('command nproc'))>=1
    check('command free --version', b'free from procps-ng 4.0.4')
    assert check('command free -s .1 -c 2').count(b'Mem:') == 2
    mem = check('command free -m',b'available').splitlines()[1].split()
    total, used, available = int(mem[1]), int(mem[2]), int(mem[-1])
    assert total > 0 and 0 <= used <= total and 0 <= available <= total
    assert abs(total - used - available) <= 1
    check('command lsof',b'fish.exe')
    with sp.Popen([*fish, 'command sleep 3 > opened'], stdin=sp.DEVNULL, **options) as holder:
        for _ in range(100):
            if (cwd/'opened').exists():
                break
            time.sleep(.02)
        check('command lsof opened',b'REG  opened')
    check('command ping -n 1 127.0.0.1',b'127.0.0.1')
    class Local(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            self.send_response(200)
            self.send_header('Content-Length','6')
            self.end_headers()
            self.wfile.write(b'local\n')
    with http.server.HTTPServer(('127.0.0.1',0), Local) as server:
        port=server.server_port
        thread=threading.Thread(target=server.serve_forever,daemon=True)
        thread.start()
        try:
            url=f'http://127.0.0.1:{port}/probe'
            check('command curl -q -fsS '+url,b'local')
            check('command wget -q -O - '+url,b'local')
            check(f'command nc 127.0.0.1 {port}',b'local',data=b'GET / HTTP/1.0\r\n\r\n')
            check('/bin/curl -q -fsS '+url,b'local',bash=True)
            check('/bin/wget -q -O - '+url,b'local',bash=True)
            check('env wget -q -O - '+url,b'local')
            check('env curl -q -fsS '+url,b'local',bash=True)
        finally:
            server.shutdown()
            thread.join()

if phase == 6:
    import hashlib
    import zipfile
    raw = bytes(range(256))*128 + b'finish'
    (cwd/'payload').write_bytes(raw)
    check('command tar -cf test.tar payload')
    assert check('command tar -xOf test.tar payload') == raw
    assert check('/bin/tar -xOf test.tar payload',bash=True) == raw
    for command in ['command gzip -c payload | command gunzip -c',
                    'command xz -c payload | command xz -dc']:
        assert check(command)==raw
    check('command gzip -k payload')
    assert check('command gunzip -c payload.gz') == raw
    check('command xz -k payload')
    assert check('/bin/xz -dc payload.xz',bash=True) == raw
    check('command zip -v', b'Info-ZIP')
    check('command zip -q output.zip payload')
    with zipfile.ZipFile(cwd/'output.zip') as z:
        assert z.read('payload')==raw
    assert check('command unzip -p output.zip payload')==raw
    (cwd/'folder').mkdir()
    (cwd/'folder/two words').write_bytes(raw)
    check('/bin/zip -qr output.zip folder',bash=True)
    with zipfile.ZipFile(cwd/'output.zip') as z:
        assert z.read('folder/two words')==raw and z.read('payload')==raw
    original = (cwd/'output.zip').read_bytes()
    check('command zip -q output.zip absent',code=12)  # Info-ZIP ZE_NONE
    assert original==(cwd/'output.zip').read_bytes()
    (cwd/'\u9999\u6e2f.txt').write_bytes(raw)
    check('command zip -q unicode.zip \u9999\u6e2f.txt')
    with zipfile.ZipFile(cwd/'unicode.zip') as z:
        assert z.read('\u9999\u6e2f.txt')==raw
    for algorithm in ('md5','sha256'):
        cmd='command '+algorithm+'sum'
        digest = hashlib.new(algorithm,raw).hexdigest().encode()
        result=check(cmd+' payload',digest)
        (cwd/'list').write_bytes(result)
        check(cmd+' -c list',b'OK')
        (cwd/'payload').write_bytes(b'changed')
        check(cmd+' -c list',b'FAILED',1)
        (cwd/'payload').write_bytes(raw)

shutdown()
atexit.unregister(shutdown)
scratch.cleanup()
