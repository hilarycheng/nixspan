"""Reuse packages from a trusted release made by this builder, checking each signature first."""
from hashlib import file_digest
from pathlib import Path
import shutil
import sys
import tarfile
from tempfile import TemporaryDirectory
from zipfile import ZipFile

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent / 'cross')]
from sign import openssl
from store import ARCH, safe_target
from pair import verify


def verified(path, key):
    with path.open('rb') as file:
        digest = file_digest(file, 'sha256')
    proof = path.parent / 'proofs' / (digest.hexdigest() + '.sig')
    with TemporaryDirectory(dir=key) as work:
        message = Path(work) / 'message'
        message.write_bytes(b'nixspan-v1\0' + path.name.encode('ascii') + b'\0' + digest.digest())
        openssl('pkeyutl', '-verify', '-pubin', '-keyform', 'DER', '-inkey', key / 'repository.pub',
                '-rawin', '-in', message, '-sigfile', proof)
    return digest.hexdigest(), proof


def records(path, key, previous_proofs=None):
    database = path / 'nixspan.db'
    _, proof = verified(database, key)
    # The client authenticates its installed sync DB before fetching the new one.
    # Carry just that verified proof across a complete repository replacement.
    if previous_proofs is not None:
        shutil.copyfile(proof, previous_proofs / proof.name)
    with tarfile.open(database) as tar:
        for item in tar:
            if item.isdir():
                continue
            if not item.isfile() or not item.name.endswith('/desc'):
                raise ValueError(item.name)
            record = {}
            for field in tar.extractfile(item).read().decode().strip().split('\n\n'):
                name, value = field.split('\n', 1)
                name = name.strip('%')
                record[name] = int(value) if name in ('CSIZE', 'ISIZE', 'BUILDDATE') else value
            if record['ARCH'] != ARCH or record['FILENAME'] != (
                    record['NAME'] + '-' + record['VERSION'] + '-' + ARCH + '.pkg.tar.gz'):
                raise ValueError(item.name)
            safe_target('usr/' + record['FILENAME'])
            yield record


def reuse(source, repo, work, replace, prefix=None, *, abi=None):
    """Import signed archives and audit their images alongside newly built ones."""
    base = prefix is not None
    archive, folder = (('nixspan-bootstrap-packages.zip', 'bootstrap') if base
                       else ('nixspan-windows-x64.zip', 'nixspan/repo'))
    cache = work / ('old-base' if base else 'old-repo')
    with ZipFile(source / archive) as previous:
        for item in previous.infolist():
            if not item.filename.startswith(folder + '/') or item.is_dir():
                continue
            safe_target('usr/' + item.filename)
            previous.extract(item, cache)
    cache /= folder
    signatures = repo.path / 'proofs'
    signatures.mkdir(exist_ok=True)
    for record in records(cache, repo.key, None if base else signatures):
        name = record['NAME']
        if name in replace:
            continue
        if name in repo.records:
            raise ValueError(name)
        pkg = cache / record['FILENAME']
        sha, proof = verified(pkg, repo.key)
        if sha != record['SHA256SUM'] or pkg.stat().st_size != record['CSIZE']:
            raise ValueError(pkg)
        dependencies = record.get('DEPENDS', '').splitlines()
        # Only migrate the known compatible 1-4 release. Earlier runtimes
        # may have incompatible mailbox layouts. Sign the updated metadata.
        legacy = 'nixspan-runtime=1-4'
        migrate = abi == 'nixspan-sdk-abi=1' and legacy in dependencies
        files = {}
        with tarfile.open(pkg) as tar:
            for entry in tar:
                if entry.isdir() or entry.name == '.PKGINFO':
                    continue
                target = safe_target(entry.name)
                ident = target.lower()
                if not entry.isfile() or ident in repo.owners:
                    raise ValueError(entry.name)
                if not migrate:
                    repo.owners[ident] = name
                image = ident.endswith(('.dll', '.exe'))
                if not base and not image and not migrate:
                    continue
                file = (prefix if base else work / 'audit') / target
                file.parent.mkdir(exist_ok=True, parents=True)
                with file.open('xb') as dest:
                    shutil.copyfileobj(tar.extractfile(entry), dest)
                files[target] = file
                if image and not migrate:
                    repo.images[ident] = file
        if migrate:
            version, revision = record['VERSION'].rsplit('-', 1)
            repo.add(name, f'{version}-{int(revision) + 1}', record['DESC'], record['LICENSE'], files,
                     [abi if item == legacy else item for item in dependencies],
                     record.get('PROVIDES', '').splitlines(),
                     replaces=record.get('REPLACES', '').splitlines(),
                     conflicts=record.get('CONFLICTS', '').splitlines())
            yield name, files
            continue
        for target, file in files.items():
            if target.endswith('.nx.dll'):
                verify(files[target[:-7] + '.exe'], file)
        pkg.rename(repo.path / pkg.name)
        proof.rename(signatures / proof.name)
        repo.records[name] = record
        yield name, files
