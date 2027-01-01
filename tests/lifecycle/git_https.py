"""Challenge the installed Git clients over loopback TLS with disposable credentials."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

from base64 import b64encode
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import os
from pathlib import Path
import secrets
import ssl
import subprocess
import sys
from tempfile import TemporaryDirectory
from threading import Thread
from urllib.parse import urlsplit


class Refs(BaseHTTPRequestHandler):
    def log_message(self, *_):
        pass

    def do_GET(self):
        if self.headers.get('Authorization') != self.server.expected:
            self.send_response(401)
            self.send_header('WWW-Authenticate', 'Basic realm="fixture"')
            self.end_headers()
            return
        responses = {
            '/demo.git/info/refs': b'1' * 40 + b'\trefs/heads/demo\n',
            '/demo.git/HEAD': b'ref: refs/heads/demo\n',
        }
        data = responses.get(urlsplit(self.path).path)
        if data is None:
            self.send_error(404)
            return
        self.send_response(200)
        self.send_header('Content-Type', 'text/plain')
        self.send_header('Content-Length', str(len(data)))
        self.end_headers()
        self.wfile.write(data)


def exercise(root, work, server, shell):
    from interrupt import Terminal, env_for

    secret = secrets.token_hex(12)
    server.expected = 'Basic ' + b64encode(('tester:' + secret).encode()).decode()
    url = f'https://127.0.0.1:{server.server_port}/demo.git'
    ca = f'/tmp/{work.name}/server.pem'
    command = f'git -c credential.helper= -c http.sslCAInfo={ca} ls-remote --refs {url}'
    env = env_for(root, work)
    env.update(GIT_CONFIG_GLOBAL='/dev/null', GIT_CONFIG_NOSYSTEM='1', GIT_TERMINAL_PROMPT='0')
    launcher = 'bash' if shell == 'zsh' else shell
    args = [root / 'bin' / (launcher + '.exe')]
    if shell == 'fish':
        args.extend(['-N', '-P'])
    for script, expected in [(f'git ls-remote {url}', b'certificate'), (command, b'terminal prompts disabled')]:
        if shell == 'zsh':
            script = f"zsh -f -c '{script}'"
        result = subprocess.run([*args, '-c', script], cwd=work, env=env, input=b'', capture_output=True,
                                timeout=45, creationflags=subprocess.CREATE_NO_WINDOW)
        assert result.returncode and expected in result.stderr.lower(), (shell, result.returncode, result.stderr)
    if shell == 'zsh':
        from release_gate import zsh_terminal
        term = zsh_terminal(root, work, work, f'NX{work.name}>'.encode())
    else:
        term = Terminal(root, work, shell)
    def diagnostic(label, output):
        # Never include the disposable password or its Basic authentication value.
        clean = output.replace(secret.encode(), b'[redacted]').replace(server.expected.encode(), b'[redacted]')
        return f'{shell} {label}: {clean.decode("utf-8", "replace")[-320:]!r}'

    def prompt(label):
        # Git repeats the prompt in fatal errors. Never type into the shell after a failed prompt.
        try:
            output, found = term.until(rb"fatal:[^\n]*\n|" + label + rb" for '[^']+': ?", 35)
        except TimeoutError:
            raise TimeoutError(diagnostic(label.decode(), term.pending)) from None
        if not found.startswith(label) or b'could not read ' in output:
            raise AssertionError(diagnostic(label.decode(), output))

    with term.stack:
        # Use the same isolated config for the interactive and non-interactive requests.
        if shell == 'fish':
            term.run('set -gx GIT_CONFIG_GLOBAL /dev/null; set -gx GIT_CONFIG_NOSYSTEM 1; set -gx GIT_TERMINAL_PROMPT 1')
        else:
            term.run('export GIT_CONFIG_GLOBAL=/dev/null GIT_CONFIG_NOSYSTEM=1 GIT_TERMINAL_PROMPT=1')
        for cancel in (False, True):
            term.send(command)
            prompt(b'Username')
            term.send('tester')
            prompt(b'Password')
            if cancel:
                term.write(b'\x03')
            else:
                term.send(secret)
            try:
                output = term.until(term.prompt, 30)[0]
            except TimeoutError:
                raise TimeoutError(diagnostic('return to shell', term.pending)) from None
            assert secret.encode() not in output, 'Git echoed the temporary password'
            assert (b'refs/heads/demo' in output) != cancel, (shell, cancel, output[-300:])
            status = '$status' if shell == 'fish' else '$?'
            result = term.run('echo NX-result-' + status)
            assert (b'NX-result-0' in result) != cancel, (shell, cancel, result)
            check = term.run("printf 'NX-%s\\n' echo-restored")
            assert b'NX-echo-restored' in check
        term.send('exit 0')


def check(root):
    from offline import wait_for_pool

    if not __debug__ or os.name != 'nt' or root.parent != Path.cwd() / 'build' or not root.name.startswith('pooltest-'):
        raise ValueError('Use a disposable Windows test installation')
    with TemporaryDirectory(dir=root / 'tmp', prefix='tls-') as folder:
        work = Path(folder)
        subprocess.run(['openssl', 'req', '-x509', '-newkey', 'rsa:2048', '-nodes', '-days', '1',
                        '-keyout', 'server.key', '-out', 'server.pem', '-subj', '/CN=127.0.0.1',
                        '-addext', 'subjectAltName=IP:127.0.0.1'], cwd=work, check=True, timeout=45,
                       stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(work / 'server.pem', work / 'server.key')
        (work / 'server.key').unlink()
        with ThreadingHTTPServer(('127.0.0.1', 0), Refs) as server:
            server.socket = context.wrap_socket(server.socket, server_side=True)
            thread = Thread(target=server.serve_forever)
            thread.start()
            try:
                for shell in ('fish', 'bash', 'zsh'):
                    exercise(root, work, server, shell)
            finally:
                server.shutdown()
                thread.join()
                wait_for_pool(root)


if __name__ == '__main__':
    check(Path(sys.argv[1]).resolve(strict=True))
