#!/usr/bin/env python3
"""renderer_audit.py - where Remastered draws the 3D view differently from the game's own drawing, over whole test flights.

    py tools/renderer_audit.py --out DIR [--exe build/f117a.exe] [--flights late,runway,...] [--step-g 0.5] [--scale 3] [--jobs 4]
    py tools/renderer_audit.py --out DIR --report-only

For each flight it replays the recording twice from its own copy of the saved start: once as Enhanced (the game's own drawing at the same
fineness: the reference) and once as Remastered with every Remastered setting on its Original value (draw distance, terrain dots, model
detail, far light size, 4:3 view), so that the differences the owner chose drop out. Both take a picture at the same clocks at a fixed
cadence. tools/remaster_diff.py then lists, per pair, the regions of the 3D view that differ, and this script writes report.txt with every
region above the defect thresholds and a crop sheet per flight (crops/FLIGHT.png: Enhanced left, Remastered right).

R72 in docs/owner-issues.md; method and findings in docs/renderer-audit.md. Runs hidden and silent. Needs the game data the ini names.
"""
import argparse
import os
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SESS = os.path.join(os.environ.get("APPDATA", ""), "OpenNighthawk", "sessions")
ROUTES = "D:/F117A-Scratch-Files/route-sessions"
# name: (recording folder, first clock, last clock), as private/partb/flicker/scan.sh
FLIGHTS = {
    "late": (os.path.join(SESS, "session-20261108-211031"), 1_100_000_000, 10_300_000_000),
    "runway": (os.path.join(SESS, "session-20261103-154444"), 1_100_000_000, 4_700_000_000),
    "long1": (os.path.join(SESS, "session-20261107-223638"), 1_100_000_000, 15_600_000_000),
    "long2": (os.path.join(SESS, "session-20261110-125342"), 1_100_000_000, 21_000_000_000),
    "busy": (os.path.join(SESS, "session-20261015-203305"), 1_100_000_000, 8_000_000_000),
    "airair": (os.path.join(ROUTES, "airair_type7"), 1_600_000_000, 9_600_000_000),
    "secret": (os.path.join(ROUTES, "secret_airstrip_return"), 1_600_000_000, 9_600_000_000),
}
ORIGINAL = ["--draw-distance", "original", "--dot-distance", "original", "--model-detail", "original",
            "--far-light-size", "original", "--remaster-view", "4:3"]


def run(exe, ini, flight, mode, clocks, out, scale):
    rec, _, _ = FLIGHTS[flight]
    d = os.path.join(out, "runs", flight, mode)
    shutil.rmtree(d, ignore_errors=True)
    os.makedirs(d)
    shutil.copytree(os.path.join(rec, "save-start"), os.path.join(d, "save"))
    env = dict(os.environ, F117_HIDDEN_WINDOW="1", SDL_AUDIODRIVER="dummy", F117_REPLAY_FIXED_CADENCE="1",
               F117_WINDOW="%dx%d" % (320 * scale, 200 * scale), F117_PRESENT_SHOTS=d + "/",
               F117_PRESENT_SHOTS_FROM=",".join(str(c) for c in clocks), F117_PRESENT_SHOTS_COUNT="1")
    args = [exe, "--save", os.path.join(d, "save"), "--replay", os.path.join(rec, "input.log"), "--config", ini,
            "--present-scale", str(scale), "--exit-after", str(clocks[-1] + 200_000_000), "--log", os.path.join(d, "log.txt")]
    args += ["--presentation", "enhanced"] if mode == "enhanced" else ["--presentation", "remastered"] + ORIGINAL
    with open(os.path.join(d, "out.txt"), "w") as f:
        rc = subprocess.call(args, env=env, stdout=f, stderr=subprocess.STDOUT, cwd=os.path.dirname(exe))
    return flight, mode, rc


def shots(d):
    return sorted(f for f in os.listdir(d) if f.endswith(".ppm"))


