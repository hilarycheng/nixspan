"""Compare the pinned upstream BIN list with the actual target recipe."""
import hashlib
from pathlib import Path
import re
import tarfile

port = Path(__file__).resolve().parent
root = port.parents[2]
recipe = (port / 'build.sh').read_text()
digest = re.search(r'local hash=([0-9a-f]{64})', recipe)[1]
with (root / 'build/upstream/sbase-0.1.tar.gz').open('rb') as src:
    if hashlib.file_digest(src, 'sha256').hexdigest() != digest:
        raise SystemExit('sbase archive SHA-256 mismatch')
    src.seek(0)
    with tarfile.open(fileobj=src) as tar:
        make = tar.extractfile('sbase-0.1/Makefile').read().decode()
bins = re.search(r'^BIN\s*=(.*)$', make.replace('\\\n', ' '), re.M)[1].split()
built = re.search(r'sbase_programs=\(([^)]+)\)', recipe)[1].split()
local = {name for group in re.findall(r"^        ([a-z0-9_|]+)\) echo ",recipe,re.M)
         for name in group.split("|")}
if set(built) - set(bins) - local or len(set(bins)) != len(bins) or len(set(built)) != len(built):
    raise SystemExit('Unexpected or duplicate tool')
missing = sorted(set(bins) - set(built))
print(f'{len(bins)-len(missing)} of {len(bins)} commands available, {len(missing)} missing')
print(f'{len(built)} packaged, including {len(set(built) & local)} local implementations or adapters')
for i in range(0, len(missing), 8):
    print(' '.join(missing[i:i+8]))
