"""Loopback interactive SSH test using Paramiko and pywinpty on Windows."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[3] / 'tests/quiet.py'))['run'](__file__)

import os
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import threading
import time

_host_site = Path(__file__).resolve().parents[3] / 'build/ssh-site'
if _host_site.is_dir():
    sys.path.insert(0, str(_host_site))
import paramiko
from winpty import PtyProcess
from verify import Peer


class Shell(Peer):
    def check_channel_pty_request(self, channel, term, width, height, pw, ph, modes):
        return (width, height) == (80, 24)

    def check_channel_shell_request(self, channel):
        self.ready.set()
        return True

    def check_channel_window_change_request(self, channel, width, height, pw, ph):
        if (width, height) == (102, 35):
            self.resized.set()
        return True


def test(lab, root, server):
    env = {k: v for k, v in os.environ.items()
           if k.upper() in ('SYSTEMROOT', 'WINDIR', 'USERNAME', 'COMSPEC', 'SYSTEMDRIVE')}
    env.update(PATH='/bin', HOME='/home', TERM='xterm-256color')
    server.bind(('127.0.0.1', 0))
    server.listen(1)
    server.settimeout(12)
    port = server.getsockname()[1]
    key = paramiko.RSAKey.generate(2048)
    (root / 'known').write_text(f'[127.0.0.1]:{port} {key.get_name()} {key.get_base64()}\n')
    fish = [str(lab / 'bin/fish.exe'), '-N', '-P', '-c']
    subprocess.run(fish + ['/bin/ssh-keygen -qt ed25519 -N "" -f id_test'], input=b'',
                   capture_output=True, env=env, cwd=root, timeout=15, check=True)
    peer = Shell((root / 'id_test.pub').read_text().split()[1])
    peer.resized = threading.Event()
    command = ('/bin/ssh -tt -F /dev/null -o UserKnownHostsFile=known -o BatchMode=yes '
               f'-o StrictHostKeyChecking=yes -i id_test -p {port} test@127.0.0.1')
    proc = PtyProcess.spawn(fish + [command], cwd=str(root), env=env, dimensions=(24, 80))
    try:
        sock, _ = server.accept()
        with sock, paramiko.Transport(sock) as transport:
            transport.add_server_key(key)
            transport.start_server(server=peer)
            channel = transport.accept(10)
            if not channel or not peer.ready.wait(5):
                raise RuntimeError('no interactive shell')
            channel.settimeout(5)
            channel.sendall(b'ready\r\n')
            proc.setwinsize(35, 102)
            if not peer.resized.wait(5):
                raise RuntimeError('missing window change')
            proc.write('hello\r')
            received = bytearray()
            while len(received) < 6:
                data = channel.recv(256)
                if not data:
                    break
                received.extend(data)
            if received != b'hello\r':
                raise RuntimeError('unexpected console input', received)
            channel.send_exit_status(0)
            channel.close()
            deadline = time.monotonic() + 5
            while proc.isalive() and time.monotonic() < deadline:
                time.sleep(0.05)
            if proc.isalive() or proc.exitstatus != 0:
                raise RuntimeError('interactive client failed to exit cleanly')
    finally:
        proc.close()


if __name__ == '__main__':
    lab = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(dir=lab / 'tmp') as folder, socket.socket() as server:
        test(lab, Path(folder), server)
