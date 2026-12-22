#!/usr/bin/env python3
"""Check that old D6 selections preserve original zero exposure.

Stage the player in a zero-exposure sector and compare the machine state
every five million clocks against the same run without the retired ID.
"""
import argparse
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from machine_api import Machine, RouteInputs  # noqa: E402
from run_route import route_args  # noqa: E402


def run(data, route, fixes, log):
    args = route_args(str(route))
    inputs = []
    i = 0
    while i < len(args):
        if args[i] in ("--type", "--click", "--move", "--hold"):
            inputs += [args[i], args[i + 1]]
        i += 2
    with Machine(data, tempfile.mkdtemp(dir=log.parent), log=log, engine="recomp", fixes=fixes) as m:
        r = RouteInputs(inputs)
        flight = None
        while m.clock < 6_000_000_000:
            r.poll(m)
            m.run_until(m.clock + (100_000 if m.program.upper() in ("F117.COM", "SETUP.EXE", "") else 10_000_000))
            if m.program.upper() == "VGAME.EXE":
                if flight is None:
                    flight = m.clock
                elif m.clock > flight + 400_000_000:
                    break
        ds = (m.psp + 0x10 + 0x1E42) << 4
        cells = [k for k in range(256) if not m.read8(ds + 0xB1A0 + k) & 0x0C]
        if not cells:
            return None, 0, []
        # Detection runs now and then, not every frame, and the game rewrites the player's position
        # as it flies; the exposure table is the world's and stays put. So make the player's own sector
        # a zero-exposure one (clear its exposure bits) and let the game run through the detection checks.
        px, py = m.read16(ds + 0xC0D0), m.read16(ds + 0xC0DE)
        k = (px >> 11) + ((py >> 11) << 4)
        m.stage_write16(ds + 0xB1A0 + k, m.read16(ds + 0xB1A0 + k) & ~0x0C)
        hashes = []
        for _ in range(400):
            m.run_until(m.clock + 5_000_000)
            hashes.append((m.clock, m.hash))
        return k, len(cells), hashes


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--data", required=True)
    ap.add_argument("--route", default=str(HERE / "routes" / "central_europe_airair.front"))
    ap.add_argument("--out", default=None)
    a = ap.parse_args()
    out = Path(a.out) if a.out else Path(tempfile.mkdtemp(prefix="d6-"))
    out.mkdir(parents=True, exist_ok=True)
    results = []
    for label, fixes in (("plain", ()), ("retired", ("D6",))):
        log = out / f"run-{label}.log"
        cell, count, hashes = run(a.data, a.route, fixes, log)
        if cell is None or "[fix D6]" in log.read_text(errors="replace"):
            sys.exit(f"{label}: missing zero-exposure sector or unexpected D6 override")
        print(f"{label}: {count} zero-exposure sectors, staged cell {cell}, {len(hashes)} checkpoints")
        results.append((cell, count, hashes))
    ok = results[0] == results[1]
    print("RESULT:", "retired D6 matches original" if ok else "FAILED")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
