"""Exercise the native TCP client against a temporary local peer."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

import socket
import subprocess
import sys
import threading
from pathlib import Path

root = Path(sys.argv[1]).resolve(strict=True)
if not __debug__ or root.parent != Path.cwd() / "build" or not root.name.startswith("shared."):
    raise SystemExit("Run in an isolated shared pool build")


def run(command):
    return subprocess.run([root/"bin/fish.exe", "-N", "-P", "-c", command],
                          cwd=root/"home", capture_output=True, input=b"", timeout=15,
                          creationflags=subprocess.CREATE_NO_WINDOW)


resolved = run("/bin/net-resolve")
assert resolved.returncode == 0 and b"PASS resolver" in resolved.stdout, resolved


def respond(listener):
    conn, _ = listener.accept()
    with conn:
        conn.settimeout(5)
        with conn.makefile("rb") as stream:
            assert stream.read(5) == b"ping"
        conn.sendall(b"pong")


for family, host in [(socket.AF_INET, "127.0.0.1"), (socket.AF_INET6, "::1")]:
    with socket.socket(family) as listener:
        listener.bind((host, 0))
        listener.listen()
        listener.settimeout(8)
        command = f"/bin/net-tcp {host} {listener.getsockname()[1]}"
        peer = threading.Thread(target=respond, args=(listener,))
        peer.start()
        result = run(command)
        peer.join()
        assert result.returncode == 0 and b"PASS TCP" in result.stdout, result
    refused = run(command)
    assert refused.returncode and b"errno 107" in refused.stderr, refused
