"""Export a minimal installation and its signed offline repo as two Windows ZIPs."""
import json
from pathlib import Path
import shutil
import sys
from tempfile import TemporaryDirectory

HERE = Path(__file__).resolve()
sys.path.insert(0, str(HERE.parent))
from refresh import extract
from offline import run, wait_for_pool
from release import KEY, bundle, checksum
from store import Repository


def split(source, target):
    if (not __debug__ or source.parent != Path.cwd() / 'build' or target.parent != source.parent
            or not all(p.name.startswith('releases-') for p in (source, target)) or target.exists()):
        raise ValueError('Use an existing and a new build/releases-* directory')
    with TemporaryDirectory(dir='build', prefix='split-') as scratch:
        work = Path(scratch)
        root = extract(source, work)
        output = work / 'output'
        output.mkdir()
        # pacman authenticates the sync DB even for local queries. Seed a
        # signed, empty catalogue so the base is useful before extraction.
        sync = root / 'var/lib/pacman/sync/nixspan.db'
        if checksum(sync) != checksum(root / 'repo/nixspan.db'):
            raise ValueError('The initial sync database does not match the repository')
        if (KEY / 'repository.pub').read_bytes() != (root / 'etc/pacman.d/repository.pub').read_bytes():
            raise ValueError('The signing key does not match this base')
        # Fish also calls uname while rendering a failed command's status.
        # Install the entire signed package, with real pacman ownership.
        try:
            run(root, 'pacman -S --noconfirm coreutils', b'installing coreutils')
            run(root, 'pacman -Qo /bin/uname.exe', b'owned by coreutils')
        finally:
            wait_for_pool(root)
        for name in ('var/cache/pacman/pkg', 'var/log', 'tmp'):
            (root / name).rename(work / Path(name).name)
            (root / name).mkdir()
        manifest = root / 'manifest.json'
        report = json.loads(manifest.read_bytes())
        report['preinstalled'] = sorted([*report['base'], 'coreutils'])
        manifest.write_bytes((json.dumps(report, indent=2, sort_keys=True) + '\n').encode())
        repo = work / 'repo'
        (root / 'repo').rename(repo)
        empty = Repository(root / 'repo', KEY).database()
        if (repo / 'proofs' / (checksum(empty) + '.sig')).exists():
            raise ValueError('The two archives must not overlap')
        empty.replace(sync)
        # Only replace unowned defaults. Leave the signed Fish package intact.
        for name, template in [('START.txt', 'START-split.txt'), ('fish.cmd', 'fish.cmd')]:
            content = (HERE.parent / 'base' / template).read_text(encoding='utf-8')
            (root / name).write_bytes(content.replace('\n', '\r\n').encode())
        bundle(root, output / 'nixspan-base-windows-x64.zip', '')
        bundle(repo, output / 'nixspan-repo-windows-x64.zip', 'repo')
        shutil.copyfile(root / 'manifest.json', output / 'manifest.json')
        sums = ''.join(checksum(p) + '  ' + p.name + '\n' for p in sorted(output.iterdir()))
        (output / 'SHA256SUMS').write_bytes(sums.encode())
        output.rename(target)


if __name__ == '__main__':
    split(Path(sys.argv[1]).resolve(strict=True), Path(sys.argv[2]).resolve())
