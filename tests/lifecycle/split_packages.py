"""Exercise the two downloadable ZIPs using a fresh Windows prefix and temporary SSH keys."""
import json
from pathlib import Path
import runpy
import subprocess
import sys
from tempfile import TemporaryDirectory
from zipfile import ZipFile

HERE = Path(__file__).resolve()
sys.path[:0] = [str(HERE.parents[2] / 'tools/packages'), str(HERE.parent)]
from preinstall import installation
from release import checksum
from offline import launch, run
from zsh import launcher


def reject(root, command, reason):
    with launch(root, 'fish', command) as proc:
        out, err = proc.communicate(b'', timeout=60)
        assert proc.returncode == 1 and reason in out + err, (command, proc.returncode, out, err)
    assert not (root / 'var/lib/pacman/db.lck').exists()
    print('PASS refused', command, flush=True)


def first_listing(root, packages):
    prompt = subprocess.run(['cmd.exe', '/d', '/c', 'fish.cmd'], cwd=root,
                            input=b'pacman -Sl\nexit $status\n', capture_output=True,
                            creationflags=subprocess.CREATE_NO_WINDOW, timeout=45)
    assert prompt.returncode == 0, (prompt.returncode, prompt.stdout[:400], prompt.stderr[:400])
    rows = [line.split()[:3] for line in prompt.stdout.decode().splitlines() if line.startswith('nixspan ')]
    expected = sorted(['nixspan', name, info['VERSION']] for name, info in packages.items())
    assert sorted(rows) == expected, (len(rows), prompt.stdout[:400], prompt.stderr[:400])
    print('PASS fish.cmd first command pacman -Sl lists', len(rows), 'packages', flush=True)