def report(out, flights):
    sys.path.insert(0, os.path.join(ROOT, "tools"))
    import numpy as np
    from PIL import Image
    import remaster_diff as rd
    lines, total, shore = [], 0, 0
    for fl in flights:
        e_dir, r_dir = (os.path.join(out, "runs", fl, m) for m in ("enhanced", "remastered"))
        if not (os.path.isdir(e_dir) and os.path.isdir(r_dir)):
            lines.append("%s: no pictures" % fl)
            continue
        es, rs = shots(e_dir), shots(r_dir)
        common = sorted(set(es) & set(rs))
        lines.append("%s: %d pictures compared (%d enhanced, %d remastered)" % (fl, len(common), len(es), len(rs)))
        crops = []
        for name in common:
            e, r = rd.read(os.path.join(e_dir, name)), rd.read(os.path.join(r_dir, name))
            if e.shape != r.shape:
                lines.append("  %s: sizes differ %s %s" % (name, e.shape, r.shape))
                continue
            n = e.shape[1] // 320
            rows = min(e.shape[0], 107 * n)
            mask = np.abs(e[:rows] - r[:rows]).sum(axis=2) > 60
            lab, count = rd.label(mask)
            for k in range(1, count + 1):
                ys, xs = np.nonzero(lab == k)
                me, mr = e[:rows][ys, xs].mean(axis=0), r[:rows][ys, xs].mean(axis=0)
                cd = float(np.abs(me - mr).sum())
                if len(ys) >= 4 * n * n and cd >= 90:
                    # intended: the game draws sea (blue) where Remastered's shoreline correction draws land (docs/coastline-reconstruction.md, R24)
                    if me[2] > me[0] + 16 and me[2] > me[1] and mr[0] >= mr[2]:
                        shore += 1
                        continue
                    total += 1
                    lines.append("  %s  area %6d  game x %3d..%3d y %3d..%3d  enhanced #%02X%02X%02X  remastered #%02X%02X%02X" % (
                        name, len(ys), xs.min() // n, xs.max() // n, ys.min() // n, ys.max() // n, *[int(v) for v in me], *[int(v) for v in mr]))
                    if len(crops) < 40:
                        cx, cy = (xs.min() + xs.max()) // 2, (ys.min() + ys.max()) // 2
                        box = (max(0, cx - 40 * n // 3), max(0, cy - 20 * n // 3), cx + 40 * n // 3, cy + 20 * n // 3)
                        crops.append((Image.fromarray(e.astype("uint8")).crop(box), Image.fromarray(r.astype("uint8")).crop(box)))
        if crops:
            w, h = crops[0][0].size
            sheet = Image.new("RGB", (4 * w + 30, len(crops) * (2 * h + 10)), (40, 40, 40))
            for i, (a, b) in enumerate(crops):
                sheet.paste(a.resize((2 * w, 2 * h), 0), (0, i * (2 * h + 10)))
                sheet.paste(b.resize((2 * w, 2 * h), 0), (2 * w + 30, i * (2 * h + 10)))
            os.makedirs(os.path.join(out, "crops"), exist_ok=True)
            sheet.save(os.path.join(out, "crops", fl + ".png"))
    lines.append("regions above the defect thresholds: %d (and %d shoreline regions, intended: sea in the game, land in Remastered)" % (total, shore))
    with open(os.path.join(out, "report.txt"), "w") as f:
        f.write("\n".join(lines) + "\n")
    print("\n".join(lines[-40:]))
    return total


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--out", required=True)
    ap.add_argument("--exe", default=os.path.join(ROOT, "build", "f117a.exe"))
    ap.add_argument("--ini", default=None, help="the f117a.ini with the game's data folder (default: beside the exe)")
    ap.add_argument("--flights", default=",".join(FLIGHTS))
    ap.add_argument("--step-g", type=float, default=0.5, help="billions of clocks between pictures")
    ap.add_argument("--scale", type=int, default=3)
    ap.add_argument("--jobs", type=int, default=4)
    ap.add_argument("--report-only", action="store_true")
    a = ap.parse_args()
    flights = [f for f in a.flights.split(",") if f]
    for f in flights:
        if f not in FLIGHTS:
            sys.exit("unknown flight %s (known: %s)" % (f, ", ".join(FLIGHTS)))
    if not a.report_only:
        exe = os.path.abspath(a.exe)
        ini = os.path.abspath(a.ini or os.path.join(os.path.dirname(exe), "f117a.ini"))
        if not os.path.exists(ini):
            sys.exit("no f117a.ini at %s: give --ini" % ini)
        step = int(a.step_g * 1e9)
        jobs = []
        for f in flights:
            _, lo, hi = FLIGHTS[f]
            clocks = list(range(lo, hi + 1, step))
            jobs += [(exe, ini, f, m, clocks, a.out, a.scale) for m in ("enhanced", "remastered")]
        with ThreadPoolExecutor(a.jobs) as pool:
            for fl, mode, rc in pool.map(lambda j: run(*j), jobs):
                print("%s %s exit %d" % (fl, mode, rc), flush=True)
    return 1 if report(a.out, flights) else 0


if __name__ == "__main__":
    sys.exit(main())
