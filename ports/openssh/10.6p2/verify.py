"""Loopback-only SSH fixture. Requires Paramiko and Git for the server side."""
import os
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import threading
import time

import paramiko


class Peer(paramiko.ServerInterface):
    def __init__(self, public):
        self.public = public
        self.ready = threading.Event()
        self.command = None

    def get_allowed_auths(self, user):
        return 'publickey'

    def check_auth_publickey(self, user, key):
        if user == 'test' and key.get_base64() == self.public:
            return paramiko.AUTH_SUCCESSFUL
        return paramiko.AUTH_FAILED

    def check_channel_request(self, kind, channel_id):
        return paramiko.OPEN_SUCCEEDED if kind == 'session' else paramiko.OPEN_FAILED_ADMINISTRATIVELY_PROHIBITED

    def check_channel_exec_request(self, channel, command):
        self.command = command
        self.ready.set()
        return True

    def check_channel_subsystem_request(self, channel, name):
        if name != 'sftp':
            return False
        self.ready.set()
        return super().check_channel_subsystem_request(channel, name)


class Files(paramiko.SFTPServerInterface):
    def __init__(self, server, root):
        super().__init__(server)
        self.root = root

    def stat(self, path):
        if path not in ('/', '.', '/payload', 'payload'):
            return paramiko.SFTP_NO_SUCH_FILE
        item = self.root if path in ('/', '.') else self.root / 'remote'
        if not item.exists():
            return paramiko.SFTP_NO_SUCH_FILE
        return paramiko.SFTPAttributes.from_stat(item.stat())

    lstat = stat

    def open(self, path, flags, attr):
        if path not in ('/payload', 'payload'):
            return paramiko.SFTP_PERMISSION_DENIED
        f = self.root / 'remote'
        handle = paramiko.SFTPHandle(flags)
        if flags & os.O_WRONLY:
            handle.writefile = f.open('wb')
        else:
            handle.readfile = f.open('rb')
        return handle


class Subsystem(paramiko.SFTPServer):
    def finish_subsystem(self):
        self.sock.send_exit_status(0)
        super().finish_subsystem()


def git_service(channel, command, root):
    programs = {b"git-upload-pack '/test.git'": 'upload-pack',
                b"git-receive-pack '/test.git'": 'receive-pack'}
    with subprocess.Popen(['git', programs[command], 'test.git'], cwd=root,
                          stdin=subprocess.PIPE, stdout=subprocess.PIPE, bufsize=0) as proc:
        def feed():
            try:
                while data := channel.recv(8192):
                    proc.stdin.write(data)
            finally:
                proc.stdin.close()
        threading.Thread(target=feed, daemon=True).start()
        while data := proc.stdout.read(8192):
            channel.sendall(data)
        channel.send_exit_status(proc.wait(timeout=12))


def serve(listener, key, public, root, reject):
    sock, _ = listener.accept()
    with sock, paramiko.Transport(sock) as transport:
        transport.add_server_key(key)
        transport.set_subsystem_handler('sftp', Subsystem, Files, root)
        peer = Peer(public)
        try:
            transport.start_server(server=peer)
        except EOFError:
            if reject:
                return
            raise
        channel = transport.accept(12)
        if not channel or not peer.ready.wait(5):
            return
        if peer.command is None:
            for _ in range(250):
                if channel.closed or not transport.is_active():
                    break
                time.sleep(.1)
            return
        if peer.command == b'probe':
            channel.sendall(b'peer-ok\n')
            channel.send_exit_status(0)
        else:
            git_service(channel, peer.command, root)
        channel.shutdown_write()
        for _ in range(20):
            if channel.closed or not transport.is_active():
                break
            time.sleep(.05)
        channel.close()


