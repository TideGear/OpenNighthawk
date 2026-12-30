#!/usr/bin/env python3
"""The import of the Mac graphics files (tools/mac_graphics.py) with made-up files: how they are found and what is written."""
import contextlib
import hashlib
import io
import pathlib
import struct
import sys
import tempfile

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1] / 'tools'))
import mac_graphics  # noqa: E402


def fork(seed: int, size: int) -> bytes:
    """A resource fork by its header (data, then a map), of made-up bytes."""
    data = size - 16 - 64
    body = hashlib.sha512(bytes([seed])).digest() * (size // 64 + 1)
    return struct.pack('>IIII', 16, 16 + data, data, 64) + body[:size - 16]


def apple_double(b: bytes) -> bytes:
    return struct.pack('>II16xH', 0x00051607, 0x20000, 2) + struct.pack('>III', 9, 50, 32) + struct.pack('>III', 2, 82, len(b)) + bytes(32) + b


FORKS = {'program.rsrc': fork(1, 5000), 'art.rsrc': fork(2, 9000), 'worlds.rsrc': fork(3, 7000)}
mac_graphics.FILES = {n: (len(b), hashlib.sha256(b).hexdigest(), n) for n, b in FORKS.items()}


def run(source, out):
    sys.argv = ['mac_graphics.py', str(source), '--out', str(out)]
    said = io.StringIO()
    with contextlib.redirect_stdout(said):
        code = mac_graphics.main()
    return code, said.getvalue()


def main():
    with tempfile.TemporaryDirectory() as temp:
        t = pathlib.Path(temp)
        copy = t / 'My Mac' / 'F117a Stealth Fighter 2.1'
        copy.mkdir(parents=True)
        (copy / 'F117a Stealth Fighter 2.0.rsrc').write_bytes(apple_double(FORKS['program.rsrc']))
        (copy / 'renamed by hand').write_bytes(FORKS['art.rsrc'])                      # a raw fork, any name
        (copy / 'README.NOW').write_bytes(b'text' * 2000)
        code, said = run(t / 'My Mac', t / 'a')
        assert code == 1 and 'worlds.rsrc' in said and 'art' not in said and not (t / 'a').exists(), said      # all three or none
        wrong = bytearray(FORKS['worlds.rsrc'])
        wrong[-1] ^= 1
        (copy / 'another release').write_bytes(bytes(wrong))
        assert run(t / 'My Mac', t / 'a')[0] == 1 and not (t / 'a').exists()           # the size is right, a byte is not
        (copy / '._F117a Worlds').write_bytes(apple_double(FORKS['worlds.rsrc']))
        for source, out in ((t / 'My Mac', 'b'), (copy, 'c'), (copy / 'README.NOW', 'd')):                      # a file stands for its folder
            code, said = run(source, t / out)
            assert code == 0, said
            assert {p.name: p.read_bytes() for p in (t / out).iterdir()} == FORKS
        assert run(t / 'My Mac' / 'nothing here', t / 'e')[0] == 1
        assert run(t / 'My Mac', t / 'b')[0] == 0                                      # again, over the first import
    print('Mac graphics import passes')


if __name__ == '__main__':
    main()
