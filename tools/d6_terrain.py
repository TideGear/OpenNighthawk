"""Make a local CSV of DOS exposure sectors and the tallest anchored scenery.

Run with python tools/d6_terrain.py --data DIR --out FILE.csv. No game files
are changed. Coordinates are zero-based .WLD columns and rows, north first.
"""
import argparse
import csv
from collections import defaultdict
from functools import lru_cache
from pathlib import Path
from struct import unpack_from


def word(data, at):
    return unpack_from("<H", data, at)[0]


def model_height(bank, model):
    """Local up axis of the most detailed mesh. See scene_mesh_decode."""
    at = word(bank, word(bank, 2 + 2 * model) + 2)
    parts = unpack_from("<h", bank, at + 2)[0]
    extra = max(0, parts - 1)
    at += 4 + 2 * extra
    offsets = [0] + [unpack_from("<h", bank, at + 6 * i + 2)[0] for i in range(extra)]
    at += 6 * extra
    vertices, planes = unpack_from("<hh", bank, at)
    at += 4
    for _ in range(abs(planes)):
        while word(bank, at) >> 8 == 0x80 or word(bank, at) == 0x8100:
            at += 4 if word(bank, at) == 0x8100 else 2
        at += 10
    for _ in range(abs(planes)):
        at += 1 + bank[at]
    if planes < 0:
        at += 1 - 2 * planes
    top = part = 0
    for _ in range(vertices):  # negative counts reference another mesh's vertices
        while 0x8000 <= word(bank, at) < 0x8010:
            part = word(bank, at) & 15
            at += 2
        top = max(top, offsets[part] + unpack_from("<h", bank, at + 2)[0])
        at += 6
    return top


def theatre(path):
    # START 54BB. Slot zero of the string table is empty.
    world = path.read_bytes()
    at = 8 + 16 * word(world, 2)
    at += 2 + 36 * word(world, at)
    flags = world[at:at + 128]
    at += 3 * 128
    names = world[at + 256:].decode("cp437").split("\0")
    grid = path.with_suffix(".3DG").read_bytes()
    lists = path.with_suffix(".3DT").read_bytes()
    bank = path.with_suffix(".3DX").read_bytes()
    height = lru_cache(None)(lambda model: model_height(bank, model))
    tiles = defaultdict(list)
    cursor = 332
    for slot, count in enumerate(unpack_from("<160H", lists, 12)):
        level, tile = divmod(slot, 32)
        for _ in range(count):
            x, y, z, kind = unpack_from("<hhhH", lists, cursor)
            cursor += 8
            model = kind & 127
            if not level or (z and level >= 3):
                continue  # exclude the airborne plates and the raised ME patch
            top = (height(model) + z) * 4 ** (level - 1)
            if not top:
                continue
            # Low-numbered landscape ids also index unrelated place names.
            label = names[model] if flags[model] else ""
            if level == 4 or (not flags[model] and model in (3, 4, 9, 10, 11)):
                label = "mountain"
            item = (top, f"L{level} tile {tile} / {0x100 + model:03X} {label or 'unnamed'}")
            tiles[level, tile].append((x, y, item))
    if cursor != len(lists):
        raise ValueError(f"Unexpected placement list length in {path.stem}")

    # Level four has a 4 by 4 interior. Each tile spans four sectors per axis.
    wide = defaultdict(list)
    for i, tile in enumerate(grid[2:18]):
        for x, y, item in tiles[4, tile]:
            col = 4 * (i % 4) + (2048 + x) // 1024
            north = 4 * (i // 4) + (2048 + y) // 1024
            wide[col, north].append(item)

    def children(start, tile):
        offset = start + 16 * tile
        return set(grid[offset:offset + 16])

    def peak(items):
        top = max((z for z, _ in items), default=0)
        return top, " | ".join(sorted({name for z, name in items if z == top}))

    for i, raw in enumerate(world[at:at + 256]):
        col, row = i % 16, i // 16
        north = 15 - row  # C056 increases northwards, C0DE southwards
        tile = grid[18 + north * 16 + col]
        local = [item for _, _, item in tiles[3, tile]]
        for t2 in children(274, tile):
            local.extend(item for _, _, item in tiles[2, t2])
            for t1 in children(786, t2):
                local.extend(item for _, _, item in tiles[1, t1])
        far = wide[col, north]
        yield (path.stem, col, row, raw & 12, tile, *peak(local), *peak(far), *peak(local + far))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--data", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    rows = [row for name in "CE CU KO KU LB ME NC PG VN".split()
            for row in theatre(args.data / (name + ".WLD"))]
    with args.out.open("x", newline="", encoding="utf-8") as stream:
        writer = csv.writer(stream)
        writer.writerow(("theatre", "column", "row", "exposure", "tile3", "local_height",
                         "local_objects", "wide_height", "wide_objects", "height", "objects"))
        writer.writerows(rows)


if __name__ == "__main__":
    main()
