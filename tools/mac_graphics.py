#!/usr/bin/env python3
"""mac_graphics.py - the three Macintosh files that --mac-graphics draws with, taken from the player's own Mac copy.

    py tools/mac_graphics.py SOURCE --out DIR

SOURCE is an unpacked Mac copy: a folder holding the files anywhere inside it, as unar or another unpacker leaves them on
Windows (AppleDouble, AppleSingle or raw resource forks). A file's own folder is searched when SOURCE is a file. The files are
recognised by size and SHA-256, whatever they are called. Their resource forks are written unchanged to DIR/program.rsrc,
art.rsrc and worlds.rsrc, which is what src/host/maclook.c loads; all three or none.

The flight graphics are drawn by the Mac program's own code at the addresses of one program, that of release 2.1 (its file is
called "F117a Stealth Fighter 2.0"), so no other release's program will do.
Only the player's own copy is read; nothing is written outside DIR.
"""
from __future__ import annotations

import argparse
import hashlib
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))      # setup's private Python does not add it by itself
from mac_sounds import fork_from_container                          # noqa: E402

# name in DIR: (bytes of the resource fork, its SHA-256, what it is)
FILES = {
    'program.rsrc': (549871, '184cf5e6d7b29f73eb694928e33003423875a602e98845bef4aab7041399fbb0', 'the program of release 2.1'),
    'art.rsrc': (2036091, '03c731873b670bb514ec0a15a7f0f76211b2d222e4bfee2fcf5eb0c5ab9bcd25', 'the art file'),
    'worlds.rsrc': (613675, 'de60788945786757788c2693182d98c727f7718449d3e6ba2100c0fd66d4c902', 'the worlds file'),
}
WRAPPING = 1 << 20              # a container may add this much: headers, a data fork, Finder information


def candidates(source: str):
    """Paths of the files that can be one of the three by their size."""
    if os.path.isfile(source):
        folder = os.path.dirname(os.path.abspath(source))
        places = [(folder, [], os.listdir(folder))]
    else:
        places = os.walk(source)
    for root, _dirs, names in places:
        for name in sorted(names):
            path = os.path.join(root, name)
            try:
                size = os.path.getsize(path)
            except OSError:
                continue
            if os.path.isfile(path) and any(want <= size <= want + WRAPPING for want, _hash, _what in FILES.values()):
                yield path


def find(source: str) -> dict[str, bytes]:
    found: dict[str, bytes] = {}
    for path in candidates(source):
        try:
            with open(path, 'rb') as f:
                fork = fork_from_container(f.read())
        except OSError:
            continue
        if fork is None:
            continue
        for name, (size, sha, _what) in FILES.items():
            if name not in found and len(fork) == size and hashlib.sha256(fork).hexdigest() == sha:
                found[name] = fork
        if len(found) == len(FILES):
            break
    return found


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('source')
    ap.add_argument('--out', required=True)
    args = ap.parse_args()
    if not os.path.exists(args.source):
        print(f'not found: {args.source}')
        return 1
    found = find(args.source)
    missing = [what for name, (_size, _sha, what) in FILES.items() if name not in found]
    if missing:
        print(f'Mac graphics files not found there: {", ".join(missing)}')
        return 1
    os.makedirs(args.out, exist_ok=True)
    for name, fork in found.items():                                # each beside its place first, so a full disk leaves no half file
        with open(os.path.join(args.out, name + '.new'), 'wb') as f:
            f.write(fork)
    for name in found:
        os.replace(os.path.join(args.out, name + '.new'), os.path.join(args.out, name))
    print(f'Mac graphics files written to {args.out}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
