"""Check every Native libc declaration, including bindings unused by the probe."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

from pathlib import Path
import re
import sys

root = Path(__file__).resolve().parents[2] / 'src/rust/native-libc'
exports = {line.split()[-1] for line in sys.stdin if line.strip()}
required = set()
for source in root.glob('*.rs'):
    text = source.read_text(encoding='utf-8')
    functions = re.findall(r'(?:#\[link_name\s*=\s*"([^"]+)"\]\s*)?pub fn (\w+)\(', text)
    required.update(link or name for link, name in functions)
if not required or required - exports:
    raise SystemExit(f'Missing Native SDK exports: {sorted(required - exports)}')
print(f'Checked {len(required)} Native SDK symbols')
