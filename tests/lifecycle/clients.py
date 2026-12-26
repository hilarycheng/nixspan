"""Test the installed Nixspan clients against one-shot Windows loopback peers."""
import os
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor


def serve(listener, name, payload):
    with listener.accept()[0] as peer:
        peer.settimeout(8)
        if name == 'telnet':
            peer.sendall(b'\xff\xfb\x03\xff\xfb\x01PEER_READY\r\n')
        data = bytearray()
        while len(data) < 262144:
            buf = peer.recv(8192)
            if not buf:
                break
            data += buf
            if (name == 'telnet' and b'\xff\xfd\x03' in data
                    and b'\xff\xfd\x01' in data and b'from-shell\r\n' in data):
                peer.sendall(b'TELNET_OK\r\n')
                return
        if name == 'telnet':
            raise AssertionError(repr(data[:160]))
        assert bytes(data) == payload, len(data)
        peer.sendall(data)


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
        worker = pool.submit(serve, listener, name, payload)
        cmd = f'command cat data | command {name} 127.0.0.1 {listener.getsockname()[1]}'
        result = subprocess.run([root / 'bin' / (shell + '.exe'),
                                 *(['-N', '-P'] if shell == 'fish' else []), '-c', cmd],
                                cwd=directory, env=env, input=b'', capture_output=True, timeout=14)
        assert result.returncode == 0, (shell, name, result.returncode, result.stderr[:240])
        worker.result()
        if name == 'telnet':
            assert b'TELNET_OK' in result.stdout, result.stdout[:180]
        else:
            assert result.stdout == payload, len(result.stdout)
        print('PASS', shell, name, 'loopback', flush=True)


if __name__ == '__main__':
    for shell_name in ('fish', 'bash'):
        for client in ('nc', 'telnet'):
            check(Path(sys.argv[1]).resolve(), shell_name, client)
