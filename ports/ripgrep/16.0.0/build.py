from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / 'tools/packages'))
from rust_client import build


if __name__ == '__main__':
    import runpy
    runpy.run_path(str(Path(__file__).resolve().parents[3] / 'tools/quiet_build.py'))['quiet_build']()
    build('ripgrep-16.0.0.tar.gz',
          '17e7a1a0db80ed9618a0963c7ae4aecb8fce25c70cf7ebed514daf2b38a0d153',
          'ripgrep-16.0.0', 'rg')
