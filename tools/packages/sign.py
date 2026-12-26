"""Sign Nixspan repository files with a private key held only by the builder."""
import argparse
from hashlib import sha256
from pathlib import Path
import subprocess
import tempfile


def openssl(*args):
    return subprocess.check_output(['openssl', *args])


def prepare(directory, config, initialize):
    directory.mkdir(parents=True, exist_ok=True)
    key = directory / 'repository.pem'
    if initialize:
        with key.open('xb') as output:
            output.write(openssl('genpkey', '-algorithm', 'ED25519'))
    public = openssl('pkey', '-in', key, '-pubout', '-outform', 'DER')
    if len(public) != 44 or public[:12] != bytes.fromhex('302a300506032b6570032100'):
        raise ValueError('Expected Ed25519 key')
    (directory / 'repository.pub').write_bytes(public)
    with (directory / 'repository.h').open('w', encoding='ascii', newline='\n') as header:
        for name, value in [('repository_key', public[12:]), ('repository_config', config.read_bytes())]:
            header.write('static const unsigned char ' + name + '[] = {')
            header.write(','.join(str(x) for x in value))
            header.write('};\n')


def sign(directory, item):
    with item.open('rb') as source:
        digest = sha256()
        for block in iter(lambda: source.read(1024 * 1024), b''):
            digest.update(block)
    # Bind both the repository filename and its contents. Keep old database
    # proofs usable until the next successful refresh.
    message = b'nixspan-v1\0' + item.name.encode('ascii') + b'\0' + digest.digest()
    with tempfile.TemporaryDirectory(dir=directory) as scratch:
        data = Path(scratch, 'message')
        data.write_bytes(message)
        signature = openssl('pkeyutl', '-sign', '-rawin', '-inkey', directory / 'repository.pem', '-in', data)
    if len(signature) != 64:
        raise ValueError('Expected Ed25519 signature')
    proofs = item.parent / 'proofs'
    proofs.mkdir(exist_ok=True)
    (proofs / (digest.hexdigest() + '.sig')).write_bytes(signature)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--key-dir', type=Path, required=True)
    parser.add_argument('--initialize', action='store_true')
    parser.add_argument('--config', type=Path)
    parser.add_argument('items', type=Path, nargs='*')
    args = parser.parse_args()
    if args.config:
        prepare(args.key_dir, args.config, args.initialize)
    for path in args.items:
        sign(args.key_dir, path)
