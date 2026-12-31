#!/usr/bin/env python3
"""renderer_audit.py - where Remastered draws the 3D view differently from the game's own drawing, over whole test flights.

    py tools/renderer_audit.py --out DIR [--exe build/f117a.exe] [--flights late,runway,...] [--step-g 0.5] [--scale 9] [--jobs 4]
    py tools/renderer_audit.py --out DIR --report-only

The default comparison replays Enhanced and Remastered with the Original settings in 4:3. The distance and view switches select other
Remastered settings, and --comparison hardware compares Remastered with hardware raster off and on. The wide comparison currently covers
only the centre and calls out missing wide pictures; a turned-view reference is still needed for the margins. --seeked is experimental:
the smoothed presentation clock has not yet been shown equivalent to a full replay. Each replay gets its own copy of the saved start.
tools/remaster_diff.py lists differing regions, including candidates for the intended shoreline correction. report.txt holds every region
above the thresholds; the crop sheet per flight holds at most the first 40 (reference left, candidate right).

R72 in docs/owner-issues.md; method and findings in docs/renderer-audit.md. Runs hidden and silent. Needs the game data the ini names.

A recording replays with its own list of bug fixes, usually an old one. --fixes recommended runs both sides with every fix that is on by
default (the flight then goes its own way, the same on both sides) and so finds a fix that Remastered's own drawing does not follow.
"""
import argparse
import hashlib
import json
import os
import re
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


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1024 * 1024), b""):
            h.update(block)
    return h.hexdigest()


