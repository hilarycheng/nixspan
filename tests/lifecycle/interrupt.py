"""Exercise the real interactive shells in a private Windows pseudoconsole."""
import contextlib
import ctypes as c
from ctypes import wintypes as w
import msvcrt
import os
from pathlib import Path
import queue
import re
import subprocess as sp
import sys
import tempfile
import threading
import time

K = c.WinDLL('kernel32', use_last_error=True)
K.GetStdHandle.restype = w.HANDLE
K.CreateFileW.restype = w.HANDLE
K.CreatePseudoConsole.restype = c.c_long
K.ClosePseudoConsole.restype = None
K.DeleteProcThreadAttributeList.restype = None
H = w.HANDLE


class Startup(c.Structure):
    _fields_ = [('cb', w.DWORD), ('strings', c.c_void_p * 3), ('dimensions', w.DWORD * 8),
                ('show', w.WORD), ('extra', w.WORD), ('data', c.c_void_p),
                ('streams', H * 3), ('attributes', c.c_void_p)]


class Process(c.Structure):
    _fields_ = [('process', H), ('thread', H), ('pid', w.DWORD), ('tid', w.DWORD)]


def check(value):
    if not value:
        raise c.WinError(c.get_last_error())


def env_for(root, cwd):
    env = {k: v for k, v in os.environ.items()
           if k.upper() in ('SYSTEMROOT', 'WINDIR', 'USERNAME', 'SYSTEMDRIVE', 'COMSPEC')}
    env.update(TEMP=str(cwd), TMP=str(cwd), PATH='/bin', LANG='C.UTF-8', TERM='xterm-256color')
    return env


class Terminal:
    def __init__(self, root, cwd, shell, *, command=None, ready=None):
        self.root, self.cwd, self.shell = root, cwd, shell
        self.command, self.ready = command, ready
        self.env = env_for(root, cwd)
        self.stack = contextlib.ExitStack()
        self.pending = b''
        self.sequence = 0
        self.chunks = queue.Queue()
        try:
            self.start()
        except BaseException:
            self.stack.close()
            raise

    def start(self):
        with contextlib.ExitStack() as pipes:
            incoming, self.writer = os.pipe()
            pipes.callback(os.close, incoming)
            self.stack.callback(os.close, self.writer)
            output, outgoing = os.pipe()
            pipes.callback(os.close, outgoing)
            self.stack.callback(os.close, output)
            con = H()
            hr = K.CreatePseudoConsole(120 | (32 << 16), H(msvcrt.get_osfhandle(incoming)),
                                      H(msvcrt.get_osfhandle(outgoing)), 0, c.byref(con))
            if hr:
                raise OSError('CreatePseudoConsole', hr)
            self.console = con
        # Keep draining during ClosePseudoConsole. Never issue a blocking read in the test thread.
        def drain():
            try:
                while data := os.read(output, 32768):
                    self.chunks.put(data)
            except OSError:
                pass
            finally:
                self.chunks.put(None)
        reader = threading.Thread(target=drain, daemon=True)
        try:
            reader.start()
        except BaseException:
            K.ClosePseudoConsole(con)
            raise
        self.stack.callback(reader.join, 2)
        self.stack.callback(K.ClosePseudoConsole, con)
        size = c.c_size_t()
        K.InitializeProcThreadAttributeList(None, 1, 0, c.byref(size))
        assert 0 < size.value < 65536
        buf = c.create_string_buffer(size.value)
        check(K.InitializeProcThreadAttributeList(buf, 1, 0, c.byref(size)))
        self.stack.callback(K.DeleteProcThreadAttributeList, buf)
        check(K.UpdateProcThreadAttribute(buf, 0, 0x20016, con, c.sizeof(H), None, None))
        si, pi = Startup(), Process()
        si.cb, si.attributes = c.sizeof(si), c.addressof(buf)
        assert si.cb == 112
        if self.command is None:
            exe = str(self.root/'bin'/(self.shell+'.exe'))
            args = [exe, '-i']
            if self.shell == 'fish':
                args += ['-N', '-P', '-C', "function fish_prompt; echo NXRD$fish_pid'>'; end"]
        else:
            args = self.command
            exe = str(args[0])
        cmd = c.create_unicode_buffer(sp.list2cmdline(args))
        env = c.create_unicode_buffer('\0'.join(f'{k}={v}' for k, v in sorted(self.env.items()))+'\0')
        saved = {k: H(K.GetStdHandle(k)) for k in (-10, -11, -12)}
        try:
            for k in saved:
                check(K.SetStdHandle(k, None))
            check(K.CreateProcessW(exe, cmd, None, None, False, 0x80400, env, str(self.cwd),
                                   c.byref(si), c.byref(pi)))
        finally:
            for k, h in saved.items():
                check(K.SetStdHandle(k, h))
        K.CloseHandle(H(pi.thread))
        self.process = H(pi.process)
        self.stack.callback(K.CloseHandle, self.process)
        self.stack.callback(self.finish)
        if self.ready is not None:
            self.startup, self.prompt = self.until(self.ready, 30)
            return
        if self.shell == 'bash':
            # ConPTY may draw the final space using cursor movement.
            # After removing CSI sequences the prompt then ends at '$'.
            self.until(rb'\$(?: |$)')
            self.send("PS1='NXRD$$>'")
        self.prompt = self.until(rb'NXRD[0-9]+>')[-1]
        print('ready', self.shell, self.prompt, flush=True)

    def send(self, command):
        self.write(command.encode()+b'\r')

    def resize(self, columns, rows):
        assert 0 < columns < 32768 and 0 < rows < 32768
        hr = K.ResizePseudoConsole(self.console, columns | (rows << 16))
        if hr:
            raise OSError('ResizePseudoConsole', hr)

    def write(self, data):
        while data:
            data = data[os.write(self.writer, data):]

    def until(self, regex, timeout=12):
        end = time.monotonic() + timeout
        while len(self.pending) < 2**20:
            stripped = re.sub(rb'\x1b(?:\[[0-?]*[ -/]*[@-~]|\][^\x1b\x07]*(?:\x07|\x1b\\))',
                              b'', self.pending).replace(b'\r', b'')
            match = re.search(regex, stripped)
            if match:
                self.pending = stripped[match.end():]
                return stripped[:match.end()], match[0]
            try:
                data = self.chunks.get(timeout=max(0, end-time.monotonic()))
            except queue.Empty:
                break
            if data is None:
                break
            self.pending += data
        raise TimeoutError(regex, self.pending[-400:])

    def finish(self):
        if K.WaitForSingleObject(self.process, 0) != 0:
            with contextlib.suppress(OSError):
                self.write(b'\x03')
                self.send('exit 0')
            if K.WaitForSingleObject(self.process, 3000) != 0:
                K.TerminateProcess(self.process, 125)
                K.WaitForSingleObject(self.process, 2000)

    def run(self, command):
        self.send(command)
        return self.until(self.prompt)[0]

    def interrupt(self, command, expected, ready=None):
        self.send(command)
        if callable(ready):
            ready()
        elif ready:
            self.until(ready, 15)
        time.sleep(.8)
        self.write(b'\x03')
        self.until(self.prompt, 6)
        # ConPTY can repaint the entire previous screen when a full-screen
        # utility exits. Never match an earlier command's restored status.
        self.sequence += 1
        marker = f'NX_RC_{self.sequence} '
        self.send('echo ' + marker + ('$pipestatus END' if self.shell == 'fish'
                                     else '"${PIPESTATUS[*]}" END'))
        result = self.until(marker.encode() + rb'[0-9 ]+ END', 7)[1]
        self.until(self.prompt, 7)
        assert result == marker.encode() + expected + b' END', (self.shell, command, result)
        print('PASS', self.shell, 'Ctrl+C', command, result, flush=True)


