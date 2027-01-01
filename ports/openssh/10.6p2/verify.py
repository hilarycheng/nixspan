"""Use a loopback Paramiko peer with Nixspan Git on both ends."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[3] / 'tests/quiet.py'))['run'](__file__)

from concurrent.futures import ThreadPoolExecutor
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


def finish_channel(channel, code):
    channel.send_exit_status(code)
    channel.shutdown_write()
    channel.close()
    # Give the client a chance to close its transport after reading the
    # channel status. An immediate socket close looks like a dropped link.
    for _ in range(50):
        if not channel.get_transport().is_active():
            break
        time.sleep(.05)


def serve_process(channel, args, root, env):
    """Pump the fixed Git or rsync service in both directions with a deadline."""
    with subprocess.Popen(args, cwd=root, env=env, creationflags=subprocess.CREATE_NO_WINDOW,
                          stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                          stderr=subprocess.PIPE, bufsize=0) as proc:
        def feed():
            try:
                while data := channel.recv(16384):
                    view = memoryview(data)
                    while view:
                        written = proc.stdin.write(view)
                        if not written:
                            raise BrokenPipeError
                        view = view[written:]
            except (BrokenPipeError, EOFError):
                pass
            finally:
                proc.stdin.close()

        def drain():
            errors = bytearray()
            while data := proc.stderr.read(4096):
                errors.extend(data[:max(0, 8192 - len(errors))])
            return bytes(errors)

        with ThreadPoolExecutor(max_workers=2) as workers:
            channel.settimeout(30)
            timer = threading.Timer(35, proc.kill)
            timer.start()
            try:
                output = workers.submit(drain)
                sender = workers.submit(feed)
                while data := proc.stdout.read(16384):
                    channel.sendall(data)
                code = proc.wait(timeout=10)
                err = output.result(timeout=5)
                if err:
                    channel.sendall_stderr(err)
                finish_channel(channel, code)
                sender.result(timeout=5)
                assert code == 0, (code, err[:600])
            finally:
                timer.cancel()
                timer.join()
                # Unblock recv before joining either of the pump threads.
                channel.close()
                if proc.poll() is None:
                    proc.kill()
                    proc.wait()


def git_service(channel, command, root, fish, env):
    programs = {b"git-upload-pack '/test.git'": 'upload-pack',
                b"git-receive-pack '/test.git'": 'receive-pack'}
    # Only the two literal commands above can reach the server shell.
    args = [*fish, '-c', '/bin/git ' + programs[command] + ' test.git']
    serve_process(channel, args, root, env)


def serve(listener, key, public, root, reject, compress, fish, env):
    sock, _ = listener.accept()
    with sock, paramiko.Transport(sock) as transport:
        # Advertise compression even to default clients. Verify both
        # negotiated directions after login, including the negative case.
        transport.use_compression(True)
        transport.add_server_key(key)
        transport.set_subsystem_handler('sftp', Subsystem, Files, root)
        peer = Peer(public)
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
        if peer.command is None:
            for _ in range(250):
                if not transport.is_active():
                    break
                time.sleep(.1)
            return
        if peer.command == b'probe':
            channel.sendall(b'peer-ok\n')
            finish_channel(channel, 0)
        else:
            git_service(channel, peer.command, root, fish, env)


def verify(lab, shell='fish'):
    if not __debug__ or lab.parent != Path.cwd() / 'build' or not lab.name.startswith(('shared.', 'pooltest-zip ')):
        raise SystemExit('Use a disposable shared pool build')
    if shell not in ('fish', 'bash'):
        raise ValueError(shell)
    env = {k: v for k, v in os.environ.items() if k.upper() in
           ('SYSTEMROOT', 'WINDIR', 'USERNAME', 'COMSPEC', 'SYSTEMDRIVE')}
    # Let Git find the installed client without a GIT_SSH override.
    env.update(PATH='/bin', HOME='/home', GIT_TERMINAL_PROMPT='0',
               GIT_CONFIG_NOSYSTEM='1', GIT_CONFIG_GLOBAL='/dev/null')
    with tempfile.TemporaryDirectory(dir=lab / 'tmp') as tmp, socket.socket() as listener:
        root = Path(tmp)
        listener.bind(('127.0.0.1', 0))
        listener.listen(2)
        listener.settimeout(20)
        port = listener.getsockname()[1]
        key = paramiko.RSAKey.generate(2048)
        fish = [lab / 'bin/fish.exe', '-N', '-P']
        client = fish if shell == 'fish' else [lab / 'bin/bash.exe']
        env.update(TMP=tmp, TEMP=tmp, LANG='C.UTF-8')

        def run(command, reject=False, *, binary=False):
            p = subprocess.run([*client, '-c', '/bin/' + command],
                               input=b'', capture_output=True, timeout=25, cwd=root, env=env,
                               creationflags=subprocess.CREATE_NO_WINDOW)
            if reject:
                assert p.returncode and b'Host key verification failed' in p.stderr, p
            elif p.returncode or any(msg in p.stderr for msg in
                                     (b'fatal:', b'IP_TOS', b'closed by remote host')):
                raise RuntimeError(p)
            return p.stdout if binary else p.stdout.strip()

        def request(command, reject=False, compress=False):
            with ThreadPoolExecutor(max_workers=1) as pool:
                future = pool.submit(serve, listener, key, public, root, reject, compress, fish, env)
                try:
                    result = run(command, reject)
                except Exception as client_error:
                    try:
                        future.result(timeout=25)
                    except Exception as peer_error:
                        raise client_error from peer_error
                    raise
                future.result(timeout=25)
                return result

        def commit(repo, text):
            (root / repo / 'payload.bin').write_bytes(text.encode() + bytes(range(256)))
            run(f'git -C {repo} add payload.bin')
            run(f'git -C {repo} -c user.name=Test -c user.email=test@example.invalid commit -m {text}')
            return run(f'git -C {repo} rev-parse HEAD')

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
            assert request('ssh -C test@127.0.0.1 probe', compress=True) == b'peer-ok'
            assert request('ssh -o Compression=yes test@127.0.0.1 probe', compress=True) == b'peer-ok'
            (root / 'source').write_bytes(bytes(range(256)) * 1025)
            (root / 'batch').write_text('put source /payload\nget /payload target\n')
            request('sftp -C -b batch test@127.0.0.1', compress=True)
            request('scp -C -B test@127.0.0.1:/payload copied', compress=True)
            for name in ('target', 'copied'):
                assert (root / name).read_bytes() == (root / 'source').read_bytes()
            run('git init -b main test.git')
            first = commit('test.git', 'first')
            request(f'git clone ssh://test@127.0.0.1:{port}/test.git copy')
            assert run('git -C copy rev-parse HEAD') == first
            second = commit('test.git', 'next')
            request('git -C copy fetch origin')
            assert run('git -C copy rev-parse origin/main') == second != first
            assert run('git -C copy rev-parse HEAD') == first
            request('git -C copy pull --ff-only')
            assert run('git -C copy rev-parse HEAD') == second
            assert (root / 'copy/payload.bin').read_bytes() == (root / 'test.git/payload.bin').read_bytes()
            # Push an object that does not already exist on the server.
            third = commit('copy', 'from-client')
            request('git -C copy push origin HEAD:refs/heads/webpush')
            assert run('git -C test.git rev-parse webpush') == third != second
            received = run('git -C test.git show webpush:payload.bin --', binary=True)
            assert received == (root / 'copy/payload.bin').read_bytes()
        finally:
            config.unlink()


if __name__ == '__main__':
    for shell in ('fish', 'bash'):
        verify(Path(sys.argv[1]).resolve(strict=True), shell)
