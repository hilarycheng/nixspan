"""Sign Nixspan repository files with a private key held only by the builder."""
import argparse
from hashlib import sha256
from pathlib import Path
import subprocess
import tempfile


def openssl(*args):
    return subprocess.check_output(['openssl', *args])


def prepare(directory, config, initialize, output=None):
    key = directory / 'repository.pem'
    if initialize:
        directory.mkdir(parents=True, exist_ok=True)
        with key.open('xb') as private:
            private.write(openssl('genpkey', '-algorithm', 'ED25519'))
    public = openssl('pkey', '-in', key, '-pubout', '-outform', 'DER')
    if len(public) != 44 or public[:12] != bytes.fromhex('302a300506032b6570032100'):
        raise ValueError('Expected Ed25519 key')
    if output is None:
        output = directory
    elif (directory / 'repository.pub').read_bytes() != public:
        raise ValueError('Unexpected repository public key')
    output.mkdir(parents=True, exist_ok=True)
    (output / 'repository.pub').write_bytes(public)
    (output / 'repository-key.bin').write_bytes(public[12:])
    (output / 'repository-config.bin').write_bytes(config.read_bytes())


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
    parser.add_argument('--public-dir', type=Path)
    parser.add_argument('--config', type=Path)
    parser.add_argument('items', type=Path, nargs='*')
    args = parser.parse_args()
    if args.public_dir and (not args.config or args.initialize):
        parser.error('--public-dir requires --config and an existing signing directory')
    if args.config:
        prepare(args.key_dir, args.config, args.initialize, args.public_dir)
    for path in args.items:
        sign(args.key_dir, path)
