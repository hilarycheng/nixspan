"""Run a Native worker through the authenticated launcher and loopback only."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

from pathlib import Path
import socket
import subprocess
import sys
import threading
import time

root = Path(sys.argv[1]).resolve(strict=True)
if root.parent != Path("build/clang").resolve() or not root.name.startswith("session."):
    raise SystemExit("Expected a private ABI test prefix")
launcher = root / 'bin/bash.exe'
with socket.socket() as listener:
    listener.bind(('127.0.0.1', 0))
    listener.listen(1)
    listener.settimeout(20)

    def respond():
        try:
            with listener.accept()[0] as stream:
                stream.sendall(b'hello')
                stream.settimeout(10)
                stream.recv(1)
        except OSError:
            pass

    threading.Thread(target=respond, daemon=True).start()
    result = subprocess.run([launcher, '-c', str(listener.getsockname()[1])],
                            input=b'', capture_output=True, timeout=25, cwd=root / 'home')
    sys.stdout.buffer.write(result.stdout)
    sys.stderr.buffer.write(result.stderr)
# A managed pool stops when the last launcher exits. Let it release its images.
for _ in range(200):
    try:
        (root / 'bin/nxpool.exe').unlink()
        break
    except PermissionError:
        time.sleep(0.05)
if result.returncode or result.stdout.count(b'PASS ') != 5:
    raise SystemExit(f'Native worker probe failed ({result.returncode})')
