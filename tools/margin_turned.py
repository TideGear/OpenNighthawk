#!/usr/bin/env python3
"""margin_turned.py - the widescreen margins against the game's own drawing (R72; docs/wide-margin-audit.md, "Turned-view reference").

    py tools/margin_turned.py WIDE_SHOT WIDE_LOG TURNED_SHOT TURNED_LOG OUT.png

WIDE_SHOT is a Remastered wide picture (3D view, any scale), TURNED_SHOT the same moment with the render copy's pilot turned (F117_TURN_VIEW=N), so its middle
4:3 picture is the game's own drawing of the turned view. Both logs are the app's stderr from runs with F117_VIEW_LOG=1. The game draws nothing outside its 4:3
picture, so a margin pixel of the wide picture is looked up in the turned picture through the two view matrices (a rotation about the eye has no parallax): the
margin shows what the game itself draws there, or it does not. Blocks of 12 x 12 game pixels are compared by their medians (thin lines, text and single lights are
left to their own checks). Prints the blocks compared and the blocks that differ, and writes a picture: wide, warped turned, differences.
"""
import re
import sys
import numpy as np
from PIL import Image

wide_shot, wide_log, turn_shot, turn_log, out = sys.argv[1:6]


def read_log(path):
    rows = []
    for line in open(path, errors="replace"):
        m = re.match(r"\[view\] ds \w+ clock (\d+) heading (\d+) 368C (\d+) 294B (\d+) 49BE ((?:-?\d+ ){9})B082 ((?:-?\d+ ?){9})", line) or \
            re.match(r"\[view\] clock (\d+) heading (\d+) 368C (\d+) 294B (\d+) 49BE ((?:-?\d+ ){9})B082 ((?:-?\d+ ?){9})", line)
        if m:
            rows.append((int(m.group(1)), int(m.group(2)), int(m.group(3)), int(m.group(4)), np.array(m.group(5).split(), float)))
    return rows


def at_clock(rows, clock):
    best = None
    for r in rows:
        if r[0] <= clock:
            best = r
        else:
            break
    return best


def amat(words):
    A = np.array([[words[3 * c + a] / 16384.0 for c in range(3)] for a in range(3)])
    D = np.diag([1.0, -1.0, 1.0])      # 49BE and B082 differ by the sign of the altitude axis
    return D @ A @ D


def off_of(r):
    return (0x3C if r[3] else 0x34) if r[2] else 0x64


def clock_of(path):
    m = re.search(r"s(\d{8,})", path.replace("\\", "/").split("/")[-1])
    return int(m.group(1)) if m else None


iw = np.asarray(Image.open(wide_shot).convert("RGB")).astype(int)
it = np.asarray(Image.open(turn_shot).convert("RGB")).astype(int)
H, Wd = iw.shape[:2]
S = H // 200
XOFF = (Wd - 320 * S) // 2
if S < 1 or XOFF <= 0 or it.shape != iw.shape:
    sys.exit("pictures must be wide, of one size")
clock = clock_of(wide_shot)
rw, rt = at_clock(read_log(wide_log), clock), at_clock(read_log(turn_log), clock)
if not rw or not rt:
    sys.exit("no [view] line at that clock: run with F117_VIEW_LOG=1")
Aw, At = amat(rw[4]), amat(rt[4])
ys, xs = np.mgrid[0:H, 0:Wd]
gx, gy = (xs - XOFF + 0.5) / S, (ys + 0.5) / S
marg = ((gx < 0) | (gx >= 320)) & (gy < 0x5A)
u, w = (gx - 0xA0) / 256.0, (gy - off_of(rw)) / 192.0
v = np.einsum("ij,jhw->ihw", np.linalg.inv(Aw), np.stack([-u, -w, -np.ones_like(u)]))
d_t = np.einsum("ij,jhw->ihw", At, v)
ok = marg & (d_t[2] < -1e-6)
z = np.where(d_t[2] == 0, 1, d_t[2])
gxt, gyt = 0xA0 + 256.0 * d_t[0] / z, off_of(rt) + 192.0 * d_t[1] / z
ok &= (gxt >= 1) & (gxt < 319) & (gyt >= 1) & (gyt < 0x5A)
xt, yt = np.clip((XOFF + gxt * S).astype(int), 0, Wd - 1), np.clip((gyt * S).astype(int), 0, H - 1)
warped = it[yt, xt]
B = 12 * S
nb = nbad = 0
flagged = []
for by in range(0, H - B + 1, B):
    for bx in range(0, Wd - B + 1, B):
        if ok[by:by + B, bx:bx + B].mean() < 0.9:
            continue
        nb += 1
        mw = np.median(iw[by:by + B, bx:bx + B].reshape(-1, 3), axis=0)
        mt = np.median(warped[by:by + B, bx:bx + B].reshape(-1, 3), axis=0)
        if float(np.abs(mw - mt).max()) > 40:
            nbad += 1
            flagged.append((bx // S - XOFF // S, by // S, tuple(int(c) for c in mw), tuple(int(c) for c in mt)))
diff = np.abs(iw - warped).sum(axis=2)
vis = np.full((H, Wd, 3), 20, np.uint8)
vis[ok] = np.clip(diff[ok, None] // 2, 0, 255)
Image.fromarray(np.concatenate([iw.astype(np.uint8), np.where(ok[..., None], warped, 0).astype(np.uint8), vis], axis=0)).resize((Wd // 3, H)).save(out)
for f in flagged:
    print("  block at game x %d y %d: wide %s, game's own %s" % f)
print("%s: heading wide %d turned %d, %d margin blocks compared, %d differ" % (wide_shot.replace("\\", "/").split("/")[-1], rw[1], rt[1], nb, nbad))
