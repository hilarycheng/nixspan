from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / 'tools/packages'))
from rust_client import build


if __name__ == '__main__':
    import runpy
    runpy.run_path(str(Path(__file__).resolve().parents[3] / 'tools/quiet_build.py'))['quiet_build']()
    build('rust-fd-find_10.5.2.orig.tar.gz',
          'f7e6acb754467c87dddb589ea068a0b07249da8b99231fec1c329419c9cfc72e',
          'fd-find-10.5.2', 'fd')
