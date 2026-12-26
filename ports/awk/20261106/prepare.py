"""Generate the upstream Awk parser and dispatch table with host Bison and Make."""
from argparse import ArgumentParser
import hashlib
from pathlib import Path
import shutil
import subprocess
import tarfile
import tempfile

VERSION = '20261106'
COMMIT = '72e9b56caddb4a6f8d1405315a5183c26b8650a4'
DIGEST = 'b59f2ec3f40e7446d2ca3793c829800834faf95d929eafb623c5331238eb8c9e'
OUTPUT = Path('build/awk')
ARCHIVE = f'awk-{VERSION}.tar.gz'


def build(offline):
    OUTPUT.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=OUTPUT) as tmp:
        work = Path(tmp)
        source = OUTPUT / ARCHIVE
        if not source.exists():
            if offline:
                raise SystemExit(f'Missing {source}')
            source = work / ARCHIVE
            subprocess.run(['curl', '--proto', '=https', '--proto-redir', '=https', '-fsSL',
                            '--retry', '2', '--remove-on-error', '-o', source,
                            f'https://codeload.github.com/onetrueawk/awk/tar.gz/{COMMIT}'], check=True)
        with source.open('rb') as f:
            if hashlib.file_digest(f, 'sha256').hexdigest() != DIGEST:
                raise SystemExit(f'{ARCHIVE} failed SHA-256 verification')
            f.seek(0)
            with tarfile.open(fileobj=f) as archive:
                archive.extractall(work, filter='data')
        if source.parent == work:
            source.replace(OUTPUT / ARCHIVE)
        src = work / ('awk-' + COMMIT)
        subprocess.run(['make', '-j1', '-s', 'HOSTCC=cc', 'proctab.c'], cwd=src, check=True)
        files = ['awkgram.tab.c', 'awkgram.tab.h', 'proctab.c']
        checks = [f'{DIGEST}  {ARCHIVE}']
        for name in files:
            checks.append(f'{hashlib.sha256((src / name).read_bytes()).hexdigest()}  {name}')
            shutil.copyfile(src / name, work / name)
        (work / 'generated.sha256').write_text('\n'.join(checks) + '\n', encoding='ascii')
        for name in files + ['generated.sha256']:
            (work / name).replace(OUTPUT / name)
    print(f'Awk {VERSION} parser and command table are ready in {OUTPUT}')


if __name__ == '__main__':
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('--offline', action='store_true')
    build(parser.parse_args().offline)
