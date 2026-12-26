"""Loopback rsync transport test. Paramiko runs only on the test host."""
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import re
import socket
import subprocess
import sys
import tempfile
import threading

import paramiko

sys.path.insert(0, str(Path('ports/openssh/10.6p2').resolve()))
from verify import Peer


def serve(listener, key, public, root, remote, env, reject):
    listener.settimeout(12)
    client, _ = listener.accept()
    with client, paramiko.Transport(client) as transport:
        peer = Peer(public)
        transport.add_server_key(key)
        try:
            transport.start_server(server=peer)
        except EOFError:
            if reject:
                return
            raise
        channel = transport.accept(12)
        if reject:
            assert not channel
            return
        assert channel and peer.ready.wait(5)
        print('Peer request', peer.command, flush=True)
        assert re.fullmatch(rb'rsync --server (?:--sender )?-[a-zA-Z.]+ \. received/', peer.command)
        # Only the fixed test directory and alphabetic rsync server options are allowed.
        args = [root / 'bin/fish.exe', '-N', '-P', '-c', peer.command.decode('ascii')]
        with subprocess.Popen(
                args, env=env, cwd=remote, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                stderr=subprocess.PIPE, bufsize=0, creationflags=subprocess.CREATE_NO_WINDOW) as proc:
            def feed():
                try:
                    while data := channel.recv(16384):
                        view = memoryview(data)
                        while view:
                            view = view[proc.stdin.write(view):]
                except (BrokenPipeError, EOFError):
                    pass
                finally:
                    proc.stdin.close()

            channel.settimeout(30)
            errors = bytearray()

            def drain():
                while data := proc.stderr.read(4096):
                    errors.extend(data[:max(0, 8192 - len(errors))])

            output = threading.Thread(target=drain)
            sender = threading.Thread(target=feed)
            timer = threading.Timer(38, proc.kill)
            output.start()
            sender.start()
            timer.start()
            try:
                while data := proc.stdout.read(16384):
                    channel.sendall(data)
                code = proc.wait(timeout=10)
                output.join()
                err = bytes(errors)
                if err:
                    channel.sendall_stderr(err)
                channel.send_exit_status(code)
                channel.shutdown_write()
                assert not code, (code, err[:600])
            finally:
                timer.cancel()
                timer.join()
                channel.close()
                if proc.poll() is None:
                    proc.kill()
                    proc.wait()
                sender.join()
                output.join()


def exercise(root, shell):
    env = {k: v for k, v in os.environ.items() if k.upper() in
           ('SYSTEMROOT', 'WINDIR', 'SYSTEMDRIVE', 'USERNAME', 'COMSPEC')}
    with tempfile.TemporaryDirectory(dir=root / 'tmp') as folder, socket.socket() as listener:
        here = Path(folder)
        env.update(PATH='/bin', HOME='/home', LANG='C.UTF-8', TEMP=folder, TMP=folder)
        server = here / 'peer'
        server.mkdir()
        (server / 'received').mkdir()
        (here / 'source').mkdir()
        (here / 'target').mkdir()
        payload = bytes(range(256)) * 1025
        (here / 'source/data').write_bytes(payload)
        listener.bind(('127.0.0.1', 0))
        listener.listen(1)
        port = listener.getsockname()[1]
        key = paramiko.RSAKey.generate(2048)
        args = [root / 'bin' / (shell + '.exe')]
        if shell == 'fish':
            args.extend(['-N', '-P'])

        def run(command):
            return subprocess.run([*args, '-c', command], cwd=here, env=env, input=b'', timeout=40,
                                  capture_output=True, creationflags=subprocess.CREATE_NO_WINDOW)

        subprocess_result = run('ssh-keygen -q -t ed25519 -N "" -f id_test')
        assert not subprocess_result.returncode, subprocess_result.stderr
        public = (here / 'id_test.pub').read_text().split()[1]
        path = '/tmp/' + here.name
        (here / 'client.cfg').write_text(
            f'Host 127.0.0.1\n  User test\n  Port {port}\n  IdentityFile {path}/id_test\n'
            f'  UserKnownHostsFile {path}/known\n  StrictHostKeyChecking yes\n  BatchMode yes\n')
        (here / 'known').touch()
        rsync = f"rsync -rt -e 'ssh -F {path}/client.cfg' "

        def transfer(paths, reject=False):
            with ThreadPoolExecutor(max_workers=1) as pool:
                done = pool.submit(serve, listener, key, public, root, server, env, reject)
                p = run(rsync + paths)
                if p.returncode and not reject:
                    print(shell, p.returncode, p.stdout[:200], p.stderr[:640], flush=True)
                done.result(timeout=44)
                if reject:
                    assert p.returncode and b'Host key verification failed' in p.stderr, p
                else:
                    assert not p.returncode, p

        push = 'source/ test@127.0.0.1:received/'
        transfer(push, True)
        assert not list((server / 'received').iterdir())
        (here / 'known').write_text(f'[127.0.0.1]:{port} {key.get_name()} {key.get_base64()}\n')
        transfer(push)
        assert (server / 'received/data').read_bytes() == payload
        transfer('test@127.0.0.1:received/ target/')
        assert (here / 'target/data').read_bytes() == payload
        print('PASS', shell, 'rsync host key rejection, upload and download over SSH', flush=True)


if __name__ == '__main__':
    prefix = Path(sys.argv[1]).resolve(strict=True)
    if not __debug__ or prefix.parent != Path.cwd() / 'build' or not prefix.name.startswith('pooltest-'):
        sys.exit('Use a disposable test prefix')
    for name in ('fish', 'bash'):
        exercise(prefix, name)
