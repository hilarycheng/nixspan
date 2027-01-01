"""Check the staged Telnet client's output pipe against one-shot loopback peers."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[1] / 'tests/quiet.py'))['run'](__file__)

import argparse
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import socket
import subprocess


def banner(stream):
    data = bytearray()
    while len(data) < 4096:
        line = stream.readline(4096 - len(data))
        if not line:
            break
        data.extend(line)
        if b'PEER_READY' in line:
            if data.startswith(b'Connected to 127.0.0.1') and b'EOF on read' not in data:
                return
            break
    raise RuntimeError(f'Unexpected banner {data[:160]!r}')


def check(command, close_reader):
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as listener:
        listener.bind(('127.0.0.1', 0))
        listener.listen(1)
        listener.settimeout(30)
        # Hold stdin open. The remote peer withholds the rest of its
        # response until we have read the banner from the pipe.
        argv = [*command, '127.0.0.1', str(listener.getsockname()[1])]
        with ThreadPoolExecutor(1) as worker, subprocess.Popen(
            argv, stdin=subprocess.PIPE, stdout=subprocess.PIPE
        ) as child:
            try:
                peer, _ = listener.accept()
                with peer:
                    peer.settimeout(10)
                    peer.sendall(b'\xff\xfb\x03\xff\xfb\x01PEER_READY\r\n')
                    worker.submit(banner, child.stdout).result(timeout=10)
                    reply = bytearray()
                    while len(reply) < 256:
                        block = peer.recv(256 - len(reply))
                        if not block:
                            raise RuntimeError('Peer closed before negotiation')
                        reply.extend(block)
                        if b'\xff\xfd\x03' in reply and b'\xff\xfd\x01' in reply:
                            break
                    else:
                        raise RuntimeError('Missing Telnet acknowledgements')
                    if close_reader:
                        child.stdout.close()
                        # The write must fail while the remote peer stays open.
                        peer.sendall(b'READER_CLOSED\r\n')
                        if child.wait(timeout=10) != 1:
                            raise RuntimeError(f'Closed reader status {child.returncode}')
                    else:
                        payload = b''.join(f'{i:04d}'.encode('ascii') + b'A' * 252 + b'\r\n' for i in range(193))
                        reading = worker.submit(child.stdout.read, 65536)
                        prefix = b'\x1b[32mANSI\x1b[0m\xff'
                        peer.sendall(prefix)
                        peer.sendall(b'\xff\xff\xfa\x18hidden\xff\xf0' + payload)
                        peer.shutdown(socket.SHUT_WR)
                        data = reading.result(timeout=10)
                        if child.wait(timeout=10) or data != prefix + payload + b'EOF on read from foreign host\r\n':
                            raise RuntimeError(f'Unexpected output, {len(data)} bytes, status {child.returncode}')
            finally:
                if child.poll() is None:
                    child.kill()
                    child.wait(timeout=10)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('image', type=Path)
    parser.add_argument('--wine', help='Wine executable on a Linux host')
    args = parser.parse_args()
    launcher = ([args.wine] if args.wine else []) + [str(args.image.resolve(strict=True))]
    check(launcher, False)
    check(launcher, True)
