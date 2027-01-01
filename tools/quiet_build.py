"""Capture standalone Python build output. Nested builds share their parent's log."""
import os
import subprocess
import sys
import tempfile


def quiet_build():
    if os.environ.get('NX_BUILD_STREAM') == '1':
        return
    with tempfile.TemporaryFile() as log:
        result = subprocess.run([sys.executable, '-B', *sys.argv], stdout=log, stderr=subprocess.STDOUT,
                                env=dict(os.environ, NX_BUILD_STREAM='1'))
        if result.returncode:
            log.seek(max(0, log.tell() - 4096))
            lines = log.read().decode(errors='replace').strip().splitlines()
            reason = lines[-1][:180] if lines else ''
            print(f'ERROR {sys.argv[0]} ({result.returncode}) {reason}', file=sys.stderr)
        sys.exit(result.returncode)
