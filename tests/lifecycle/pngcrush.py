"""Compare decoded pixels, transparency and metadata after PNG optimization."""
if __name__ == '__main__' and '_nx_quiet' not in globals():
    import runpy
    from pathlib import Path
    runpy.run_path(str(Path(__file__).resolve().parents[2] / 'tests/quiet.py'))['run'](__file__)

import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import zlib

SIGNATURE = b'\x89PNG\r\n\x1a\n'
TEXT = b'Comment\0Nixspan lossless PNG test'


def chunk(kind, data):
    return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))


def image(palette):
    header = struct.pack('>IIBBBBB', 24, 13, 8, 3 if palette else 6, 0, 0, 0)
    colors = [bytes(c) for c in [(0, 80, 255, 0), (19, 132, 27, 64), (203, 20, 42, 255)]]
    data = SIGNATURE + chunk(b'IHDR', header)
    if palette:
        data += chunk(b'PLTE', b''.join(c[:3] for c in colors))
        data += chunk(b'tRNS', bytes(c[3] for c in colors))
    data += chunk(b'tEXt', TEXT)
    rows = bytearray()
    for y in range(13):
        rows.append(0)
        for x in range(24):
            i = (x + y // 2) % len(colors)
            rows.extend(bytes([i]) if palette else colors[i])
    return data + chunk(b'IDAT', zlib.compress(rows, 0)) + chunk(b'IEND', b'')


def decode(data):
    assert data.startswith(SIGNATURE)
    offset = len(SIGNATURE)
    chunks = {}
    while offset < len(data):
        size, kind = struct.unpack_from('>I4s', data, offset)
        part = data[offset + 8:offset + 8 + size]
        assert data[offset:offset + 12 + size] == chunk(kind, part)
        chunks.setdefault(kind, bytearray()).extend(part)
        offset += 12 + size
    assert offset == len(data) and kind == b'IEND' and chunks[b'tEXt'] == TEXT
    w, h, depth, color, compress, method, interlace = struct.unpack('>IIBBBBB', chunks[b'IHDR'])
    assert (w, h, depth, compress, method, interlace) == (24, 13, 8, 0, 0, 0)
    bpp = {3: 1, 6: 4}[color]
    source = zlib.decompress(chunks[b'IDAT'])
    stride = w * bpp
    assert len(source) == (stride + 1) * h
    prev = bytearray(stride)
    pixels = bytearray()
    for start in range(0, len(source), stride + 1):
        row = bytearray(source[start + 1:start + stride + 1])
        for i in range(stride):
            a = row[i - bpp] if i >= bpp else 0
            b = prev[i]
            c = prev[i - bpp] if i >= bpp else 0
            paeth = min((a, b, c), key=lambda p: abs(a + b - c - p))
            row[i] = (row[i] + (0, a, b, (a + b) // 2, paeth)[source[start]]) % 256
        if color == 6:
            pixels.extend(row)
        else:
            for index in row:
                pixels.extend(chunks[b'PLTE'][3 * index:3 * index + 3])
                alpha = chunks[b'tRNS']
                pixels.append(alpha[index] if index < len(alpha) else 255)
        prev = row
    return pixels


def test(root, shell, palette):
    with tempfile.TemporaryDirectory(dir=root / 'tmp') as tmp:
        env = {k: v for k, v in os.environ.items()
               if k.upper() in ('SYSTEMROOT', 'WINDIR', 'SYSTEMDRIVE', 'USERNAME', 'COMSPEC')}
        env.update(PATH='/bin', TERM='xterm-256color', TEMP=tmp, TMP=tmp)
        args = [root / 'bin' / (shell + '.exe')]
        if shell == 'fish':
            args.extend(['-N', '-P'])
        original = Path(tmp) / 'before edit.png'
        optimized = Path(tmp) / 'after edit.png'
        data = image(palette)
        original.write_bytes(data)
        cmd = "pngcrush -q -noreduce -force 'before edit.png' 'after edit.png'"
        result = subprocess.run([*args, '-c', cmd], cwd=tmp, env=env, input=b'', capture_output=True,
                                timeout=30, creationflags=subprocess.CREATE_NO_WINDOW)
        assert result.returncode == 0, (shell, result.returncode, result.stderr[-350:])
        assert original.read_bytes() == data
        output = optimized.read_bytes()
        assert len(output) < len(data) and decode(data) == decode(output)
        optimized.unlink()
        truncated = data[:len(data) // 2]
        original.write_bytes(truncated)
        bad = subprocess.run([*args, '-c', cmd], cwd=tmp, env=env, input=b'', capture_output=True,
                             timeout=30, creationflags=subprocess.CREATE_NO_WINDOW)
        # Upstream 1.8.13 continues to the next input and returns zero after
        # some errors. Check for a diagnostic and for the absence of output.
        assert bad.returncode == 0 and b'Could not find file: after edit.png' in bad.stderr, bad.stderr
        assert not optimized.exists() and original.read_bytes() == truncated


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve(strict=True)
    if not __debug__ or root.parent != Path.cwd() / 'build' or not root.name.startswith('pooltest-'):
        sys.exit('Use an isolated test installation')
    for shell in ('fish', 'bash'):
        for palette in (False, True):
            test(root, shell, palette)