def in_use(path):
    # A mapped PE can outlive the loader's file handle. An exclusive read
    # then succeeds even while Windows refuses to replace the image. Ask
    # for write access on disposable images, without writing or truncating.
    access = 0x40000000 if path.suffix.lower() in ('.dll', '.exe') else 0x80000000
    h = K.CreateFileW(str(path), access, 0, None, 3, 0, None)
    if h == H(-1).value:
        error = c.get_last_error()
        if error == 32:  # sharing violation while another handle is open
            return True
        raise c.WinError(error)
    check(K.CloseHandle(H(h)))
    return False


def interrupt_make(term):
    locks = [term.cwd / ('lock.' + name) for name in ('one', 'two')]
    (term.cwd / 'Makefile').write_bytes(
        b'all: one two\n\t@echo late > late\none two:\n\t@sleep 30 > lock.$@\n')

    def both_running():
        for _ in range(150):
            if all(path.exists() and in_use(path) for path in locks):
                return
            time.sleep(.05)
        raise AssertionError('Both make recipes must start before Ctrl+C')

    term.interrupt('make -j2', b'130', both_running)
    start = time.monotonic()
    while any(in_use(path) for path in locks):
        assert time.monotonic() - start < 2, 'make left a recipe running'
        time.sleep(.01)
    assert not (term.cwd / 'late').exists()
    print('PASS', term.shell, 'parallel recipes released stdout in',
          round((time.monotonic() - start) * 1000), 'ms', flush=True)


def pool_status(term):
    result = sp.run([term.root / 'bin/nxpool.exe', 'status'], cwd=term.cwd, env=term.env,
                    input=b'', capture_output=True, timeout=5, check=True)
    return {k: int(v) for k, v in (field.split('=') for field in result.stdout.decode().split())}


def idle_pool(term):
    deadline = time.monotonic() + 12
    while time.monotonic() < deadline:
        s = pool_status(term)
        if s['ready'] == s['capacity'] and not (s['active'] or s['running'] or s['starting']):
            return s
        time.sleep(.05)
    raise AssertionError(s)