def run(exe, ini, flight, mode, clock, out, scale, full_replay=False, skip_compose=True,
        distance="original", view="4:3", comparison="enhanced", input_log=None, warmup=4, fixes="log"):
    rec, _, _ = FLIGHTS[flight]
    replay = os.path.abspath(input_log or os.path.join(rec, "input.log"))
    with open(replay) as f:
        header = f.readline()
    match = re.search(r"\bips=(\d+)", header)
    if not match or int(match.group(1)) <= 0:
        raise ValueError("missing replay clock rate: " + rec)
    ips = int(match.group(1))
    clocks = clock if isinstance(clock, list) else [clock]
    if not full_replay and len(clocks) != 1:
        raise ValueError("a seeked replay captures one clock")
    clock = clocks[-1]
    d = os.path.join(out, "runs", flight, mode, "full" if full_replay else str(clock))
    os.makedirs(d, exist_ok=False)
    shutil.copytree(os.path.join(rec, "save-start"), os.path.join(d, "save"))
    env = dict(os.environ, F117_HIDDEN_WINDOW="1", SDL_AUDIODRIVER="dummy", F117_REPLAY_FIXED_CADENCE="1",
               F117_WINDOW=("%dx%d" % (320 * max(scale, 2), (180 if view == "wide" else 200) * max(scale, 2))), F117_PRESENT_SHOTS=d + "/",
               F117_PRESENT_SHOTS_FROM=",".join(map(str, clocks)), F117_PRESENT_SHOTS_COUNT="1")
    for key in ("F117_PRESENT_SHOTS_HALF", "F117_PRESENT_SHOTS_STEP", "F117R_NO_MATCHED", "F117_SKIP_COMPOSE_BEFORE"):
        env.pop(key, None)
    if not full_replay and skip_compose:
        env["F117_SKIP_COMPOSE_BEFORE"] = str(max(0, clock - 2 * ips))
    args = [exe, "--save", os.path.join(d, "save"), "--replay", replay, "--config", ini,
            "--exit-after", str(clock + ips // 5), "--log", os.path.join(d, "log.txt")]
    if not full_replay:
        args += ["--seek", "%.12f" % (max(0, clock - warmup * ips + 1) / ips)]
    if comparison == "hardware":
        env["F117_HW_RASTER"] = "0" if mode == "enhanced" else "1"
    if mode == "original":
        args += ["--presentation", "original"]
    elif mode == "enhanced" and comparison == "enhanced":
        args += ["--present", "rerun"]           # the game's own fine picture, what the Enhanced look showed until it was retired (R175)
        env["F117_PRESENT_DIAG"] = "1"
    else:
        args += ["--presentation", "remastered", "--draw-distance", distance, "--dot-distance", "original",
                 "--model-detail", "original", "--far-light-size", "original", "--remaster-view", view]
    if fixes != "log":                       # both sides run the same fixes: does Remastered draw what the fixed game draws?
        args += ["--replay-fixes", "cli", "--fixes", "recommended" if fixes == "recommended" else "original"]
        for i in (fixes.split(",") if fixes not in ("recommended", "original") else ()):
            args += ["--fix", i]
    # The runway recording was flown with the AdLib effects option on and its log does not say so; without it the replay ends differently.
    if flight == "runway":
        args += ["--adlib-effects"]
    # --presentation enables automatic scale, so the explicit audit scale must come afterwards.
    if mode != "original":
        args += ["--present-scale", str(scale)]
    with open(os.path.join(d, "out.txt"), "w") as f:
        rc = subprocess.call(args, env=env, stdout=f, stderr=subprocess.STDOUT, cwd=os.path.dirname(exe))
    if rc == 0 and comparison == "hardware":
        with open(os.path.join(d, "out.txt"), encoding="utf-8", errors="replace") as f:
            output = f.read()
        hw_errors = [line for line in output.splitlines() if line.startswith("[hw-raster]") and not line.startswith("[hw-raster] on:")]
        if "[gpu-compose] on" not in output or (mode == "remastered" and ("[hw-raster] on:" not in output or hw_errors)):
            print("%s %s %d: requested GPU drawing path was not confirmed" % (flight, mode, clock), flush=True)
            rc = 1
    if rc == 0 and len(shots(d)) != len(clocks):
        print("%s %s %d: expected %d pictures, got %d" % (flight, mode, clock, len(clocks), len(shots(d))), flush=True)
        rc = 1
    return flight, mode, clock, rc


def shots(d):
    result = {}
    for root, _, files in os.walk(d):
        for f in files:
            if f.endswith(".ppm"):
                if f in result:
                    raise ValueError("duplicate picture name: " + f)
                result[f] = os.path.join(root, f)
    return result


def replay_hash(picture, cache):
    path = os.path.join(os.path.dirname(picture), "log.txt")
    if path not in cache:
        with open(path, encoding="utf-8", errors="replace") as f:
            matches = re.findall(r"stopped at icount (\d+);.*final hash ([0-9a-fA-F]+)", f.read())
        if len(matches) != 1:
            raise ValueError("missing or ambiguous final machine hash: " + path)
        cache[path] = matches[0]
    return cache[path]


TOLERANCE_GAME_PIXELS = 1.5       # an edge that sits less than this far from where the other picture has it is the same edge
COLOUR_LIMIT = 90                 # summed over R, G and B, outside the other picture's range around the pixel


def _window(a, k, f):
    """The minimum or maximum (f) over a (2k+1) by (2k+1) square, by doubling."""
    import numpy as np
    for ax in (0, 1):
        x, w, n = a, 1, 2 * k + 1
        while w < n:
            t = min(w, n - w)
            y = x.copy()
            if ax == 0:
                y[:-t] = f(x[:-t], x[t:])
            else:
                y[:, :-t] = f(x[:, :-t], x[:, t:])
            x, w = y, w + t
        a = np.roll(x, k, axis=ax)
    return a


def tolerant_mask(e, r, n):
    """Pixels where either picture has a colour the other lacks anywhere within TOLERANCE_GAME_PIXELS of it.
    Shifted edges and sub-pixel placement cancel; a missing, extra or recoloured object does not."""
    import numpy as np
    k = max(1, int(round(TOLERANCE_GAME_PIXELS * n)))
    e16, r16 = e.astype(np.int16), r.astype(np.int16)

    def unexplained(x, y):
        d = np.zeros(x.shape[:2], np.int32)
        for c in range(3):
            lo, hi = _window(y[:, :, c], k, np.minimum), _window(y[:, :, c], k, np.maximum)
            d += np.maximum(0, lo - x[:, :, c]) + np.maximum(0, x[:, :, c] - hi)
        return d > COLOUR_LIMIT
    m = unexplained(e16, r16) | unexplained(r16, e16)
    m[:k + 1] = False; m[-k - 1:] = False; m[:, :k + 1] = False; m[:, -k - 1:] = False   # the window wraps at the edges
    return m


def report(out, flights, comparison="enhanced", view="4:3", rows_to_compare=107, expected_scale=None):
    sys.path.insert(0, os.path.join(ROOT, "tools"))
    import numpy as np
    from PIL import Image
    import remaster_diff as rd
    lines, total, shore, unavailable, native, margins, hashes = [], 0, 0, 0, 0, 0, {}
    for fl in flights:
        e_dir, r_dir = (os.path.join(out, "runs", fl, m) for m in ("original" if comparison == "original" else "enhanced", "remastered"))
        if not (os.path.isdir(e_dir) and os.path.isdir(r_dir)):
            raise ValueError("%s: missing Enhanced or Remastered pictures" % fl)
        es, rs = shots(e_dir), shots(r_dir)
        common = sorted(set(es) & set(rs))
        lines.append("%s: %d picture pairs available (%d reference, %d candidate)" % (fl, len(common), len(es), len(rs)))
        if set(es) != set(rs) or not common:
            raise ValueError("%s: picture clocks do not match or no pictures were captured" % fl)
        crops, region_number = [], 0
        for name in common:
            eh, rh = replay_hash(es[name], hashes), replay_hash(rs[name], hashes)
            if eh != rh:
                raise ValueError("%s: replay end states differ: %s versus %s" % (name, eh, rh))
            e, r = rd.read(es[name]), rd.read(rs[name])
            wide_candidate = r.shape[1] * 200 > r.shape[0] * 320
            if comparison == "original":
                # The Original's own 320 x 200 picture is the reference: take the middle of each fine pixel's block of the candidate.
                if e.shape[0] != 200 or r.shape[0] < 400:
                    lines.append("  %s: not a flight picture in both; not compared" % name)
                    native += 1
                    continue
                n0 = r.shape[0] // 200
                x0 = (r.shape[1] - 320 * n0) // 2
                r = r[n0 // 2::n0, x0 + n0 // 2:x0 + 320 * n0:n0][:200, :320]
                e = e[:, :320]
            elif expected_scale and expected_scale > 1 and (e.shape[0] == 200 or r.shape[0] == 200):
                lines.append("  %s: native-size picture; scaled 3D comparison unavailable" % name)
                native += 1
                continue
            if view == "wide" and (not wide_candidate or
                                    (comparison == "enhanced" and r.shape[1] <= e.shape[1])):
                lines.append("  %s: wide candidate unavailable; picture not compared" % name)
                unavailable += 1
                continue
            if view == "wide" and comparison == "original":
                lines.append("  %s: centre only; wide margins not compared" % name)
                margins += 1
            if e.shape[0] == r.shape[0] and e.shape[2:] == r.shape[2:] and e.shape[1] != r.shape[1]:
                # Compare the centres; validate the alignment separately. Margins need a turned-view reference.
                width = min(e.shape[1], r.shape[1])
                e = e[:, (e.shape[1] - width) // 2:(e.shape[1] - width) // 2 + width]
                r = r[:, (r.shape[1] - width) // 2:(r.shape[1] - width) // 2 + width]
                lines.append("  %s: centre only; wide margins not compared" % name)
                margins += 1
            if e.shape != r.shape:
                raise ValueError("%s: picture sizes differ %s %s" % (name, e.shape, r.shape))
            if e.shape[0] % 200:
                raise ValueError("%s: picture height is not a whole multiple of 200" % name)
            n = e.shape[0] // 200
            if n < 1:
                raise ValueError("%s: picture is too small" % name)
            xoff = (e.shape[1] - 320 * n) // 2 if view == "wide" and comparison == "hardware" else 0
            rows = min(e.shape[0], rows_to_compare * n)
            mask = tolerant_mask(e[:rows], r[:rows], n)
            lab, _ = rd.label(mask)
            # Group the foreground coordinates once. Scanning the entire image for every label made
            # report generation quadratic in the number of components on busy pictures.
            ys_all, xs_all = np.nonzero(mask)
            ids = lab[ys_all, xs_all]
            order = np.argsort(ids, kind="stable")
            ys_all, xs_all, ids = ys_all[order], xs_all[order], ids[order]
            bounds = np.r_[0, np.flatnonzero(np.diff(ids)) + 1, len(ids)] if len(ids) else [0]
            crop_images = None
            for start, end in zip(bounds[:-1], bounds[1:]):
                ys, xs = ys_all[start:end], xs_all[start:end]
                if len(ys) < n * n // 2:
                    continue
                me, mr = e[:rows][ys, xs].mean(axis=0), r[:rows][ys, xs].mean(axis=0)
                cd = float(np.abs(me - mr).sum())
                if cd >= 0:
                    # intended: the game draws sea (blue) where Remastered's shoreline correction draws land (docs/coastline-reconstruction.md, R24)
                    shoreline = comparison in ("enhanced", "original") and me[2] > me[0] + 16 and me[2] > me[1] and mr[0] >= mr[2]
                    if shoreline:
                        shore += 1
                    else:
                        total += 1
                    region_number += 1
                    region_file = "%s_%04d.png" % (os.path.splitext(name)[0], region_number)
                    lines.append("  %s  area %6d  game x %3d..%3d y %3d..%3d  reference #%02X%02X%02X  candidate #%02X%02X%02X%s  crop regions/%s/%s" % (
                        name, len(ys), (xs.min() - xoff) // n, (xs.max() - xoff) // n, ys.min() // n, ys.max() // n, *[int(v) for v in me], *[int(v) for v in mr],
                        "  shoreline candidate (review)" if shoreline else "", fl, region_file))
                    cx, cy = (xs.min() + xs.max()) // 2, (ys.min() + ys.max()) // 2
                    box = (max(0, int(xs.min()) - 2 * n), max(0, int(ys.min()) - 2 * n),
                           min(e.shape[1], int(xs.max()) + 1 + 2 * n), min(e.shape[0], int(ys.max()) + 1 + 2 * n))
                    if crop_images is None:
                        crop_images = (Image.fromarray(e.astype("uint8")), Image.fromarray(r.astype("uint8")))
                    left, right = crop_images[0].crop(box), crop_images[1].crop(box)
                    region_dir = os.path.join(out, "regions", fl)
                    os.makedirs(region_dir, exist_ok=True)
                    pair = Image.new("RGB", (left.width + right.width, max(left.height, right.height)))
                    pair.paste(left, (0, 0)); pair.paste(right, (left.width, 0))
                    pair.save(os.path.join(region_dir, region_file))
                    if len(crops) < 40:
                        thumbnail_box = (max(0, cx - 40 * n // 3), max(0, cy - 20 * n // 3),
                                         cx + 40 * n // 3, cy + 20 * n // 3)
                        crops.append(tuple(im.crop(thumbnail_box) for im in crop_images))
        if crops:
            w, h = crops[0][0].size
            sheet = Image.new("RGB", (4 * w + 30, len(crops) * (2 * h + 10)), (40, 40, 40))
            for i, (a, b) in enumerate(crops):
                sheet.paste(a.resize((2 * w, 2 * h), 0), (0, i * (2 * h + 10)))
                sheet.paste(b.resize((2 * w, 2 * h), 0), (2 * w + 30, i * (2 * h + 10)))
            os.makedirs(os.path.join(out, "crops"), exist_ok=True)
            sheet.save(os.path.join(out, "crops", fl + ".png"))
    lines.append("regions above the defect thresholds: %d (and %d shoreline candidates to review against the intended sea-to-land correction)" % (total, shore))
    if unavailable:
        lines.append("wide pictures unavailable: %d" % unavailable)
    if native:
        lines.append("native-size pictures needing review: %d" % native)
    if margins:
        lines.append("pictures with wide margins not compared: %d" % margins)
    with open(os.path.join(out, "report.txt"), "w") as f:
        f.write("\n".join(lines) + "\n")
    print("\n".join(lines[-40:]))
    return total + shore + unavailable + native + margins


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--out", required=True)
    ap.add_argument("--exe", default=os.path.join(ROOT, "build", "f117a.exe"))
    ap.add_argument("--ini", default=None, help="the f117a.ini with the game's data folder (default: beside the exe)")
    ap.add_argument("--flights", help="comma-separated flights (default: all, or the recorded selection for --report-only)")
    ap.add_argument("--step-g", type=float, default=0.5, help="billions of clocks between pictures")
    ap.add_argument("--clocks", help="comma-separated exact picture clocks instead of each flight's regular range")
    ap.add_argument("--scale", type=int, default=9, help="fine-pixel scale (default 9, matching the 4K audit)")
    ap.add_argument("--rows", type=int, default=107, help="game rows to compare (use 200 for outside views)")
    ap.add_argument("--jobs", type=int, default=4)
    ap.add_argument("--report-only", action="store_true")
    ap.add_argument("--seeked", action="store_true", help="experimental: seek near each clock (not yet equivalent to a full replay)")
    ap.add_argument("--warmup", type=int, default=4, help="seconds of normal replay after seeking (default 4)")
    ap.add_argument("--distance", choices=("original", "near", "far", "maximum"), default="original")
    ap.add_argument("--view", choices=("4:3", "wide"), default="4:3")
    ap.add_argument("--comparison", choices=("original", "enhanced", "hardware"), default="enhanced",
                    help="compare Remastered with Enhanced (default; its thin lines match best), with the Original at 320 x 200 (noisy on thin HUD lines; use it to settle a difference), or hardware drawing with the exact compositor")
    ap.add_argument("--fixes", default="log", help="the bug fixes both sides run: log (the recording's own; default), recommended (all that are on by default), original (none), or a comma-separated list")
    ap.add_argument("--input-log", help="use a staged input log with the selected flight's start save (one flight only)")
    a = ap.parse_args()
    if a.step_g <= 0 or int(a.step_g * 1e9) < 1 or a.scale < 1 or a.jobs < 1 or a.warmup < 1 or not 1 <= a.rows <= 200:
        ap.error("--step-g, --scale, --jobs and --warmup must be positive; --rows must be 1..200")
    settings_path = os.path.join(a.out, "audit-settings.json")
    settings = None
    if a.report_only and os.path.exists(settings_path):
        with open(settings_path) as f:
            settings = json.load(f)
    flight_selection = a.flights if a.flights is not None else ",".join(settings["flights"] if settings else FLIGHTS)
    flights = [f for f in flight_selection.split(",") if f]
    if not flights or len(flights) != len(set(flights)):
        ap.error("--flights must name one or more distinct flights")
    explicit_clocks = None
    if a.clocks:
        try:
            explicit_clocks = [int(c) for c in a.clocks.split(",")]
        except ValueError:
            ap.error("--clocks must contain comma-separated integers")
        if not explicit_clocks or any(c < 0 for c in explicit_clocks) or explicit_clocks != sorted(set(explicit_clocks)):
            ap.error("--clocks must be distinct non-negative integers in increasing order")
    if a.input_log and (len(flights) != 1 or not os.path.isfile(a.input_log)):
        ap.error("--input-log requires one selected flight and an existing log")
    for f in flights:
        if f not in FLIGHTS:
            sys.exit("unknown flight %s (known: %s)" % (f, ", ".join(FLIGHTS)))
    if not a.report_only:
        if os.path.exists(os.path.join(a.out, "runs")):
            sys.exit("output already contains runs; choose a fresh --out directory")
        exe = os.path.abspath(a.exe)
        ini = os.path.abspath(a.ini or os.path.join(os.path.dirname(exe), "f117a.ini"))
        if not os.path.exists(ini):
            sys.exit("no f117a.ini at %s: give --ini" % ini)
        inputs = {flight: os.path.abspath(a.input_log or os.path.join(FLIGHTS[flight][0], "input.log")) for flight in flights}
        for flight, path in inputs.items():
            if not os.path.isfile(path) or not os.path.isdir(os.path.join(FLIGHTS[flight][0], "save-start")):
                sys.exit("%s: missing recording or start save" % flight)
        os.makedirs(a.out, exist_ok=True)
        with open(os.path.join(a.out, "audit-settings.json"), "w") as f:
            json.dump({"distance": a.distance, "view": a.view, "comparison": a.comparison,
                       "seeked": a.seeked, "warmup": a.warmup, "fixes": a.fixes, "flights": flights, "step_g": a.step_g,
                       "clocks": explicit_clocks, "rows": a.rows, "scale": a.scale, "exe": exe, "exe_sha256": sha256(exe), "ini": ini,
                       "inputs": {flight: {"path": path, "sha256": sha256(path)} for flight, path in inputs.items()},
                       "inherited_f117_environment": {k: v for k, v in os.environ.items() if k.startswith("F117")}}, f, indent=2)
        step = int(a.step_g * 1e9)
        jobs = []
        for f in flights:
            _, lo, hi = FLIGHTS[f]
            clocks = explicit_clocks if explicit_clocks is not None else list(range(lo, hi + 1, step))
            jobs += [(exe, ini, f, m, c, os.path.abspath(a.out), a.scale, not a.seeked, True,
                      a.distance, a.view, a.comparison, a.input_log, a.warmup, a.fixes)
                     for m in (("original" if a.comparison == "original" else "enhanced"), "remastered") for c in (clocks if a.seeked else [clocks])]
        with ThreadPoolExecutor(a.jobs) as pool:
            failed = False
            for fl, mode, clock, rc in pool.map(lambda j: run(*j), jobs):
                print("%s %s %d exit %d" % (fl, mode, clock, rc), flush=True)
                failed |= rc != 0
        if failed:
            sys.exit("one or more replays failed; report not generated")
    if settings:
        a.comparison, a.view, a.rows, a.scale = settings["comparison"], settings["view"], settings.get("rows", 107), settings.get("scale", a.scale)
    return 1 if report(a.out, flights, a.comparison, a.view, a.rows, a.scale) else 0


if __name__ == "__main__":
    sys.exit(main())
