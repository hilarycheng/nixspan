"""Use host Git only as a loopback server and independent fixture verifier."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[3] / 'tests/quiet.py'))['run'](__file__)

from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import os
from pathlib import Path
import shutil
import ssl
import subprocess
import sys
import tempfile
import threading
from urllib.parse import urlsplit


class Backend(BaseHTTPRequestHandler):
    def do_GET(self):
        url = urlsplit(self.path)
        if url.path not in ('/test.git/info/refs', '/test.git/git-upload-pack',
                            '/test.git/git-receive-pack'):
            self.send_error(404)
            return
        data = self.rfile.read(int(self.headers.get('Content-Length', '0')))
        env = dict(os.environ, GIT_PROJECT_ROOT=str(self.server.root), GIT_HTTP_EXPORT_ALL='1',
                   PATH_INFO=url.path, QUERY_STRING=url.query, REQUEST_METHOD=self.command,
                   CONTENT_TYPE=self.headers.get('Content-Type', ''), CONTENT_LENGTH=str(len(data)),
                   REMOTE_USER='test', REMOTE_ADDR='127.0.0.1',
                   HTTP_GIT_PROTOCOL=self.headers.get('Git-Protocol', ''))
        response = subprocess.run([self.server.git, 'http-backend'], env=env, input=data,
                                  capture_output=True, timeout=12, check=True)
        head, body = response.stdout.split(b'\r\n\r\n', 1)
        self.send_response(200)
        for line in head.splitlines():
            self.send_header(*line.decode().split(': ', 1))
        self.send_header('Content-Length', str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    do_POST = do_GET


def verify(lab):
    if not __debug__ or lab.parent != Path.cwd() / 'build' or not lab.name.startswith('shared.'):
        raise SystemExit('Use a disposable shared pool build')
    env = {k: v for k, v in os.environ.items() if k.upper() in
           ('SYSTEMROOT', 'WINDIR', 'USERNAME', 'COMSPEC', 'SYSTEMDRIVE')}
    env.update(PATH='/bin', GIT_CONFIG_NOSYSTEM='1', GIT_CONFIG_GLOBAL='/dev/null',
               GIT_TERMINAL_PROMPT='0')
    with tempfile.TemporaryDirectory(dir=lab / 'tmp') as tmp, \
            ThreadingHTTPServer(('127.0.0.1', 0), Backend) as server:
        root = server.root = Path(tmp)
        server.git = shutil.which('git.exe')

        def fixture(*args):
            return subprocess.run([server.git, *args], cwd=root, check=True,
                                  capture_output=True, timeout=15).stdout.strip()

        def commit(message):
            fixture('-C', 'test.git', '-c', 'user.name=Test', '-c', 'user.email=test@example.invalid',
                    'commit', '--allow-empty', '-m', message)

        fixture('init', '-b', 'main', 'test.git')
        commit('initial')
        url = f'https://127.0.0.1:{server.server_port}/test.git'
        for name in ('cert.pem', 'other.pem'):
            subprocess.run(['wsl.exe', '--', 'openssl', 'req', '-x509', '-newkey', 'rsa:2048', '-nodes',
                        '-keyout', 'key.pem', '-out', name, '-days', '1', '-subj', '/CN=localhost',
                        '-addext', 'subjectAltName=IP:127.0.0.1'], cwd=root,
                       capture_output=True, check=True, timeout=20)
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(root / 'other.pem', root / 'key.pem')
        (root / 'key.pem').unlink()
        server.socket = context.wrap_socket(server.socket, server_side=True)
        threading.Thread(target=server.serve_forever, daemon=True).start()

        def run(args, reject=False):
            result = subprocess.run([lab / 'bin/fish.exe', '-N', '-P', '-c', '/bin/git ' + args],
                                    cwd=root, input=b'', env=env, capture_output=True, timeout=25,
                                    creationflags=subprocess.CREATE_NO_WINDOW)
            if reject:
                assert result.returncode and b'certificate' in result.stderr.lower(), result
            elif result.returncode or b'fatal:' in result.stderr:
                raise RuntimeError(result)
            return result.stdout.strip()

        try:
            env['GIT_SSL_CAINFO'] = '/tmp/' + root.name + '/cert.pem'
            run('ls-remote ' + url, reject=True)
            env['GIT_SSL_CAINFO'] = '/tmp/' + root.name + '/other.pem'
            run('clone ' + url + ' copy')
            commit('next')
            run('-C copy fetch origin')
            run('-C copy pull --ff-only')
            assert run('-C copy log -1 --format=%s') == b'next'
            run('-C copy push origin HEAD:refs/heads/webpush')
            assert fixture('-C', 'test.git', 'rev-parse', 'webpush') == run('-C copy rev-parse HEAD')
        finally:
            server.shutdown()


if __name__ == '__main__':
    verify(Path(sys.argv[1]).resolve(strict=True))
