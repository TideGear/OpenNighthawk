#!/usr/bin/env python3
"""sound_caller_audit.py - which command ids can reach the three .117 dispatchers.

    py tools/sound_caller_audit.py --data GOG_DIR

Each .117 driver's id-raising dispatcher (ASOUND 01B6:0B9B, ISOUND 019C:0091, RSOUND 023E:1228) loads BX from
[BP+6], compares it with 2Dh and rejects larger values with a SIGNED JG, so a negative id would pass the bound.
The game programs reach it through one bound far-jump slot each (`ljmp 0:0` patched at load time). This scans
every far call to that slot in the loaded image and classifies the word pushed just before it:

    B8 imm16 50 / 68 imm16 / 6A imm8   immediate (6A is sign-extended)
    2B C0 50 / 33 C0 50                sub/xor ax,ax; push ax  -> 0
    anything else                      listed for a manual read

VGAME's slot is also reached through the gated wrapper 0xD3F9 (push [bp+4]); its 27 callers are scanned the
same way, and two sites are read by hand: 0x78E8 (`cmp; sbb ax,ax; and ax,3; add ax,0Dh`: 0Dh or 10h) and 0x6D45
(`push 5`, then an unrelated MOV SI,BX before the call).
The slot identities come from the existing sound map (VGAME 1E42:0313, START 0A95:6BB1) and, for the other
programs, from the same call shape: the slot whose callers push ids 0..45. Exit status 1 when any id is outside
0..45 or any push is neither immediate nor a zeroing idiom.
"""
import argparse
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(os.path.dirname(HERE), "recompiler"))
sys.path.insert(0, HERE)
from modules import load_module                                     # noqa: E402

SLOTS = {
    "VGAME.EXE": (0x1E42, 0x0313), "START.EXE": (0x0A95, 0x6BB1), "END.EXE": (0x05FA, 0x25F3),
    "PLAYER.EXE": (0x02A3, 0x13B9), "SETUP.EXE": (0x024C, 0x0A77), "MPS_LOGO.EXE": (0x00DA, 0x030E),
}
# Sites whose pushed word is computed rather than immediate, with the values proved by reading the code.
COMPUTED = {("VGAME.EXE", 0x78E8): (0x0D, 0x10),      # near call to D3F9 after cmp/sbb/and/add
            ("VGAME.EXE", 0x6D45): (5,)}              # push 5 / mov si,bx / call D3F9


def classify(img, i):
    """The value pushed just before the call instruction at i, or None."""
    b = img[max(0, i - 6):i]
    if len(b) >= 4 and b[-4] == 0xB8 and b[-1] == 0x50:
        return (struct.unpack("<H", b[-3:-1])[0],)
    if len(b) >= 3 and b[-3] == 0x68:
        return (struct.unpack("<H", b[-2:])[0],)
    if len(b) >= 2 and b[-2] == 0x6A:
        return (b[-1] if b[-1] < 128 else b[-1] - 256,)
    if len(b) >= 3 and b[-3:] in (b"\x2B\xC0\x50", b"\x33\xC0\x50"):
        return (0,)
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--data", required=True)
    a = ap.parse_args()
    bad = 0
    for name, (seg, off) in SLOTS.items():
        img = load_module(a.data, name).image
        slot = seg * 16 + off
        assert img[slot:slot + 5] == b"\xEA\x00\x00\x00\x00", "%s slot %04X:%04X is not an unpatched ljmp 0:0" % (name, seg, off)
        sites = []
        for i in range(len(img) - 5):
            if img[i] == 0x9A and struct.unpack("<HH", img[i + 1:i + 5]) == (off, seg):
                sites.append(i)
        if name == "VGAME.EXE":                                       # the gated wrapper's own callers
            for i in range(len(img) - 3):
                if img[i] == 0xE8 and (i + 3 + struct.unpack("<h", img[i + 1:i + 3])[0]) & 0xFFFF == 0xD3F9:
                    sites.append(i)
        ids, unread = set(), []
        for i in sites:
            if (name, i) in COMPUTED:
                ids.update(COMPUTED[(name, i)])
                continue
            v = classify(img, i)
            if v is None:
                unread.append(i)
            else:
                ids.add(v[0])
        # a wrapper forwards [bp+4]; the call inside the wrapper itself (VGAME D414) is covered by its callers
        unread = [i for i in unread if not (name == "VGAME.EXE" and i == 0xD414)]
        out = [x for x in ids if not 0 <= x <= 45]
        print("%-13s slot %04X:%04X  sites %3d  ids %s%s%s" % (
            name, seg, off, len(sites), sorted(ids),
            ("  OUT OF RANGE %s" % out) if out else "",
            ("  UNREAD %s" % [hex(x) for x in unread]) if unread else ""))
        bad += len(out) + len(unread)
    print("domain 0..45 holds for every scanned site" if not bad else "%d problem(s)" % bad)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
