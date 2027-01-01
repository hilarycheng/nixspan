"""Exercise utilities in a private Nixspan installation."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

import atexit
import hashlib
import os
import shutil
from pathlib import Path
import subprocess as sp
import sys
import tempfile
import time

root = Path(sys.argv[1]).resolve(strict=True)
if not __debug__ or root.parent != Path.cwd()/'build' or not root.name.startswith('pooltest-'):
    raise SystemExit('Use an isolated pooltest- installation under build with assertions enabled')
scratch = tempfile.TemporaryDirectory(dir=root/'tmp')
atexit.register(scratch.cleanup)
cwd = Path(scratch.name)
env = {k: v for k, v in os.environ.items() if k.upper() in
       ('SYSTEMROOT', 'WINDIR', 'SYSTEMDRIVE', 'USERNAME', 'COMSPEC')}
env.update(LANG='C.UTF-8', PATH='/bin', TERM='xterm-256color', TMP=str(cwd), TEMP=str(cwd))
options = dict(cwd=cwd, env=env, creationflags=sp.CREATE_NO_WINDOW)
fish = [root/'bin/fish.exe', '-N', '-P', '-c']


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

programs = (Path('ports/coreutils/9.7/build.sh').read_text().split('gnu_programs=(', 1)[1]
            .split(')', 1)[0].split())
for program in programs:
    if program == 'test':
        # POSIX test treats "--version" as a nonempty string.
        assert check('/bin/test --version') == b''
    elif program == 'dd':
        # dd passes PACKAGE instead of PACKAGE_NAME to the version printer.
        assert check('command dd --version').splitlines()[0] == b'dd (coreutils) 9.7'
    else:
        check('command '+program+' --version', b'GNU coreutils) 9.7', int(program == 'false'))

(cwd/'a').write_bytes(b'a\nb\n')
(cwd/'b').write_bytes(b'b\nc\n')
for bash in (False, True):
    def new(cmd, data=b'', code=0):
        return check('/bin/' + cmd, code=code, data=data, bash=bash)

    assert new('arch') == new('uname -m') == b'x86_64\n'
    assert new('logname', code=1) == b''  # All three streams are redirected.
    assert new('dir -1 a') == b'a\n'
    assert new('vdir a').endswith(b' a\n')
    assert b'LS_COLORS=' in new('dircolors -b')
    assert new('fmt -w 9', b'one two three\nfour\n') == b'one two\nthree\nfour\n'
    assert new('pr -t', b'one\ntwo\n') == b'one\ntwo\n'
    assert new('numfmt --to=iec 2048') == b'2.0K\n'
    assert new('numfmt --from=iec 2K') == b'2048\n'
    new('numfmt --from=iec invalid', code=2)
    assert new('base32', b'abc') == b'MFRGG===\n'
    assert new('basenc --base16', b'abc') == b'616263\n'
    new('base32 -d', b'!', 1)
    assert new('cksum', b'abc') == b'1219131554 3\n'
    assert new('sum', b'abc').split() == [b'16556', b'1']
    assert new('sum -s', b'abc') == b'294 1\n'
    raw = bytes(range(256))*129 + b'\0tail'
    assert new('base32 -d', new('base32', raw)) == raw
    assert new('basenc --base16 -d', new('basenc --base16', raw)) == raw
    for algo in ('sha1', 'sha224', 'sha384', 'sha512', 'b2'):
        digest = hashlib.new('blake2b' if algo == 'b2' else algo, raw).hexdigest().encode()
        assert new(algo + 'sum', raw).split() == [digest, b'-']
    assert new('cksum -a sha256', raw).strip().endswith(hashlib.sha256(raw).hexdigest().encode())
    assert sorted(new('shuf -i 4-7').split()) == [b'4', b'5', b'6', b'7']
    assert sorted(new('shuf', b'a\nb\nc\n').split()) == [b'a', b'b', b'c']
    assert len(new('shuf -r -n 7 -e red green blue').splitlines()) == 7
    new('shuf -i bad', code=1)
    new('test -f a')
    new('test 12345678901234567890 -gt 12345678901234567889')
    new('test 2 -eq 3', code=1)
    new('test bad -gt 3', code=2)
    new('csplit -s -f chunk a 2')
    assert (cwd/'chunk00').read_bytes() == b'a\n' and (cwd/'chunk01').read_bytes() == b'b\n'
    new('csplit -s -f failed a 9', code=1)
    assert not list(cwd.glob('failed*'))
    new("dd of='raw file' bs=4096 conv=fdatasync status=none", raw)
    assert (cwd/'raw file').read_bytes() == raw
    assert new("dd if='raw file' bs=3 skip=2 count=4 status=none") == raw[6:18]
    new("dd if='raw file' iflag=direct status=none", code=1)
    new("truncate -s 5 'raw file'")
    new("truncate -s +2 'raw file'")
    assert (cwd/'raw file').read_bytes() == raw[:5] + b'\0\0'
    new('truncate -c -s 20 never')
    assert not (cwd/'never').exists()
    new("install -d 'output folder/nested'")
    new("install -D -m 0644 a 'output folder/other/target file'")
    new("install -C -m 0644 a 'output folder/other/target file'")
    assert (cwd/'output folder/nested').is_dir()
    assert (cwd/'output folder/other/target file').read_bytes() == (cwd/'a').read_bytes()
    new("install missing 'output folder/missing'", code=1)
check('command true')
check('command false', code=1)
assert check('command echo text | command cat') == b'text\n'
assert check('command cat', data=bytes(range(256))*64) == bytes(range(256))*64
assert check('command wc -l a').split() == [b'2', b'a']
assert check('command wc -wm',data='\u9999\u6e2f\u3000\u6e2c\u8a66'.encode()).split() == [b'2',b'5']
check('command pwd', cwd.name.encode())
check('command ls -la /', b'..')
check('command basename /a/b', b'b\n')
check('command dirname /a/b', b'/a\n')
check('command printenv TERM', b'xterm-256color')
assert check('command head -n 1 a') == b'a\n'
assert check('command paste a b') == b'a\tb\nb\tc\n'
assert check('command cut -c 2', data=b'abc\n') == b'b\n'
assert check('command tr a z < a') == b'z\nb\n'
assert check('command expand -t 2', data=b'\ta\n') == b'  a\n'
assert check('command unexpand -t 2', data=b'  a\n') == b'\ta\n'
assert check('command fold -w 2', data=b'abcd\n') == b'ab\ncd\n'
assert check('command comm -12 a b') == b'b\n'
assert check('command join a b') == b'b\n'
assert check('command tee c < a') == (cwd/'c').read_bytes() == b'a\nb\n'
check('command unlink c')
assert not (cwd/'c').exists()
(cwd/'empty').mkdir()
check('command rmdir empty')
assert not (cwd/'empty').exists()
check('command uname -m', b'x86_64')
assert check('command hostname').strip()
check('command whoami', b'nixspan')
check('command groups', b'nixspan')
assert int(check('command nproc')) >= 1
assert check('command yes ok | command head -n 2') == b'ok\nok\n'
check('command chmod a-w a')
try:
    assert (cwd/'a').stat().st_file_attributes & 1
finally:
    check('command chmod u+w a')
assert not (cwd/'a').stat().st_file_attributes & 1
check('command chown nixspan a')
check('command tty', b'not a tty', 1)
check('command stty -g', code=1)

check('command pathchk a')
check('command ln -s a alias')
assert check('command readlink alias') == b'a\n'
assert check('command realpath alias').strip().endswith(b'/a')
check('command id -un', b'nixspan')
assert check('command base64', data=b'abc') == b'YWJj\n'
check('command md5sum', b'900150983cd24fb0d6963f7d28e17f72', data=b'abc')
check('command sha256sum', b'ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad', data=b'abc')
check('command nohup echo ok', b'ok')
(cwd/'duplicate').write_bytes(b'a\na\nb\n')
check('command uniq duplicate unique')
assert (cwd/'unique').read_bytes() == b'a\nb\n'
(cwd/'order').write_bytes(b'one two\ntwo three\n')
assert check('command tsort order') == b'one\ntwo\nthree\n'
name = check('command mktemp example.XXXXXX').strip().decode()
assert (cwd/name).is_file()
check('command uptime', b'up ')
assert check('command date -u -d @0 +%F') == b'1970-01-01\n'
check('command touch -d 1971-01-01T00:00:00Z early')
assert (cwd/'early').stat().st_mtime == 31536000
check('command mkdir -p parent/child')
(cwd/'parent/child/keep').write_bytes(b'test')
for operand in ('parent/child/.', 'parent/child/..', 'parent/child/../', 'parent/child/./', r'parent\child\.', r'parent\child\..'):
    check("command rm -rf '" + operand + "'", code=1)
    assert (cwd/'parent/child/keep').read_bytes() == b'test'
check('command ln -s ../a parent/link')
check('command rm -r parent')
assert not (cwd/'parent').exists() and (cwd/'a').read_bytes() == b'a\nb\n'

check('command cmp --version', b'GNU diffutils) 3.12')
check('command rev --version', b'rev from util-linux 2.42.4')
assert check('command rev', data='AB\u9999\u6e2f\n'.encode()) == '\u6e2f\u9999BA\n'.encode()
check('command cmp a a')
check('command cmp a b', b'differ', 1)
check('command cmp -s a missing', code=2)
check('command kill -l TERM', b'15')
check(f'command kill -0 {os.getpid()}', code=1)
assert check('command env -i KEY=value') == b'KEY=value\n'
assert check('command env -i KEY=value /bin/printenv KEY') == b'value\n'
assert check('command tail -n 1 a') == b'b\n'
assert check('command cat a | command tail -n 1') == b'b\n'
start = time.monotonic()
check('command sleep 0.15')
assert time.monotonic() - start >= .13
check('command ls -l a', b'nixspan')
check('command ls -1 --hide=b', b'a\n')
check('command nl a', b'2\tb')
assert check('command tac < a') == b'b\na\n'
assert check('command cat a | command tac') == b'b\na\n'
check('command od -tx1 a', b'61 0a 62 0a')

check('command grep --version', b'GNU grep) 3.12')
check('command sed --version', b'GNU sed) 4.9')
words = 'first\n\u9999\u6e2f 12\nlast 345\n'.encode()
assert check("command grep -E '[0-9]{3}$'", data=words) == b'last 345\n'
check("command grep -q missing", data=words, code=1)
assert check("command sed -En 's/^(.+) ([0-9]+)$/\\2:\\1/p'", data=words) == '12:\u9999\u6e2f\n345:last\n'.encode()
assert check("command sed 's/b/B/' a | command grep B") == b'B\n'
assert check("command sed 'y/\u9999\u6e2f/\u4e2d\u6587/'", data=words).splitlines()[1] == '\u4e2d\u6587 12'.encode()
check('command du -sh .', b'\t.')
(cwd/'search').mkdir()
(cwd/'search/lines').write_bytes(words)
check('command grep -r last search', b'search/lines:last 345')
check('command grep -F first search/lines', b'first\n')
check('command find --version', b'GNU findutils) 4.11.0')
assert check('command find search -type f -iname LINES -print0') == b'search/lines\0'
assert check("command find search -name 'li*'") == b'search/lines\n'
assert check('command find search -type f -size +2c') == b'search/lines\n'
check('command find search -maxdepth 0 -type d', b'search')
check('command find . -type l', b'./alias')
deep = cwd/'deep'
for _ in range(12):
    deep = deep/'child'
deep.mkdir(parents=True)
(deep/'target').write_bytes(b'x')
assert check('command find deep -type f').strip() == (deep/'target').relative_to(cwd).as_posix().encode()
check('command rm -r deep/')
assert not (cwd/'deep').exists()
assert check("command grep -x '..'", data='\u9999\u6e2f\n'.encode()) == '\u9999\u6e2f\n'.encode()
assert check("command printf '%.2f' 1.25") == b'1.25'
assert check("command printf '\\u9999\\u6e2f'") == '\u9999\u6e2f'.encode()
assert check('command seq 0 .25 1') == b'0.00\n0.25\n0.50\n0.75\n1.00\n'
assert check('command sort -nu',data=b'100\n2\n2\n') == b'2\n100\n'
check('command split -l 1 a part')
assert (cwd/'partaa').read_bytes() == b'a\n' and (cwd/'partab').read_bytes() == b'b\n'
check('command split -b 3 -d a block')
assert (cwd/'block00').read_bytes() == b'a\nb' and (cwd/'block01').read_bytes() == b'\n'

(cwd/'large').write_bytes(bytes(range(256))*768)
check('command cp large copied')
assert (cwd/'copied').read_bytes() == (cwd/'large').read_bytes()
check('command cp a copied')
assert (cwd/'copied').read_bytes() == (cwd/'a').read_bytes()
check('command cp a a', code=1)
check('command mkdir -p nested/sub dest')
check('command mv copied nested/sub')
check('command cp -R nested dest')
check('command cp -R nested dest')
assert (cwd/'dest/nested/sub/copied').read_bytes() == (cwd/'a').read_bytes()
check('command mv nested/sub/copied moved')
check('command mv -n moved b')
assert (cwd/'moved').exists() and (cwd/'b').read_bytes() == b'b\nc\n'
check('command ln moved linked')
assert (cwd/'moved').samefile(cwd/'linked')
check('command cp b linked', code=1)
assert (cwd/'moved').read_bytes() == b'a\nb\n'
check('command ln -s ../moved dest')
assert check('command cat dest/moved') == b'a\nb\n'
check('command cp -P dest/moved second-link')
assert check('command readlink second-link') == b'../moved\n'
check('command ln -s /bin/ls outside', code=1)
assert not (cwd/'outside').exists()

check('command strings --version', b'GNU strings 2.47')
assert check('command strings', data=b'ab\0testString\0xxx\0') == b'testString\n'
assert check('command strings -e l', data='NativeWindows'.encode('utf-16-le')) == b'NativeWindows\n'
assert check('command strings -n 2 -t x', data=b'ab\0xyz\0').split() == [b'0', b'ab', b'3', b'xyz']
# BFD must read initialized sections and ignore bytes outside the image.
suffix = b'END_OF_IMAGE_SUFFIX'
(cwd/'image').write_bytes((root/'bin/strings.nx.dll').read_bytes() + b'\0' + suffix + b'\0')
assert suffix in check('command strings image')
sections = check('command strings -d image')
assert b'ntdll.dll' in sections and suffix not in sections

assert check('command stat -c %s large').strip() == str((cwd/'large').stat().st_size).encode()
assert check('command stat -c %m large').strip() == b'/tmp'
fs_type = check('command stat -f -c %T .').strip()
assert fs_type and fs_type in check('command df -T .')
block, total, available = map(int, check("command stat -f -c '%S %b %a' .").split())
assert block > 0 and total >= available > 0
assert block * total == shutil.disk_usage(cwd).total
check('command df -h .', b'Avail')
check('command df missing', code=1)

shutdown()
atexit.unregister(shutdown)
scratch.cleanup()
