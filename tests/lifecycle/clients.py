"""Test the installed Nixspan clients against one-shot Windows loopback peers."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

import os
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, str(Path(__file__).resolve().parent))
from interrupt import K, Terminal


def serve(listener, name, payload):
    with listener.accept()[0] as peer:
        peer.settimeout(8)
        data = bytearray()
        while len(data) < 262144:
            buf = peer.recv(8192)
            if not buf:
                break
            data += buf
        if name == 'telnet':
            # EOF on the input pipe causes a TCP write half-close. Verify
            # the client can still read a response after this point.
            assert data == b'from-shell\r\n', data[:160]
            peer.sendall(b'TELNET_OK\r\n')
            return
        assert bytes(data) == payload, len(data)
        peer.sendall(data)


def negotiate(root, directory, shell, listener, action):
    # A closed TCP write side cannot negotiate with a late server.
    # Keep terminal input live until the server gets both DO replies.
    if shell == 'zsh':
        Path(directory, '.zshrc').write_bytes(b"PS1='NXCLIENT>'\n")
        term = Terminal(root, Path(directory), shell, command=[
            root / 'bin/bash.exe', '-c', 'ZDOTDIR=. zsh -i'], ready=rb'NXCLIENT>')
    else:
        term = Terminal(root, Path(directory), shell)
    with term.stack:
        term.send(f'command telnet 127.0.0.1 {listener.getsockname()[1]}')
        with listener.accept()[0] as peer:
            peer.settimeout(8)
            peer.sendall(b'\xff\xfb\x03\xff\xfb\x01PEER_READY\r\n')
            term.until(rb'PEER_READY', 8)
            term.send('from-shell')
            data = bytearray()
            while not all(item in data for item in (b'\xff\xfd\x03', b'\xff\xfd\x01', b'from-shell\r\n')):
                chunk = peer.recv(4096)
                assert chunk and len(data) < 8192, data[:160]
                data += chunk
            peer.sendall(b'TELNET_OK\r\n')
            term.until(rb'TELNET_OK', 8)
            if action != 'remote close':
                # Only the local escape prompt handles quit. Ordinary data
                # and Ctrl+C remain the peer's in character mode.
                term.send('quit')
                term.write(b'\x03')
                wire = bytearray()
                while len(wire) < 7:
                    part = peer.recv(7-len(wire))
                    assert part, wire
                    wire += part
                assert wire == b'quit\r\n\x03', wire
                term.write(b'\x1d')
                term.until(rb'telnet>', 6)
                if action == 'quit':
                    term.send('quix')
                    term.until(rb'telnet>', 6)
                    term.send('quit')
                else:
                    term.write(b'e')
                assert peer.recv(4096) == b''
        term.until(term.prompt, 6)
        term.send('echo TELNET_RC_' + ('$status' if shell == 'fish' else '$?'))
        term.until(rb'TELNET_RC_1' if action == 'e' else rb'TELNET_RC_0', 6)
        term.until(term.prompt, 6)
        term.send('exit 0')
        assert K.WaitForSingleObject(term.process, 6000) == 0


def check(root, shell, name):
    env = {k: v for k, v in os.environ.items()
           if k.upper() in ('SYSTEMROOT', 'SYSTEMDRIVE', 'COMSPEC', 'WINDIR', 'USERNAME')}
    env.update(PATH='/bin', LANG='C.UTF-8', TERM='xterm-256color',
               TEMP=str(root / 'tmp'), TMP=str(root / 'tmp'))
    payload = b'from-shell\n' if name == 'telnet' else b'A\x00\r\n\x1aZ' + b'x' * 131072
    with tempfile.TemporaryDirectory(dir=root / 'tmp') as directory, \
            socket.socket() as listener, ThreadPoolExecutor(1) as pool:
        Path(directory, 'data').write_bytes(payload)
        listener.setsockopt(socket.SOL_SOCKET, socket.SO_EXCLUSIVEADDRUSE, 1)
        listener.bind(('127.0.0.1', 0))
        listener.listen(1)
        listener.settimeout(8)
        args = [root / 'bin' / (shell + '.exe'), *(['-N', '-P'] if shell == 'fish' else [])]
        for option in (['-l', '-e'] if name == 'nc' else ['-a']):
            refused = subprocess.run([root / 'ports' / (name + '.exe'), option, '23'],
                                     input=b'', capture_output=True, timeout=5)
            assert refused.returncode == 1 and b'usage:' in refused.stderr, refused
        if name == 'telnet':
            for action in ('remote close', 'quit', 'e'):
                negotiate(root, directory, shell, listener, action)
        worker = pool.submit(serve, listener, name, payload)
        cmd = f'command cat data | command {name} 127.0.0.1 {listener.getsockname()[1]}'
        if shell == "zsh":
            args = [root / "bin/bash.exe"]
            cmd = f"zsh -f -c '{cmd}'"
        result = subprocess.run([*args, '-c', cmd],
                                cwd=directory, env=env, input=b'', capture_output=True, timeout=14)
        assert result.returncode == 0, (shell, name, result.returncode, result.stderr[:240])
        worker.result()
        if name == 'telnet':
            assert b'TELNET_OK' in result.stdout, result.stdout[:180]
        else:
            assert result.stdout == payload, len(result.stdout)


if __name__ == '__main__':
    for shell_name in ('fish', 'bash', 'zsh'):
        for client in ('nc', 'telnet'):
            check(Path(sys.argv[1]).resolve(), shell_name, client)
