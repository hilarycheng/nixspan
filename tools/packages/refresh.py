"""Validate a combined release before splitting it. Never repackage an old runtime."""
from pathlib import Path
import sys

HERE = Path(__file__).resolve()


def extract(source, destination):
    # Use the lifecycle test's archive validation before changing any files.
    import importlib.util
    spec = importlib.util.spec_from_file_location('release_check', HERE.parents[2] / 'tests/lifecycle/release.py')
    check = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(check)
    return check.extract(source, destination)


if __name__ == '__main__':
    sys.exit('Reissuing an old base is disabled. Run tools/release.py build.')