def check(folder):
    base = folder / 'nixspan-base-windows-x64.zip'
    repo = folder / 'nixspan-repo-windows-x64.zip'
    manifest = folder / 'manifest.json'
    hashes = dict(line.split()[::-1] for line in (folder / 'SHA256SUMS').read_text().splitlines())
    assert hashes == {p.name: checksum(p) for p in (base, repo, manifest)}
    report = json.loads(manifest.read_bytes())
    packages = report['packages']
    assert set(report['base']) == {'nixspan-runtime', 'pacman', 'fish', 'bash'}
    assert set(report['preinstalled']) == set(report['base']) | {'coreutils'}
    records = report['base'] | packages
    expected = {name + ' ' + records[name]['VERSION'] for name in report['preinstalled']}
    with TemporaryDirectory(dir='build') as tmp, ZipFile(base) as archive, installation(archive, Path(tmp), flat=True) as root:
        sync = root / 'var/lib/pacman/sync/nixspan.db'
        assert not (root / 'repo/nixspan.db').exists()
        assert checksum(sync) == report['database_sha256']
        db_proof = root / 'repo/proofs' / (report['database_sha256'] + '.sig')
        assert db_proof.is_file()
        assert not list(root.rglob('*.pkg.tar.gz'))
        assert (root / 'manifest.json').read_bytes() == manifest.read_bytes()
        assert set(run(root, 'pacman -Q').decode().splitlines()) == expected
        missing = subprocess.run(['cmd.exe', '/d', '/c', 'zsh.cmd'], cwd=root, input=b'', capture_output=True,
                                 creationflags=subprocess.CREATE_NO_WINDOW, timeout=10)
        assert missing.returncode == 1 and b'pacman -S zsh' in missing.stderr, missing
        run(root, 'pacman -Qo /bin/ls.exe', b'owned by coreutils')
        run(root, 'pacman -Qo /bin/uname.exe', b'owned by coreutils')
        for shell in ('fish', 'bash'):
            run(root, 'ls -la', b'.bashrc', shell=shell)
            run(root, 'uname', b'Windows_NT', shell=shell)
            run(root, 'mkdir trial && cd trial && pwd && echo ok > a && cp a b && mv b c '
                      '&& cat c && rm a c && cd .. && rmdir trial', b'ok', shell=shell)
        # A failed command makes Fish render its status through a separate
        # signal helper. A successful initial prompt alone misses this path.
        prompt = subprocess.run(['cmd.exe', '/d', '/c', 'fish.cmd'], cwd=root,
                                input=b'ls -la\necho LS-$status\nfalse; fish_prompt\nuname\nexit\n', capture_output=True,
                                creationflags=subprocess.CREATE_NO_WINDOW, timeout=30)
        assert not prompt.returncode and all(s in prompt.stdout for s in (b'LS-0', b'.bashrc', b'Windows_NT'))
        assert b'Unknown command' not in (
            prompt.stdout + prompt.stderr), (prompt.returncode, prompt.stdout[:400], prompt.stderr[:400])
        print('PASS standalone Fish, coreutils and error prompt', flush=True)
        user = root / 'home/keep.txt'
        user.write_bytes(b'personal data')
        with ZipFile(repo) as store:
            assert all(n.startswith('repo/') and '..' not in Path(n).parts for n in store.namelist())
            assert store.testzip() is None
            for item in store.infolist():
                if not item.is_dir():
                    dest = root / item.filename
                    dest.parent.mkdir(exist_ok=True, parents=True)
                    with dest.open('xb') as file:
                        file.write(store.read(item))
        for pkg in packages.values():
            assert checksum(root / 'repo' / pkg['FILENAME']) == pkg['SHA256SUM']
        first_listing(root, packages)
        assert checksum(sync) == report['database_sha256']
        assert set(run(root, 'pacman -Slq', shell='bash').decode().splitlines()) == set(packages)
        run(root, 'pacman -Ss git', b'nixspan/git')
        run(root, 'pacman -Si htop', b'htop')
        run(root, 'pacman -S --noconfirm zsh', b'installing zsh')
        launcher(root, 'zsh')
        run(root, 'pacman -R --noconfirm zsh', b'removing zsh')
        backup = db_proof.rename(Path(tmp) / 'missing-db.sig')
        try:
            reject(root, 'pacman -Sl', b'unable to authenticate')
        finally:
            backup.rename(db_proof)
        proof = root / 'repo/proofs' / (packages['htop']['SHA256SUM'] + '.sig')
        backup = proof.rename(Path(tmp) / 'missing.sig')
        try:
            reject(root, 'pacman -S --noconfirm htop', b'unable to authenticate')
        finally:
            backup.rename(proof)
        assert set(run(root, 'pacman -Q').decode().splitlines()) == expected
        run(root, 'pacman -S --noconfirm git htop', b'installing openssh')
        run(root, 'pacman -Qo /bin/htop.exe', b'owned by htop')
        run(root, 'pacman -Sy', b'Synchronizing')
        assert checksum(sync) == report['database_sha256']
        reject(root, 'pacman -R --noconfirm openssh', b'dependency')
        run(root, 'pacman -R --noconfirm htop', b'removing htop', shell='bash')
        for name in ('bin/htop.exe', 'bin/htop.nx.dll', 'ports/htop.exe'):
            assert not (root / name).exists(), name
        # Exercise the remaining installation after removing another package.
        verify = runpy.run_path(str(HERE.parents[2] / 'ports/openssh/10.6p2/verify.py'))['verify']
        for shell in ('fish', 'bash'):
            verify(root, shell)
        run(root, 'pacman -S --noconfirm htop', b'installing htop', shell='bash')
        run(root, 'pacman -Q htop', b'htop ')
        run(root, 'pacman -R --noconfirm git htop', b'removing git')
        run(root, 'ssh -G -T -F /dev/null localhost', b'hostname localhost')
        run(root, 'pacman -R --noconfirm openssh ca-certificates', b'removing openssh')
        assert set(run(root, 'pacman -Q', shell='bash').decode().splitlines()) == expected
        # Explicitly installed OpenSSH must survive recursive removal of Git.
        run(root, 'pacman -S --noconfirm openssh', b'installing openssh', shell='bash')
        run(root, 'pacman -S --noconfirm git', b'installing git', shell='bash')
        run(root, 'pacman -Rs --noconfirm git', b'removing git')
        keep = 'openssh ' + packages['openssh']['VERSION']
        assert set(run(root, 'pacman -Q').decode().splitlines()) == expected | {keep}
        run(root, 'pacman -R --noconfirm openssh', b'removing openssh')
        assert set(run(root, 'pacman -Q').decode().splitlines()) == expected
        assert user.read_bytes() == b'personal data'
        assert not (root / 'var/lib/pacman/db.lck').exists()
        print('PASS restored base and preserved personal files', flush=True)


if __name__ == '__main__':
    folder = Path(sys.argv[1]).resolve(strict=True)
    if not __debug__ or folder.parent != Path.cwd() / 'build' or not folder.name.startswith('releases-'):
        sys.exit('Use a split release under build/releases-* with assertions enabled')
    check(folder)
