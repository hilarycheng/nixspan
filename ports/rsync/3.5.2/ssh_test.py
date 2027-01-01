"""Loopback rsync transport test. Paramiko runs only on the test host."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[3] / 'tests/quiet.py'))['run'](__file__)

from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import re
import socket
import subprocess
import sys
import tempfile

import paramiko

sys.path.insert(0, str(Path('ports/openssh/10.6p2').resolve()))
from verify import Peer, serve_process


def serve(listener, key, public, root, remote, env, reject, compress):
    listener.settimeout(12)
    client, _ = listener.accept()
    with client, paramiko.Transport(client) as transport:
        peer = Peer(public)
        transport.use_compression(True)
        transport.add_server_key(key)
        try:
            transport.start_server(server=peer)
        except (EOFError, ConnectionResetError):
            if reject:
                return
            raise
        channel = transport.accept(12)
        if reject:
            assert not channel
            return
        assert channel and peer.ready.wait(5)
        expected = 'zlib@openssh.com' if compress else 'none'
        assert transport.local_compression == expected, transport.local_compression
        assert transport.remote_compression == expected, transport.remote_compression
        print('Peer request', peer.command, expected, flush=True)
        assert re.fullmatch(rb'rsync --server (?:--sender )?-[a-zA-Z.]+ \. received/', peer.command)
        # Only the fixed test directory and alphabetic rsync server options are allowed.
        args = [root / 'bin/fish.exe', '-N', '-P', '-c', peer.command.decode('ascii')]
        serve_process(channel, args, remote, env)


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

        def transfer(paths, reject=False, compress=False):
            ssh = 'ssh -C' if compress else 'ssh'
            rsync = f"rsync -rt -e '{ssh} -F {path}/client.cfg' "
            with ThreadPoolExecutor(max_workers=1) as pool:
                done = pool.submit(serve, listener, key, public, root, server, env, reject, compress)
                p = run(rsync + paths)
                if p.returncode and not reject:
                    print(shell, p.returncode, p.stdout[:200], p.stderr[:640], flush=True)
                done.result(timeout=44)
                if reject:
                    assert p.returncode and b'Host key verification failed' in p.stderr, p
                else:
                    assert not p.returncode and not p.stderr, p

        push = 'source/ test@127.0.0.1:received/'
        transfer(push, True)
        assert not list((server / 'received').iterdir())
        (here / 'known').write_text(f'[127.0.0.1]:{port} {key.get_name()} {key.get_base64()}\n')
        for compress in (False, True):
            transfer(push, compress=compress)
            assert (server / 'received/data').read_bytes() == payload
            transfer('test@127.0.0.1:received/ target/', compress=compress)
            assert (here / 'target/data').read_bytes() == payload
            # Do not let the next rsync skip identical files.
            (server / 'received/data').unlink()
            (here / 'target/data').unlink()


if __name__ == '__main__':
    prefix = Path(sys.argv[1]).resolve(strict=True)
    if not __debug__ or prefix.parent != Path.cwd() / 'build' or not prefix.name.startswith('pooltest-'):
        sys.exit('Use a disposable test prefix')
    for name in ('fish', 'bash'):
        exercise(prefix, name)
