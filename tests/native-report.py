"""Consume one successful native benchmark stream without printing it."""
from pathlib import Path
import sys

if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    runpy.run_path(str(Path(__file__).with_name('quiet.py')))['run'](__file__)

from performance import native, warm_report

if __name__ == '__main__':
    if sys.argv[1] == '--warm':
        warm_report(Path(sys.argv[2]))
    else:
        native(sys.stdin.read(), sys.argv[1] + ' ')
