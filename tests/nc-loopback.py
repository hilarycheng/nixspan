"""Check the staged nc client with a one-shot IPv4 loopback peer."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[1] / 'tests/quiet.py'))['run'](__file__)

from argparse import ArgumentParser
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from tempfile import TemporaryFile
import socket
import subprocess


def exchange(listener, request, response):
    conn, _ = listener.accept()
    with conn:
        conn.settimeout(10)
        data = bytearray()
        while len(data) <= len(request):
            block = conn.recv(min(16384, len(request) + 1 - len(data)))
            if not block:
                break
            data.extend(block)
        if data != request:
            raise RuntimeError(f'Invalid request of {len(data)} bytes')
        # Send nothing until nc propagates stdin EOF to the socket.
        conn.sendall(response)
        conn.shutdown(socket.SHUT_WR)


def check(command):
    request = b'A\x00\r\n\x1aZ\n' + bytes(range(256)) * 512
    response = b'REPLY\0' + bytes(reversed(range(256))) * 513 + b'\n'
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as listener:
        if hasattr(socket, 'SO_EXCLUSIVEADDRUSE'):
            listener.setsockopt(socket.SOL_SOCKET, socket.SO_EXCLUSIVEADDRUSE, 1)
        listener.bind(('127.0.0.1', 0))
        argv = [*command, '127.0.0.1', str(listener.getsockname()[1])]
        # Reserve the address without listening. The client must report a failure.
        denied = subprocess.run(argv, stdin=subprocess.DEVNULL, capture_output=True, timeout=30)
        if denied.returncode != 1 or denied.stdout or not denied.stderr:
            raise RuntimeError(f'Unexpected refused connection status {denied.returncode}')
        listener.listen(1)
        listener.settimeout(30)
        with ThreadPoolExecutor(1) as worker:
            peer = worker.submit(exchange, listener, request, response)
            # Wine can read an inherited Unix pipe but its PeekNamedPipe can fail.
            # Use a regular input file here. The shell checks cover Windows pipes.
            with TemporaryFile() as stream:
                stream.write(request)
                stream.seek(0)
                child = subprocess.run(argv, stdin=stream, capture_output=True, timeout=30)
            peer.result(timeout=15)
        if child.returncode or child.stdout != response or child.stderr:
            raise RuntimeError(f'Invalid response of {len(child.stdout)} bytes, status {child.returncode}')


if __name__ == '__main__':
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('image', type=Path)
    parser.add_argument('--wine', help='Wine executable on a Linux host')
    args = parser.parse_args()
    launcher = ([args.wine] if args.wine else []) + [str(args.image.resolve(strict=True))]
    check(launcher)