def owner_cleanup(term):
    """Reuse pool slots after normal exits and interrupted parallel jobs."""
    counts = []
    for _ in range(5):
        interrupt_make(term)
        for name in ('one', 'two'):
            (term.cwd / ('lock.' + name)).unlink()
        for _ in range(16):
            assert b'git version ' in term.run('git --version')
        # One status request can itself reap finished leases.
        idle_pool(term)
        counts.append(idle_pool(term))
    handles = [s['handles'] for s in counts]
    assert counts[-1]['leased'] - counts[0]['leased'] >= 68, counts
    assert handles[-1] <= handles[0] + 4, handles
    assert all(s['errors'] == 0 for s in counts), counts
    print('PASS', term.shell, 'owner cleanup, idle pool handle counts', handles, flush=True)


def interrupt_rsync(term):
    src, dst = term.cwd / 'payload', term.cwd / 'partial'
    src.write_bytes(bytes(range(256)) * 8192)

    def transferring():
        for _ in range(180):
            if dst.exists() and in_use(src) and in_use(dst):
                return
            time.sleep(.05)
        raise AssertionError('rsync sender and receiver must both start before Ctrl+C')

    term.interrupt('rsync --inplace --bwlimit=64 payload partial', b'130', transferring)
    deadline = time.monotonic() + 2
    while in_use(src) or in_use(dst):
        assert time.monotonic() < deadline, 'rsync still owns a transfer file'
        time.sleep(.01)
    assert dst.stat().st_size < src.stat().st_size
    print('PASS', term.shell, 'rsync released both transfer files', flush=True)


def exercise(root, shell, tests):
    commands = {
        'htop': (f'htop -p {os.getpid()} -d 3', b'0', b'python'),
        'top': ('top -p 0 -d 1', b'0', b'Tasks:'),
        'sleep': ('command sleep 30', b'130'),
        'pipe': ('command sleep 30 | command cat', b'130 130'),
        'cat': ('command cat', b'130'),
    }
    if (root / 'bin/dd.exe').exists():
        commands['dd'] = ('command dd bs=512 status=none', b'130')
    with tempfile.TemporaryDirectory(dir=root / 'tmp') as d:
        # A launcher can set the inheritable ignore flag before creating
        # a new console owner. Restore this test process immediately.
        check(K.SetConsoleCtrlHandler(None, True))
        try:
            term = Terminal(root, Path(d), shell)
        finally:
            check(K.SetConsoleCtrlHandler(None, False))
        try:
            with term.stack:
                if 'logname' in tests or (not tests and (root / 'bin/logname.exe').exists()):
                    assert b'\nnixspan\n' in term.run('command logname')
                    print('PASS', shell, 'interactive logname', flush=True)
                if 'owners' in tests:
                    owner_cleanup(term)
                if 'make' in tests or (not tests and (root / 'bin/make.exe').exists()):
                    interrupt_make(term)
                if 'rsync' in tests or (not tests and (root / 'bin/rsync.exe').exists()):
                    interrupt_rsync(term)
                for name in tests or commands:
                    if name in ("background", "make", "rsync", "owners", "logname"):
                        continue
                    if name in ('cat', 'dd'):
                        def echo_ready():
                            # Fish flushes shell typeahead on the foreground handoff.
                            time.sleep(.4)
                            term.send('NX_INPUT_PROBE')
                            # Wait for line discipline echo and the program's write.
                            term.until(rb'NX_INPUT_PROBE\n')
                            term.until(rb'NX_INPUT_PROBE\n')
                        term.interrupt(*commands[name], ready=echo_ready)
                    else:
                        term.interrupt(*commands[name])
                if not tests or 'background' in tests:
                    term.run('command sleep 3 &')
                    term.run('set -g other $last_pid' if shell == 'fish' else 'other=$!')
                    start = time.monotonic()
                    term.interrupt(*commands['sleep'])
                    result = term.run('wait $other; echo NX_BG $status END' if shell == 'fish'
                                      else 'wait "$other"; echo NX_BG $? END')
                    assert b'NX_BG 0 END' in result and time.monotonic() - start > 2, result[-170:]
                    print('PASS', shell, 'background job survives Ctrl+C', flush=True)
                term.send('exit 0')
                assert K.WaitForSingleObject(term.process, 6000) == 0
        finally:
            for _ in range(100):
                s = sp.run([root / 'bin/nxpool.exe', 'status'], cwd=root / 'tmp', env=term.env,
                           input=b'', capture_output=True, timeout=5)
                if s.returncode == 125:
                    break
                time.sleep(.1)
            else:
                raise AssertionError('Private session did not close')


def main():
    root = Path(sys.argv[1]).resolve(strict=True)
    if not __debug__ or root.parent != Path.cwd() / 'build' or not root.name.startswith('pooltest-'):
        raise SystemExit('Expected an isolated test installation')
    for shell in ('fish', 'bash'):
        exercise(root, shell, sys.argv[2:])


if __name__ == '__main__':
    main()
