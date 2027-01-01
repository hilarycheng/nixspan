"""Check CPython's default TLS verification with a short-lived loopback certificate."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

from pathlib import Path
import socket
import ssl
import subprocess
import sys
from tempfile import TemporaryDirectory
from threading import Thread

sys.path.insert(0, str(Path(__file__).resolve().parent))
from interrupt import env_for


def exercise(root, shell):
    with TemporaryDirectory(dir=root / 'tmp', prefix='python tls ') as tmp:
        work = Path(tmp)
        openssl = Path('C:/msys64/usr/bin/openssl.exe')
        subprocess.run([openssl, 'req', '-x509', '-newkey', 'rsa:2048', '-nodes',
                        '-keyout', 'key.pem', '-out', 'cert.pem', '-days', '1', '-subj', '/CN=localhost',
                        '-addext', 'subjectAltName=DNS:localhost', '-addext', 'basicConstraints=critical,CA:TRUE',
                        '-addext', 'keyUsage=critical,digitalSignature,keyCertSign,keyEncipherment'],
                       cwd=work, timeout=45, capture_output=True, check=True)
        server_context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        server_context.load_cert_chain(work / 'cert.pem', work / 'key.pem')
        (work / 'key.pem').unlink()
        for mode in ('trusted', 'untrusted', 'wrong-name'):
            status = []
            with socket.socket() as listener:
                listener.setsockopt(socket.SOL_SOCKET, socket.SO_EXCLUSIVEADDRUSE, 1)
                listener.bind(('127.0.0.1', 0))
                listener.listen(1)
                listener.settimeout(18)

                def serve():
                    try:
                        with listener.accept()[0] as incoming:
                            incoming.settimeout(12)
                            with server_context.wrap_socket(incoming, server_side=True) as conn:
                                if conn.recv(8) == b'probe':
                                    conn.sendall(b'OK')
                                    status.append('exchanged')
                    except (ssl.SSLError, ConnectionResetError):
                        # Winsock may deliver a reset before the TLS alert. Require the
                        # exact certificate verification failure from the client below.
                        status.append('rejected')
                    except OSError as exc:
                        status.append(str(exc))

                host = 'wrong.test' if mode == 'wrong-name' else 'localhost'
                code = f"""import socket, ssl
context = ssl.create_default_context(cafile={'None' if mode == 'untrusted' else repr('cert.pem')})
with socket.create_connection(('127.0.0.1', {listener.getsockname()[1]}), timeout=10) as raw:
    try:
        with context.wrap_socket(raw, server_hostname={host!r}) as tls:
            tls.sendall(b'probe')
            assert tls.recv(2) == b'OK'
            print('exchanged')
    except ssl.SSLCertVerificationError as error:
        print('rejected', error.verify_code)
"""
                (work / 'probe.py').write_bytes(code.encode())
                thread = Thread(target=serve)
                thread.start()
                try:
                    opts = ['-N', '-P'] if shell == 'fish' else []
                    client = subprocess.run([root / 'bin' / (shell + '.exe'), *opts, '-c', 'python3 -B probe.py'],
                                            env=env_for(root, work), cwd=work, timeout=35, input=b'',
                                            creationflags=subprocess.CREATE_NO_WINDOW, capture_output=True)
                finally:
                    thread.join(32)
                expected = {'trusted': b'exchanged', 'untrusted': b'rejected 18', 'wrong-name': b'rejected 62'}
                if (thread.is_alive() or client.returncode or client.stderr or
                        client.stdout.strip() != expected[mode] or
                        status != (['exchanged'] if mode == 'trusted' else ['rejected'])):
                    raise AssertionError((shell, mode, status, client.returncode, client.stdout, client.stderr))


if __name__ == '__main__':
    prefix = Path(sys.argv[1]).resolve(strict=True)
    if not __debug__ or prefix.parent != Path.cwd() / 'build' or not prefix.name.startswith('pooltest-'):
        sys.exit('Use a disposable test installation under build')
    for name in ('fish', 'bash'):
        exercise(prefix, name)
