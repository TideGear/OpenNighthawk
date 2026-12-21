"""make_cockpit_patch.py - the extended cockpit side views as patches (src/present/cockpit_patch.h).

    py tools/make_cockpit_patch.py --data "D:\\GOG\\F-117A" --art DIR

DIR holds 256LEFT_Extended.png, 256REAR_Extended.png and 256RIGHT_Extended.png: indexed pictures 200 rows tall that contain the
game's own 320 columns unchanged (tools/extract_pic.py writes those) with new columns beside them. Only the new columns are written:
the game's part comes from the player's own .PIC at run time, checked against the hash given here (cockpit_ext.c).

An image editor merges palette entries of equal colour. 7 and 36 are the same grey only in some of the game's palettes, and the game's
three pictures use 36 and never 7, so a 7 in a new column is written as 36. Index 0 is see-through; 78 is opaque black.
"""
import argparse
import os
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import extract_pic

VIEWS = [("LEFT", "COCKPIT_LEFT"), ("REAR", "COCKPIT_REAR"), ("RIGHT", "COCKPIT_RIGHT")]


def fnv(data):
    h = 1469598103934665603
    for b in data:
        h = (h ^ b) * 1099511628211 & 0xFFFFFFFFFFFFFFFF
    return h


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--data", required=True)
    ap.add_argument("--art", required=True)
    ap.add_argument("--out", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "src", "present", "cockpit_patch.h"))
    a = ap.parse_args()
    pal = np.frombuffer(open(os.path.join(a.data, "PALETTES.PAL"), "rb").read()[:768], np.uint8).reshape(256, 3).astype(int) * 255 // 63
    text = ["/* cockpit_patch.h - made by tools/make_cockpit_patch.py; do not edit. The columns added beside the game's own cockpit side views",
            " * (none of the game's own columns): row by row, the columns left of the game's 320 and then those right of them, as pairs of a run",
            " * length and a palette index. */", "#ifndef F117R_COCKPIT_PATCH_H", "#define F117R_COCKPIT_PATCH_H", "", "#include <stdint.h>", ""]
    table = []
    for name, enum in VIEWS:
        core = np.frombuffer(extract_pic.decode(open(os.path.join(a.data, "256%s.PIC" % name), "rb").read()), np.uint8).reshape(200, 320)
        im = Image.open(os.path.join(a.art, "256%s_Extended.png" % name))
        art = np.array(im)
        if im.mode != "P" or art.shape[0] != 200 or art.shape[1] < 320:
            sys.exit("%s: an indexed picture 200 rows tall is needed" % name)
        rgb = np.array(im.convert("RGB")).astype(int)
        at = [x for x in range(art.shape[1] - 319) if (rgb[:, x:x + 320] == pal[core]).all()]
        if len(at) != 1:
            sys.exit("%s: the game's own 320 columns are not in the picture unchanged (found at %s)" % (name, at))
        left, right = at[0], art.shape[1] - 320 - at[0]
        new = np.concatenate([art[:, :left], art[:, left + 320:]], axis=1)
        if new.max() > 79 or 5 in new or 78 in new and 79 in new:
            print("%s: check the indices used: %s" % (name, sorted(set(new.ravel().tolist()))))
        new = np.where(new == 7, 36, new)
        out, flat, i = [], new.ravel().tolist(), 0
        while i < len(flat):
            j = i
            while j < len(flat) and flat[j] == flat[i] and j - i < 255:
                j += 1
            out += [j - i, flat[i]]
            i = j
        text.append("static const uint8_t PATCH_%s[] = {" % name)
        text += ["    " + ",".join(map(str, out[k:k + 40])) + "," for k in range(0, len(out), 40)]
        text += ["};", ""]
        table.append('    [%s] = { "256%s.PIC", 0x%016Xull, %d, %d, PATCH_%s, sizeof PATCH_%s },' % (enum, name, fnv(core.tobytes()), left, right, name, name))
        print("%s: %d columns left, %d right, %d bytes" % (name, left, right, len(out)))
    text += ["static const struct { const char *file; uint64_t hash; int left, right; const uint8_t *runs; size_t size; } COCKPIT_PATCH[COCKPIT_VIEWS] = {"]
    text += table + ["};", "", "#endif", ""]
    with open(a.out, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(text))


if __name__ == "__main__":
    main()