def verify(lab):
    if not __debug__ or lab.parent != Path.cwd() / 'build' or not lab.name.startswith('shared.'):
        raise SystemExit('Use a disposable shared pool build')
    env = {k: v for k, v in os.environ.items() if k.upper() in
           ('SYSTEMROOT', 'WINDIR', 'USERNAME', 'COMSPEC', 'SYSTEMDRIVE')}
    env.update(PATH='/bin', HOME='/home', GIT_SSH='/bin/ssh', GIT_SSH_VARIANT='ssh',
               GIT_CONFIG_NOSYSTEM='1', GIT_CONFIG_GLOBAL='/dev/null')
    with tempfile.TemporaryDirectory(dir=lab / 'tmp') as tmp, socket.socket() as listener:
        root = Path(tmp)
        listener.bind(('127.0.0.1', 0))
        listener.listen(2)
        listener.settimeout(20)
        port = listener.getsockname()[1]
        key = paramiko.RSAKey.generate(2048)

        def run(command, reject=False):
            p = subprocess.run([lab / 'bin/fish.exe', '-N', '-P', '-c', '/bin/' + command],
                               input=b'', capture_output=True, timeout=25, cwd=root, env=env,
                               creationflags=subprocess.CREATE_NO_WINDOW)
            if reject:
                assert p.returncode and b'Host key verification failed' in p.stderr, p
            elif p.returncode or b'fatal:' in p.stderr:
                raise RuntimeError(p)
            return p.stdout.strip()

        def request(command, reject=False):
            from concurrent.futures import ThreadPoolExecutor
            with ThreadPoolExecutor(max_workers=1) as pool:
                future = pool.submit(serve, listener, key, public, root, reject)
                result = run(command, reject)
                future.result(timeout=25)
                return result

        def fixture(*args):
            return subprocess.run(['git', *args], cwd=root, capture_output=True,
                                  timeout=15, check=True).stdout.strip()

        def commit(text):
            fixture('-C', 'test.git', '-c', 'user.name=Test', '-c', 'user.email=test@example.invalid',
                    'commit', '--allow-empty', '-m', text)

        run('ssh-keygen -q -t ed25519 -N "" -f id_test')
        public = (root / 'id_test.pub').read_text().split()[1]
        assert b'SHA256:' in run('ssh-keygen -lf id_test.pub')
        path = '/tmp/' + root.name
        cfg = lab / 'home/.ssh'
        cfg.mkdir(exist_ok=True)
        config = cfg / 'config'
        with config.open('x') as file:
            file.write(f'Host 127.0.0.1\n  User test\n  Port {port}\n  IdentityFile {path}/id_test\n'
                       f'  UserKnownHostsFile {path}/known\n  StrictHostKeyChecking yes\n  BatchMode yes\n')
        try:
            (root / 'known').touch()
            request('ssh test@127.0.0.1 probe', reject=True)
            (root / 'known').write_text(f'[127.0.0.1]:{port} {key.get_name()} {key.get_base64()}\n')
            assert request('ssh test@127.0.0.1 probe') == b'peer-ok'
            (root / 'source').write_bytes(bytes(range(256)) * 12)
            (root / 'batch').write_text('put source /payload\nget /payload target\n')
            request('sftp -b batch test@127.0.0.1')
            request('scp -B test@127.0.0.1:/payload copied')
            for name in ('target', 'copied'):
                assert (root / name).read_bytes() == (root / 'source').read_bytes()
            fixture('init', '-b', 'main', 'test.git')
            commit('first')
            request(f'git clone ssh://test@127.0.0.1:{port}/test.git copy')
            commit('next')
            request('git -C copy fetch origin')
            request('git -C copy pull --ff-only')
            request('git -C copy push origin HEAD:refs/heads/webpush')
            assert fixture('-C', 'test.git', 'rev-parse', 'webpush') == run('git -C copy rev-parse HEAD')
        finally:
            config.unlink()
        print('PASS host key checks, public key login, SFTP, SCP and Git over SSH')


if __name__ == '__main__':
    verify(Path(sys.argv[1]).resolve(strict=True))
